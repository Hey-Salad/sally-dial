# Sally Dial — Modal endpoint

The cloud brain for the bridge's `modal` target. It receives the raw device WAV
and owns the whole pipeline:

```
raw WAV + X-* headers
   -> ElevenLabs speech-to-text
   -> optional Linkup web retrieval (only for "fresh fact" questions)
   -> Anthropic Claude reasoning
   -> compact { transcript, reply, status, title, display } for a 160x80 screen
```

See [`app.py`](app.py). The core pipeline (`build_reply`) is a plain function
with no Modal imports, so it can be read/tested independently of the web layer.

## Contract

- **Request:** `POST /` with raw WAV/PCM bytes as the body.
  - Headers: `X-Device-Id`, `X-Temperature-C`, `X-Humidity-Percent`, and an
    optional `Authorization: Bearer <token>`. The bridge also mirrors the sensor
    values as query params; the endpoint reads either.
- **Response:** JSON with at least `{ transcript, reply, status, title }` plus a
  `display: { title, body, mode }` block. `title` ≤ 20 chars, `reply` a couple of
  short lines — sized for the display.
- `GET /` is a health probe: `{ ok, model, stt, retrieval, auth }`.

## Secrets (never hardcoded)

Injected as env vars via a Modal secret named `sally-dial-secrets`:

| Env var | Required | Purpose |
| --- | --- | --- |
| `ELEVENLABS_API_KEY` | yes | speech-to-text |
| `ANTHROPIC_API_KEY` | yes | Claude reasoning |
| `LINKUP_API_KEY` | no | enables web retrieval; omit to disable |
| `MODAL_API_TOKEN` | no | if set, the endpoint requires `Authorization: Bearer <token>` |

Create/update it:

```bash
modal secret create sally-dial-secrets \
    ELEVENLABS_API_KEY=... \
    ANTHROPIC_API_KEY=... \
    LINKUP_API_KEY=... \
    --force
# add MODAL_API_TOKEN=... to require bearer auth
```

Optional tuning (also env vars on the same secret): `MODAL_CLAUDE_MODEL`
(default `claude-haiku-4-5-20251001` — cheap/fast; bump to `claude-sonnet-5` or
`claude-opus-4-8` for more reasoning), `MODAL_CLAUDE_MAX_TOKENS`,
`ELEVENLABS_STT_MODEL`, `LINKUP_DEPTH`.

## Deploy

```bash
pip install modal                       # once
modal token set --token-id ... --token-secret ... --profile=<name>
modal profile activate <name>
modal deploy app.py                     # prints the https://...modal.run URL
# iterate with hot reload + a temporary URL:
modal serve app.py
```

`modal deploy` prints the endpoint URL — that is the value for the bridge's
`MODAL_PROMPT_URL`.

## Point the bridge at it

1. In `services/sally-dial-bridge/.env` set:
   ```
   MODAL_PROMPT_URL=https://<your>--sally-dial-modal-web.modal.run
   MODAL_API_TOKEN=            # only if you set one in the Modal secret
   ```
2. Flip `services/sally-dial-bridge/sally.config.json`:
   ```json
   { "target": "modal", "workspace": "~/your-workspace", "allowWrites": false }
   ```
3. Restart the bridge. It now forwards the device WAV to Modal and only reshapes
   the returned JSON.

## Smoke test

Generate a real spoken sample (macOS), then curl the endpoint:

```bash
say -o /tmp/sample.aiff "how many calories are in two large eggs"
afconvert -f WAVE -d LEI16@16000 -c 1 /tmp/sample.aiff sample.wav

URL=https://<your>--sally-dial-modal-web.modal.run
curl -s "$URL/"                         # health

curl -s "$URL/" --data-binary @sample.wav \
  -H 'content-type: audio/wav' \
  -H 'X-Device-Id: sally-dial-genesis-mini-v1r2' \
  -H 'X-Temperature-C: 4.2' \
  -H 'X-Humidity-Percent: 51' | python3 -m json.tool
```

Or run [`smoke.sh`](smoke.sh):

```bash
./smoke.sh https://<your>--sally-dial-modal-web.modal.run
```

Expected shape:

```json
{ "transcript": "How many calories are in two large eggs?",
  "reply": "Two large eggs have about 147-150 calories ...",
  "status": "ok", "title": "Two Large Eggs",
  "display": { "title": "Two Large Eggs", "body": "...", "mode": "reply" } }
```

## Budget notes

ElevenLabs Creator voice minutes are the tightest constraint — the endpoint
makes exactly **one** STT call per turn. Linkup is only called for questions that
look like they need fresh facts (prices, nutrition, "today", "latest", …) so the
retrieval budget isn't spent on general knowledge. Claude defaults to Haiku 4.5
to keep the Anthropic spend low; raise the model per the tuning vars if needed.
