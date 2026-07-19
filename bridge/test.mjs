// Lightweight, dependency-free smoke test for the Sally Dial bridge.
//
// Runs the real server.mjs with SALLY_TEST_MODE=1, which stubs the two network
// calls (ElevenLabs STT + command dispatch) so no API keys or CLIs are needed.
// It then drives POST /prompt for both a JSON {text} body and a raw audio body
// and asserts the { transcript, reply, status, display } response shape.
//
//   node test.mjs      (or: npm test)

import { spawn } from "node:child_process";
import assert from "node:assert/strict";

const PORT = Number(process.env.TEST_PORT || 8799);
const BASE = `http://127.0.0.1:${PORT}`;

let failures = 0;
function check(name, fn) {
  return Promise.resolve()
    .then(fn)
    .then(() => console.log(`  ok  - ${name}`))
    .catch((err) => {
      failures++;
      console.error(`  FAIL- ${name}\n        ${err.message}`);
    });
}

// A valid response the device can render: the documented shape, all fields present.
function assertShape(json) {
  assert.equal(typeof json.transcript, "string", "transcript is a string");
  assert.equal(typeof json.reply, "string", "reply is a string");
  assert.equal(typeof json.status, "string", "status is a string");
  assert.ok(json.display && typeof json.display === "object", "display object present");
  assert.equal(typeof json.display.title, "string", "display.title is a string");
  assert.equal(typeof json.display.body, "string", "display.body is a string");
  assert.equal(typeof json.display.mode, "string", "display.mode is a string");
  // Must stay small enough for the 160x80 display / firmware read buffer.
  assert.ok(json.display.title.length <= 20, "title <= 20 chars");
  assert.ok(json.reply.length <= 320, "reply is compact");
}

async function waitForHealth(timeoutMs = 8000) {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    try {
      const res = await fetch(`${BASE}/health`);
      if (res.ok) return res.json();
    } catch {
      /* not up yet */
    }
    await new Promise((r) => setTimeout(r, 150));
  }
  throw new Error("server did not become healthy in time");
}

const child = spawn(process.execPath, ["server.mjs"], {
  cwd: new URL(".", import.meta.url).pathname,
  env: { ...process.env, SALLY_TEST_MODE: "1", PORT: String(PORT), ELEVENLABS_API_KEY: "" },
  stdio: ["ignore", "pipe", "pipe"],
});
child.stderr.on("data", (d) => process.env.DEBUG && process.stderr.write(d));

try {
  const health = await waitForHealth();
  await check("GET /health reports ok + a target", () => {
    assert.equal(health.ok, true);
    assert.equal(typeof health.target, "string");
  });

  await check("POST /prompt JSON {text} returns the display shape", async () => {
    const res = await fetch(`${BASE}/prompt`, {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ text: "what is the capital of Malawi" }),
    });
    assert.equal(res.status, 200);
    const json = await res.json();
    assertShape(json);
    assert.equal(json.transcript, "what is the capital of Malawi", "transcript echoes text");
    assert.ok(json.reply.length > 0, "reply is non-empty");
  });

  await check("POST /prompt audio body returns the display shape", async () => {
    // 44-byte minimal WAV header is enough to pass the length gate; TEST_MODE
    // stubs transcription so the bytes need not be real audio.
    const wav = Buffer.alloc(64, 0);
    wav.write("RIFF", 0);
    wav.write("WAVE", 8);
    const res = await fetch(`${BASE}/prompt`, {
      method: "POST",
      headers: {
        "content-type": "audio/wav",
        "x-device-id": "test-device",
        "x-temperature-c": "4.2",
        "x-humidity-percent": "51",
      },
      body: wav,
    });
    assert.equal(res.status, 200);
    const json = await res.json();
    assertShape(json);
    assert.ok(json.transcript.length > 0, "audio path produced a transcript");
  });

  await check("POST /prompt empty JSON body is rejected with 400", async () => {
    const res = await fetch(`${BASE}/prompt`, {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({}),
    });
    assert.equal(res.status, 400);
  });

  await check("POST /prompt malformed JSON is rejected with 400", async () => {
    const res = await fetch(`${BASE}/prompt`, {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: "{not json",
    });
    assert.equal(res.status, 400);
  });
} finally {
  child.kill("SIGTERM");
}

if (failures) {
  console.error(`\n${failures} check(s) failed`);
  process.exit(1);
}
console.log("\nall checks passed");
process.exit(0);
