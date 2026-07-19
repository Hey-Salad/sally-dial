# Sally Dial — local bridge

Receives audio from the Genesis device over WiFi, transcribes it with **ElevenLabs**,
routes the text to a configured local tool or forwards the raw WAV to Modal,
and returns compact JSON for the device display.

```
[Genesis device] --WiFi POST /prompt (WAV + sensor headers)--> [bridge] --> { transcript, reply, status, display }
```

## Command routing

The non-secret `sally.config.json` controls the destination:

```json
{
  "target": "codex",
  "workspace": "~/your-workspace",
  "allowWrites": false
}
```

### The four targets

| `target` | What runs | STT done by | Needs on the Mac | Honours `allowWrites` | Typical use |
| --- | --- | --- | --- | --- | --- |
| `assistant` | Anthropic Messages API directly (`askClaude`) | bridge (ElevenLabs) | `ANTHROPIC_API_KEY` + `ELEVENLABS_API_KEY` | n/a (read-only, no tools) | plain Q&A, lowest latency |
| `codex` | `codex exec` (ephemeral, non-interactive) | bridge (ElevenLabs) | `codex` CLI + its auth | yes — `--sandbox read-only` vs `workspace-write` | ask/act on the local workspace |
| `claude` | Claude Code `--print` | bridge (ElevenLabs) | `claude` CLI + its auth | yes — `--permission-mode plan` vs `acceptEdits` | ask/act on the local workspace |
| `modal` | remote Modal endpoint (raw WAV forwarded) | **Modal** (ElevenLabs) | `MODAL_PROMPT_URL` (+ optional `MODAL_API_TOKEN`) | no — Modal is read-only reasoning | offload STT + web retrieval + reasoning to the cloud |

For `assistant`, `codex`, and `claude`, the bridge transcribes the WAV with
ElevenLabs first and sends only text onward. For `modal`, the raw WAV bytes and
the `X-Device-Id` / `X-Temperature-C` / `X-Humidity-Percent` headers are
forwarded to `MODAL_PROMPT_URL`, and Modal owns ElevenLabs STT, optional Linkup
web retrieval, Anthropic reasoning, and compact response shaping. See
[`../sally-dial-modal/`](../sally-dial-modal/) for that endpoint.

### `allowWrites` security posture

`allowWrites` only affects the two CLI targets (`codex`, `claude`):

- **`allowWrites: false` (default).** Codex runs `--sandbox read-only`; Claude
  Code runs `--permission-mode plan`. Neither can modify the workspace. This is
  the default for voice testing, when a mis-transcription could otherwise ask a
  tool to do the wrong thing. Keep it here until you trust the transcripts.
- **`allowWrites: true`.** Codex runs `--sandbox workspace-write`; Claude Code
  runs `--permission-mode acceptEdits`. The tool may now edit files inside
  `workspace`. It still does **not** bypass either CLI's own safety controls,
  and the per-request prompt (`commandPrompt`) forbids deleting data, changing
  credentials, deploying, purchasing, or contacting people.

Additional guardrails that hold regardless of target:

- **Speech is never passed to a shell.** The bridge spawns a fixed adapter with
  an argument array; the transcript is one of those arguments (the tool's
  prompt), never interpolated into a shell command line.
- **Work is confined to `workspace`.** Both CLIs are launched with `cwd` /
  `--cd` set to the configured workspace.
- **Secrets stay on the Mac.** The ESP32 never receives ElevenLabs, Anthropic,
  Modal, or Linkup keys; it only knows the bridge URL.
- Output is capped (assistant ≈ two sentences; CLI output to the last 4,000
  chars) and then clamped again to a device-safe size before it is returned.

Speech is never passed to a shell. The bridge starts only a named adapter with
an argument array, and the selected tool receives the transcript as its prompt.

## Run

```bash
cd services/sally-dial-bridge
cp .env.example .env      # add ANTHROPIC_API_KEY (or `ant auth login`) + ELEVENLABS_API_KEY
npm install
npm start                 # listens on :8787
```

Find the Mac's LAN IP (the device points at `http://<ip>:8787/prompt`):

```bash
ipconfig getifaddr en0
```

## Test without hardware

Automated smoke test (no API keys, no CLIs — runs the server with
`SALLY_TEST_MODE=1`, which stubs ElevenLabs STT and the command dispatch, then
asserts the `{ transcript, reply, status, display }` shape for both the JSON and
audio paths):

```bash
npm test
```

Manual, against a live bridge:

```bash
# text path (no ElevenLabs needed)
curl -s localhost:8787/prompt -H 'content-type: application/json' \
  -d '{"text":"what is the capital of Malawi"}' | jq

# audio path
curl -s localhost:8787/prompt --data-binary @sample.wav \
  -H 'content-type: audio/wav' | jq
```

## Endpoints

- `GET /health` → current target, workspace, write mode, and model
- `POST /prompt` → body is WAV/PCM audio (`content-type: audio/wav`) **or** JSON `{ "text": "..." }`; accepts `X-Device-Id`, `X-Temperature-C`, and `X-Humidity-Percent`; returns `{ transcript, reply, status, display }`.

## Modal forwarding

Set `sally.config.json` to:

```json
{
  "target": "modal",
  "workspace": "~/your-workspace",
  "allowWrites": false
}
```

Then set `MODAL_PROMPT_URL` in `.env`. `MODAL_API_TOKEN` is optional and is only
sent by the bridge as an Authorization bearer token. The ESP32 never receives
ElevenLabs, Linkup, Anthropic, Modal, or other cloud API secrets.

The endpoint that fulfils this contract lives in
[`../sally-dial-modal/`](../sally-dial-modal/) (ElevenLabs STT → optional Linkup
retrieval → Anthropic reasoning → compact `{ transcript, reply, status, title }`).
See its README for deploy + smoke-test instructions.

## Notes

- Direct-assistant replies are capped to roughly two sentences. CLI output is
  capped to the final 4,000 characters.
- `effort: "low"` keeps latency down; raise it in `server.mjs` for harder prompts.
- Audio in is expected as 16-bit PCM WAV, 16 kHz mono (what the firmware records).
- To speak the reply back later: add an ElevenLabs TTS call and return the audio (a speaker module is needed on the device — the passive buzzer can't do voice).
