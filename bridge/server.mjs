// Sally Dial — local bridge
//
// The Genesis device (over WiFi on the LAN) POSTs captured audio here.
//   audio  ->  ElevenLabs speech-to-text  ->  Claude API  ->  short reply
// The reply goes back as JSON; the device shows it on the 0.96" display.
//
// Run:  cp .env.example .env  (fill in keys)  then  npm install && npm start
// The device points at  http://<this-mac-LAN-ip>:8787/prompt

import http from "node:http";
import { spawn } from "node:child_process";
import { readFile } from "node:fs/promises";
import Anthropic from "@anthropic-ai/sdk";

const PORT = Number(process.env.PORT || 8787);
const CLAUDE_MODEL = process.env.CLAUDE_MODEL || "claude-opus-4-8";
const STT_MODEL = process.env.ELEVENLABS_STT_MODEL || "scribe_v1";
const ELEVENLABS_API_KEY = process.env.ELEVENLABS_API_KEY;
const MODAL_PROMPT_URL = process.env.MODAL_PROMPT_URL;
const MODAL_API_TOKEN = process.env.MODAL_API_TOKEN;
const MAX_BODY = 8 * 1024 * 1024; // 8 MB cap on uploaded audio
const MAX_COMMAND_OUTPUT = 4000;
const COMMAND_TIMEOUT_MS = 5 * 60 * 1000;
const STT_TIMEOUT_MS = 30 * 1000;  // ElevenLabs STT request timeout
const MODAL_TIMEOUT_MS = 60 * 1000; // Modal round-trip timeout

// The device shows ~25 chars and holds the reply in a small buffer; keep the
// JSON that goes back to it compact so it can never be truncated mid-payload.
// (compactResponse duplicates `reply` into `display.body`, so budget for two
// copies plus the transcript fitting inside the firmware's 1 KB read buffer.)
const DEVICE_REPLY_MAX = 300;
const DEVICE_TRANSCRIPT_MAX = 200;

// Offline/self-test seam: SALLY_TEST_MODE=1 stubs the two network calls
// (ElevenLabs STT and the command dispatch) so the /prompt pipeline and its
// response shape can be exercised without any API keys or CLIs. Never set in
// production.
const TEST_MODE = process.env.SALLY_TEST_MODE === "1";

const DEFAULT_COMMAND_CONFIG = {
  target: "codex",
  workspace: ".",
  allowWrites: false,
};

async function loadCommandConfig() {
  try {
    const raw = await readFile(new URL("./sally.config.json", import.meta.url), "utf8");
    return { ...DEFAULT_COMMAND_CONFIG, ...JSON.parse(raw) };
  } catch (err) {
    if (err.code !== "ENOENT") console.warn(`Could not read sally.config.json: ${err.message}`);
    return DEFAULT_COMMAND_CONFIG;
  }
}

const COMMAND_CONFIG = await loadCommandConfig();

// Anthropic() resolves ANTHROPIC_API_KEY, or an `ant auth login` profile.
// In TEST_MODE we never hit the API but the constructor still needs a value.
const anthropic = new Anthropic(TEST_MODE ? { apiKey: "test-mode-no-network" } : {});

const SYSTEM = [
  "You are Sally, a voice assistant answering through a small handheld device with a tiny screen.",
  "Reply in at most two short sentences. Plain text only — no markdown, no bullet lists, no code fences.",
  "Be direct and useful; if you truly don't know, say so briefly.",
].join(" ");

function readBody(req) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let size = 0;
    req.on("data", (c) => {
      size += c.length;
      if (size > MAX_BODY) {
        reject(new Error("audio too large"));
        req.destroy();
        return;
      }
      chunks.push(c);
    });
    req.on("end", () => resolve(Buffer.concat(chunks)));
    req.on("error", reject);
  });
}

async function transcribe(audioBuf, contentType) {
  if (TEST_MODE) return "test audio transcript";
  if (!ELEVENLABS_API_KEY) throw new Error("ELEVENLABS_API_KEY is not set");
  const form = new FormData();
  form.append("file", new Blob([audioBuf], { type: contentType || "audio/wav" }), "audio.wav");
  form.append("model_id", STT_MODEL);
  const res = await fetch("https://api.elevenlabs.io/v1/speech-to-text", {
    method: "POST",
    headers: { "xi-api-key": ELEVENLABS_API_KEY },
    body: form,
    signal: AbortSignal.timeout(STT_TIMEOUT_MS),
  });
  if (!res.ok) throw new Error(`ElevenLabs STT ${res.status}: ${await res.text()}`);
  const data = await res.json();
  return (data.text || "").trim();
}

