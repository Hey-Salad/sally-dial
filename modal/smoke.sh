#!/usr/bin/env bash
# Smoke test for the deployed Sally Dial Modal endpoint.
#   ./smoke.sh https://<your>--sally-dial-modal-web.modal.run [path/to/sample.wav]
set -euo pipefail

URL="${1:-}"
WAV="${2:-$(dirname "$0")/sample.wav}"
if [ -z "$URL" ]; then
  echo "usage: $0 <modal-url> [sample.wav]" >&2
  exit 2
fi

# Generate a spoken sample on macOS if one isn't present.
if [ ! -f "$WAV" ]; then
  if command -v say >/dev/null && command -v afconvert >/dev/null; then
    echo "sample.wav missing — generating one with 'say'..."
    say -o /tmp/sally-sample.aiff "how many calories are in two large eggs"
    afconvert -f WAVE -d LEI16@16000 -c 1 /tmp/sally-sample.aiff "$WAV"
  else
    echo "no sample.wav and 'say'/'afconvert' unavailable; pass a WAV path" >&2
    exit 2
  fi
fi

echo "== GET $URL/ (health) =="
curl -fsS "$URL/"; echo

echo "== POST $URL/ (sample.wav) =="
curl -fsS "$URL/" \
  --data-binary @"$WAV" \
  -H 'content-type: audio/wav' \
  -H 'X-Device-Id: sally-dial-genesis-mini-v1r2' \
  -H 'X-Temperature-C: 4.2' \
  -H 'X-Humidity-Percent: 51' \
  ${MODAL_API_TOKEN:+-H "Authorization: Bearer $MODAL_API_TOKEN"} \
  | python3 -m json.tool
