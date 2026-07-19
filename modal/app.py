"""Sally Dial — Modal endpoint (the `modal` target of the bridge).

Fulfils the contract that services/sally-dial-bridge/server.mjs `forwardToModal()`
speaks to:

  Request:  POST with raw WAV/PCM bytes as the body.
            Headers: X-Device-Id, X-Temperature-C, X-Humidity-Percent,
                     optional Authorization: Bearer <token>.
            (The bridge also mirrors these as query params; we read either.)
  Pipeline: ElevenLabs speech-to-text
              -> optional Linkup web retrieval (fresh facts: prices, nutrition…)
              -> Anthropic Claude reasoning
              -> compact response shaping.
  Response: JSON with at least { transcript, reply, status, title }, sized for a
            160x80 display (title <= ~20 chars, reply a couple of short lines).
            A `display` object is included too, matching what the bridge reads.

Secrets are injected as env vars (never hardcoded). Create the Modal secret with:

  modal secret create sally-dial-secrets \\
      ELEVENLABS_API_KEY=... \\
      ANTHROPIC_API_KEY=... \\
      LINKUP_API_KEY=...            # optional (enables web retrieval) \\
      MODAL_API_TOKEN=...           # optional (shared bearer the bridge sends)

Deploy:  modal deploy app.py       (prints the endpoint URL -> MODAL_PROMPT_URL)
Dev:     modal serve app.py        (hot-reload, temporary URL)

The core pipeline (`build_reply`) is a plain function with no Modal imports so it
can be read, unit-tested, or reused independently of the serving layer.
"""

import json
import os

import modal

# ---- knobs (env-overridable; keep STT/Claude usage lean for the budget) -----
# ElevenLabs Creator minutes are the tightest constraint — one STT call per turn.
STT_MODEL = os.environ.get("ELEVENLABS_STT_MODEL", "scribe_v1")
# Default to the cheapest fast model; bump to claude-sonnet-5 / claude-opus-4-8
# via the secret if you want more reasoning power.
CLAUDE_MODEL = os.environ.get("MODAL_CLAUDE_MODEL", "claude-haiku-4-5-20251001")
CLAUDE_MAX_TOKENS = int(os.environ.get("MODAL_CLAUDE_MAX_TOKENS", "320"))
LINKUP_DEPTH = os.environ.get("LINKUP_DEPTH", "standard")  # "standard" is cheaper
HTTP_TIMEOUT = float(os.environ.get("MODAL_HTTP_TIMEOUT", "30"))

TITLE_MAX = 20      # fits the 160x80 header
REPLY_MAX = 200     # a couple of short lines

SYSTEM = (
    "You are Sally, a kitchen/fridge voice assistant answering through a small "
    "handheld device with a tiny 160x80 screen. Reply in at most two short "
    "sentences, plain text only — no markdown, lists, or code. Be direct and "
    "useful; if you truly don't know, say so briefly. When fridge temperature "
    "or humidity is provided, use it only if the question is about food safety "
    "or storage."
)

# Words that suggest the answer needs fresh, external facts worth a Linkup call.
_FRESH_HINTS = (
    "price", "cost", "how much", "cheap", "deal", "offer", "today", "todays",
    "tonight", "now", "latest", "current", "news", "weather", "forecast",
    "in stock", "near me", "open", "hours", "nutrition", "calories", "calorie",
    "how many calories", "recipe for", "substitute for", "recall",
)

app = modal.App("sally-dial-modal")

image = modal.Image.debian_slim(python_version="3.12").pip_install(
    "anthropic>=0.69",
    "httpx>=0.27",
    "fastapi[standard]>=0.115",
)


# ----------------------------------------------------------------------------
# Pipeline pieces — plain functions, no Modal dependency.
# ----------------------------------------------------------------------------
def _clamp(text: str, limit: int) -> str:
    text = " ".join((text or "").split())
    return (text[: limit - 1].rstrip() + "…") if len(text) > limit else text


def transcribe(audio: bytes, content_type: str) -> str:
    """ElevenLabs speech-to-text. One call per turn to conserve voice minutes."""
    import httpx

    key = os.environ.get("ELEVENLABS_API_KEY")
    if not key:
        raise RuntimeError("ELEVENLABS_API_KEY is not set")
    files = {"file": ("audio.wav", audio, content_type or "audio/wav")}
    data = {"model_id": STT_MODEL}
    with httpx.Client(timeout=HTTP_TIMEOUT) as client:
        resp = client.post(
            "https://api.elevenlabs.io/v1/speech-to-text",
            headers={"xi-api-key": key},
            files=files,
            data=data,
        )
    if resp.status_code != 200:
        raise RuntimeError(f"ElevenLabs STT {resp.status_code}: {resp.text[:200]}")
    return (resp.json().get("text") or "").strip()


def needs_retrieval(transcript: str) -> bool:
    if not os.environ.get("LINKUP_API_KEY"):
        return False
    low = transcript.lower()
    return any(h in low for h in _FRESH_HINTS)