async function askClaude(prompt) {
  const msg = await anthropic.messages.create({
    model: CLAUDE_MODEL,
    max_tokens: 1024,
    system: SYSTEM,
    thinking: { type: "adaptive" },
    output_config: { effort: "low" }, // snappy replies for a voice remote
    messages: [{ role: "user", content: prompt }],
  });
  return msg.content
    .filter((b) => b.type === "text")
    .map((b) => b.text)
    .join("")
    .trim();
}

function commandPrompt(transcript) {
  return [
    "This request came from the Sally Dial voice controller.",
    "Work only inside the configured workspace.",
    "Do not delete data, change credentials, deploy, purchase anything, or contact external people.",
    "If the request requires any of those actions, explain what approval is needed instead.",
    "Keep the final response concise because it will be returned to a small physical controller.",
    "",
    transcript,
  ].join("\n");
}

function runCli(command, args) {
  return new Promise((resolve, reject) => {
    const child = spawn(command, args, {
      cwd: COMMAND_CONFIG.workspace,
      env: process.env,
      stdio: ["pipe", "pipe", "pipe"],
    });
    let stdout = "";
    let stderr = "";
    const timer = setTimeout(() => {
      child.kill("SIGTERM");
      reject(new Error(`${command} timed out after ${COMMAND_TIMEOUT_MS / 1000}s`));
    }, COMMAND_TIMEOUT_MS);

    child.stdout.on("data", (data) => {
      stdout += data;
      if (stdout.length > 2 * 1024 * 1024) child.kill("SIGTERM");
    });
    child.stderr.on("data", (data) => {
      stderr += data;
      if (stderr.length > 2 * 1024 * 1024) child.kill("SIGTERM");
    });
    child.on("error", (err) => {
      clearTimeout(timer);
      reject(err);
    });
    child.on("close", (code, signal) => {
      clearTimeout(timer);
      if (code === 0) return resolve({ stdout, stderr });
      reject(new Error(`${command} failed (${signal || code}): ${(stderr || stdout).trim().slice(-1000)}`));
    });

    // Codex otherwise waits for optional additional input from stdin.
    child.stdin.end();
  });
}

async function runCodex(transcript) {
  const args = [
    "exec",
    "--ephemeral",
    "--ignore-user-config",
    "--color",
    "never",
    "--sandbox",
    COMMAND_CONFIG.allowWrites ? "workspace-write" : "read-only",
    "--cd",
    COMMAND_CONFIG.workspace,
    commandPrompt(transcript),
  ];
  const { stdout, stderr } = await runCli("codex", args);
  return (stdout || stderr || "Codex completed the request.").trim().slice(-MAX_COMMAND_OUTPUT);
}

async function runClaudeCode(transcript) {
  const args = [
    "--print",
    "--no-session-persistence",
    "--permission-mode",
    COMMAND_CONFIG.allowWrites ? "acceptEdits" : "plan",
    "--output-format",
    "text",
    commandPrompt(transcript),
  ];
  const { stdout, stderr } = await runCli("claude", args);
  return (stdout || stderr || "Claude Code completed the request.").trim().slice(-MAX_COMMAND_OUTPUT);
}

async function dispatchCommand(transcript) {
  if (TEST_MODE) return `echo: ${transcript}`;
  switch (COMMAND_CONFIG.target) {
    case "assistant":
      return askClaude(transcript);
    case "codex":
      return runCodex(transcript);
    case "claude":
      return runClaudeCode(transcript);
    default:
      throw new Error(`Unsupported Sally target: ${COMMAND_CONFIG.target}`);
  }
}

function sendJson(res, status, obj) {
  const body = JSON.stringify(obj);
  res.writeHead(status, { "content-type": "application/json" });
  res.end(body);
}

function sensorMetadata(req, url) {
  const numberFrom = (header, query) => {
    const raw = req.headers[header] ?? url.searchParams.get(query);
    const value = Number(raw);
    return Number.isFinite(value) ? value : null;
  };
  return {
    deviceId: req.headers["x-device-id"] || url.searchParams.get("device_id") || "unknown",
    temperature: numberFrom("x-temperature-c", "temperature"),
    humidity: numberFrom("x-humidity-percent", "humidity"),
    battery: req.headers["x-battery"] || url.searchParams.get("battery") || null,
  };
}

function clamp(str, max) {
  const s = String(str ?? "");
  return s.length > max ? `${s.slice(0, max - 1).trimEnd()}…` : s;
}

function compactResponse({ transcript = "", reply = "", status = "ok", title = "Sally", mode = "reply" }) {
  const safeReply = clamp(reply, DEVICE_REPLY_MAX);
  const safeTranscript = clamp(transcript, DEVICE_TRANSCRIPT_MAX);
  return {
    transcript: safeTranscript,
    reply: safeReply,
    status,
    display: {
      title: clamp(title, 20),
      body: safeReply || safeTranscript || status,
      mode,
    },
  };
}

