# Sally Dial 🥗📞

A palm-sized voice remote for AI — hold the button, ask out loud, and the answer
appears on a 1-inch screen a few seconds later. Built for the kitchen: hands
covered in flour, no phone required.

Sally Dial is a [HeySalad](https://heysalad.io) hardware experiment. The device
itself is deliberately dumb and cheap — no AI on board, no API keys stored. It
records your voice and streams it to a cloud pipeline that does the thinking.

## How it works

```mermaid
flowchart TD
    A["Sally Dial puck<br/>ESP32-S3, hold to talk"] -->|"16 kHz WAV over WiFi"| B["Bridge<br/>Node server on :8787"]
    B -->|"raw audio + sensor headers"| C["Modal cloud endpoint"]
    subgraph C ["Modal cloud endpoint (serverless)"]
        D["ElevenLabs<br/>speech-to-text"] --> E["Linkup<br/>fresh web facts (optional)"]
        E --> F["Anthropic Claude<br/>short reply"]
    end
    C -->|"{ transcript, reply, title }"| B
    B --> G["160×80 display<br/>title + two-line reply"]
```

1. **Hold the onboard button and speak.** The puck records up to 6 seconds of
   16 kHz mono audio from a PDM microphone.
2. **Release.** The WAV is POSTed over WiFi to a small bridge server, together
   with live temperature/humidity readings from the puck's DHT11 sensor.
3. **The bridge forwards to a Modal serverless endpoint**, which runs the AI
   pipeline: ElevenLabs `scribe_v1` transcribes the audio; if the question
   needs fresh facts ("price", "calories", "weather"…), Linkup does a live web
   lookup; Claude writes an answer of at most two short sentences, aware it is
   speaking through a tiny screen — and can use the real measured fridge
   temperature for food-safety questions.
4. **The reply comes back as compact JSON** (`title` ≤ 20 chars, `reply` ≤ 200)
   and is drawn on the 0.96" IPS display. Three beeps mean success.

Measured round trip on real hardware: **4–11 seconds**, comfortably inside the
firmware's 30-second timeout. The Linkup web-retrieval step accounts for the
upper end.

## Hardware

Built on the **Axiometa Genesis Mini v1 rev2** (ESP32-S3) with four plug-in
modules:

| Port | Module | Role |
|------|--------|------|
| 1 | Passive buzzer | Audio feedback (listening / sent / success / error) |
| 2 | 0.96" IPS LCD (160×80, ST7735) | Shows the reply |
| 3 | DHT11 | Temperature + humidity, sent with every question |
| 4 | PDM microphone | Voice capture |
| — | Onboard user button (GPIO 45) | Push-to-talk |

Full pin map, schematic verification status, and interaction flow:
[firmware/HARDWARE.md](firmware/HARDWARE.md).

## Repository layout

| Directory | What it is | Stack |
|-----------|-----------|-------|
| [`firmware/`](firmware/) | Device firmware — audio capture, display, sensors, WiFi upload | C, ESP-IDF 5.2 |
| [`bridge/`](bridge/) | LAN bridge the device talks to; forwards audio to the cloud | Node.js, zero deps beyond the Anthropic SDK |
| [`modal/`](modal/) | The AI pipeline — STT → retrieval → Claude → compact reply | Python, Modal, FastAPI |

## Quick start

Each component has its own README with full instructions. The short version:

### 1. Deploy the cloud pipeline

```bash
cd modal
modal secret create sally-dial-secrets \
    ELEVENLABS_API_KEY=... ANTHROPIC_API_KEY=... \
    LINKUP_API_KEY=... MODAL_API_TOKEN=...
modal deploy app.py        # prints your endpoint URL
./smoke.sh https://<your-endpoint>.modal.run   # end-to-end test with sample.wav
```

> **Set `MODAL_API_TOKEN`.** Without it the endpoint is publicly callable and
> anyone with the URL can spend your API budget.

### 2. Run the bridge

```bash
cd bridge
cp .env.example .env       # fill in MODAL_PROMPT_URL (+ MODAL_API_TOKEN)
npm install && npm start   # listens on 0.0.0.0:8787
npm test                   # response-shape regression tests
```

### 3. Flash the device

```bash
cd firmware
cp main/secrets.h.example main/secrets.h   # WiFi creds + your bridge's LAN IP
idf.py build
idf.py -p /dev/cu.usbmodem101 flash monitor
```

Wait for **"Ready / Hold button"** on the display, then hold the small button
on the main board and ask something.

## Design decisions

- **No secrets on the device.** The puck only knows your WiFi and the bridge's
  LAN address. API keys live in a Modal secret, server-side.
- **The device protocol is dumb on purpose.** Raw WAV up, small JSON down.
  Any backend that speaks it can drive the puck — the bridge also has local
  STT and coding-agent targets (`codex`, `claude`) for hacking.
- **Replies are pre-clamped server-side** so the firmware's 1 KB response
  buffer can never be truncated mid-JSON.
- **Fresh-fact retrieval is keyword-gated** rather than always-on, keeping
  latency and API spend down for questions Claude can answer alone.

## Secret hygiene

This is a public repo. `secrets.h`, `.env`, and friends are gitignored;
templates ship as `*.example`. A regression scan runs in CI on every push and
fails the build if anything that looks like a real credential, private URL, or
personal identifier appears:

```bash
./scripts/check-secrets.sh
```

## Status

Validated live on real hardware (July 2026): full voice → cloud → display
round trip, all pin assignments confirmed. Known limitation: long replies are
truncated to one 25-character line on the display — word-wrap is the next
firmware task.

---

Made by [HeySalad](https://heysalad.io) — Peter Machona.

## License

Copyright (C) 2026 HeySalad Inc.

Licensed under the GNU Affero General Public License v3.0 only (AGPL-3.0-only). See [LICENSE](LICENSE) and [NOTICE](NOTICE). If you run a modified version of this software to provide a network service, the AGPL requires you to offer its users the corresponding source code. Versions published before this change remain under their previous licence.