def retrieve(transcript: str) -> str:
    """Optional Linkup web retrieval. Best-effort: never breaks the turn."""
    import httpx

    key = os.environ.get("LINKUP_API_KEY")
    if not key:
        return ""
    try:
        with httpx.Client(timeout=HTTP_TIMEOUT) as client:
            resp = client.post(
                "https://api.linkup.so/v1/search",
                headers={"Authorization": f"Bearer {key}", "Content-Type": "application/json"},
                json={"q": transcript, "depth": LINKUP_DEPTH, "outputType": "sourcedAnswer"},
            )
        if resp.status_code != 200:
            return ""
        data = resp.json()
        answer = (data.get("answer") or "").strip()
        return answer[:800]
    except Exception:
        return ""  # retrieval is a nice-to-have, not a hard dependency


def reason(transcript: str, context: str, meta: dict) -> dict:
    """Anthropic Claude -> compact {title, reply}. Falls back to plain text."""
    import anthropic

    if not os.environ.get("ANTHROPIC_API_KEY"):
        raise RuntimeError("ANTHROPIC_API_KEY is not set")

    parts = []
    temp, hum = meta.get("temperature"), meta.get("humidity")
    if temp is not None:
        parts.append(f"Fridge temperature: {temp} C.")
    if hum is not None:
        parts.append(f"Fridge humidity: {hum} %.")
    if context:
        parts.append(f"Fresh web facts (may help):\n{context}")
    parts.append(f'User said: "{transcript}"')
    parts.append(
        "Respond ONLY with a compact JSON object: "
        '{"title": "<=20 chars", "reply": "<=2 short sentences"}. No other text.'
    )

    client = anthropic.Anthropic()
    msg = client.messages.create(
        model=CLAUDE_MODEL,
        max_tokens=CLAUDE_MAX_TOKENS,
        system=SYSTEM,
        messages=[{"role": "user", "content": "\n\n".join(parts)}],
    )
    text = "".join(b.text for b in msg.content if getattr(b, "type", None) == "text").strip()

    title, reply = "Sally", text
    try:
        start, end = text.find("{"), text.rfind("}")
        if start != -1 and end != -1:
            obj = json.loads(text[start : end + 1])
            reply = str(obj.get("reply") or reply)
            title = str(obj.get("title") or title)
    except Exception:
        pass  # model didn't return clean JSON — use the raw text as the reply
    return {"title": _clamp(title, TITLE_MAX), "reply": _clamp(reply, REPLY_MAX)}


def build_reply(audio: bytes, content_type: str, meta: dict) -> dict:
    """Full pipeline: STT -> optional retrieval -> reasoning -> compact shape."""
    transcript = transcribe(audio, content_type)
    if not transcript:
        return {
            "transcript": "",
            "reply": "I didn't catch that.",
            "status": "empty",
            "title": "No speech",
            "display": {"title": "No speech", "body": "I didn't catch that.", "mode": "error"},
        }
    context = retrieve(transcript) if needs_retrieval(transcript) else ""
    shaped = reason(transcript, context, meta)
    return {
        "transcript": transcript,
        "reply": shaped["reply"],
        "status": "ok",
        "title": shaped["title"],
        "display": {"title": shaped["title"], "body": shaped["reply"], "mode": "reply"},
    }


def _num(value):
    try:
        return float(value)
    except (TypeError, ValueError):
        return None


# ----------------------------------------------------------------------------
# Serving layer — FastAPI behind Modal's ASGI adapter.
# ----------------------------------------------------------------------------
@app.function(
    image=image,
    secrets=[modal.Secret.from_name("sally-dial-secrets")],
    timeout=120,
    max_containers=4,
)
@modal.asgi_app()
def web():
    from fastapi import FastAPI, Request
    from fastapi.responses import JSONResponse

    api = FastAPI()

    @api.get("/")
    def health():
        return {
            "ok": True,
            "model": CLAUDE_MODEL,
            "stt": STT_MODEL,
            "retrieval": bool(os.environ.get("LINKUP_API_KEY")),
            "auth": bool(os.environ.get("MODAL_API_TOKEN")),
        }

    @api.post("/")
    async def prompt(request: Request):
        # Optional shared-bearer auth. Only enforced if MODAL_API_TOKEN is set.
        expected = os.environ.get("MODAL_API_TOKEN")
        if expected:
            got = request.headers.get("authorization", "")
            if got != f"Bearer {expected}":
                return JSONResponse({"status": "error", "error": "unauthorized"}, status_code=401)

        audio = await request.body()
        if len(audio) < 44:
            return JSONResponse({"status": "error", "error": "no audio"}, status_code=400)

        q = request.query_params
        meta = {
            "deviceId": request.headers.get("x-device-id") or q.get("deviceId") or "unknown",
            "temperature": _num(request.headers.get("x-temperature-c") or q.get("temperature")),
            "humidity": _num(request.headers.get("x-humidity-percent") or q.get("humidity")),
        }

        try:
            result = build_reply(audio, request.headers.get("content-type", "audio/wav"), meta)
            return JSONResponse(result)
        except Exception as err:  # STT/Claude failure -> surface to the bridge
            return JSONResponse(
                {
                    "status": "error",
                    "error": str(err)[:200],
                    "reply": "Sorry, something went wrong.",
                    "title": "Error",
                    "transcript": "",
                    "display": {"title": "Error", "body": "Something went wrong.", "mode": "error"},
                },
                status_code=502,
            )

    return api