async function forwardToModal(audio, contentType, metadata) {
  if (!MODAL_PROMPT_URL) throw new Error("MODAL_PROMPT_URL is not set");
  const url = new URL(MODAL_PROMPT_URL);
  for (const [key, value] of Object.entries(metadata)) {
    if (value !== null && value !== undefined) url.searchParams.set(key, String(value));
  }
  const headers = {
    "content-type": contentType || "audio/wav",
    "x-device-id": metadata.deviceId,
  };
  if (metadata.temperature !== null) headers["x-temperature-c"] = String(metadata.temperature);
  if (metadata.humidity !== null) headers["x-humidity-percent"] = String(metadata.humidity);
  if (MODAL_API_TOKEN) headers.authorization = `Bearer ${MODAL_API_TOKEN}`;

  const modalRes = await fetch(url, {
    method: "POST",
    headers,
    body: audio,
    signal: AbortSignal.timeout(MODAL_TIMEOUT_MS),
  });
  const text = await modalRes.text();
  if (!modalRes.ok) throw new Error(`Modal ${modalRes.status}: ${text}`);
  try {
    return JSON.parse(text);
  } catch {
    return compactResponse({ reply: text.trim(), title: "Modal" });
  }
}

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, `http://${req.headers.host}`);

  if (req.method === "GET" && url.pathname === "/health") {
    return sendJson(res, 200, {
      ok: true,
      target: COMMAND_CONFIG.target,
      workspace: COMMAND_CONFIG.workspace,
      allowWrites: COMMAND_CONFIG.allowWrites,
      model: CLAUDE_MODEL,
      modal: Boolean(MODAL_PROMPT_URL),
    });
  }

  if (req.method === "POST" && url.pathname === "/prompt") {
    const t0 = Date.now();
    try {
      const ctype = req.headers["content-type"] || "";
      const metadata = sensorMetadata(req, url);
      let transcript;

      // JSON { "text": "..." } path — handy for testing without hardware.
      if (ctype.includes("application/json")) {
        let body;
        try {
          body = JSON.parse((await readBody(req)).toString("utf8") || "{}");
        } catch {
          return sendJson(res, 400, { error: "invalid JSON body" });
        }
        transcript = (typeof body.text === "string" ? body.text : "").trim();
        if (!transcript) return sendJson(res, 400, { error: "empty text" });
        metadata.deviceId = body.deviceId || metadata.deviceId;
        metadata.temperature = Number.isFinite(Number(body.temperature)) ? Number(body.temperature) : metadata.temperature;
        metadata.humidity = Number.isFinite(Number(body.humidity)) ? Number(body.humidity) : metadata.humidity;
      } else {
        // Audio path — device uploads WAV/PCM bytes.
        const audio = await readBody(req);
        if (audio.length < 44) return sendJson(res, 400, { error: "no audio" });
        if (COMMAND_CONFIG.target === "modal" && !TEST_MODE) {
          const modalJson = await forwardToModal(audio, ctype, metadata);
          return sendJson(res, 200, compactResponse({
            transcript: modalJson.transcript || "",
            reply: modalJson.reply || modalJson.display?.body || "",
            status: modalJson.status || "ok",
            title: modalJson.display?.title || "Sally",
            mode: modalJson.display?.mode || "reply",
          }));
        }
        transcript = await transcribe(audio, ctype);
        if (!transcript) return sendJson(res, 422, { error: "could not transcribe" });
      }

      console.log(`> "${transcript}"`, metadata);
      const reply = await dispatchCommand(transcript);
      console.log(`< "${reply}"  (${Date.now() - t0}ms)`);
      return sendJson(res, 200, compactResponse({ transcript, reply }));
    } catch (err) {
      console.error("prompt error:", err.message);
      // Oversized upload -> 413; upstream timeout -> 504; everything else -> 500.
      let code = 500;
      if (/too large/i.test(err.message)) code = 413;
      else if (err.name === "TimeoutError" || /timed out/i.test(err.message)) code = 504;
      return sendJson(res, code, compactResponse({ status: "error", reply: err.message, title: "Error", mode: "error" }));
    }
  }

  sendJson(res, 404, { error: "not found" });
});

server.listen(PORT, () => {
  console.log(`Sally Dial bridge on http://0.0.0.0:${PORT}`);
  console.log(`Target: ${COMMAND_CONFIG.target} | workspace: ${COMMAND_CONFIG.workspace} | writes: ${COMMAND_CONFIG.allowWrites}`);
  if (!ELEVENLABS_API_KEY) console.warn("!! ELEVENLABS_API_KEY unset — only the JSON /prompt {text} path will work");
});
