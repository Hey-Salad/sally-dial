#!/usr/bin/env bash
# Regression scan: fail if anything resembling a real credential or private
# detail is present in tracked files. Runs locally and in CI (see
# .github/workflows/ci.yml). Add patterns here whenever a new class of secret
# enters the project — this file is the contract that keeps the repo public.
set -euo pipefail
cd "$(dirname "$0")/.."

fail=0

scan() {
  local label="$1" pattern="$2"
  # Only scan files tracked by git (or all files if not yet committed),
  # excluding this script and the sample audio.
  local hits
  hits=$(git ls-files -c -o --exclude-standard \
    | grep -v -e '^scripts/check-secrets.sh$' -e '\.wav$' \
    | xargs grep -lniE "$pattern" 2>/dev/null || true)
  if [ -n "$hits" ]; then
    echo "FAIL [$label]:"
    echo "$hits" | sed 's/^/  /'
    fail=1
  else
    echo "ok   [$label]"
  fi
}

# Real API key shapes (not the placeholder assignments in *.example files)
scan "anthropic key"      'sk-ant-[a-z0-9_-]{8,}'
scan "generic hex secret" '\b[a-f0-9]{48,}\b'
scan "elevenlabs key"     '\bsk_[a-f0-9]{16,}\b'
scan "private key block"  'BEGIN( RSA| EC| OPENSSH)? PRIVATE KEY'

# Env assignments with a real-looking value (template files keep them empty)
scan "filled env secret"  '^(ANTHROPIC_API_KEY|ELEVENLABS_API_KEY|LINKUP_API_KEY|MODAL_API_TOKEN|MODAL_PROMPT_URL)=[^<[:space:]]{6,}'

# Personal / deployment-specific details that must stay out of the public repo
scan "personal modal url" 'peter-36009'
scan "home directory"     '/Users/[a-z]'
scan "mac address"        '\b[0-9a-f]{2}(:[0-9a-f]{2}){5}\b'

# WiFi credentials: any non-placeholder value in a WIFI_SSID/WIFI_PASS define
wifi_hits=$(git ls-files -c -o --exclude-standard | xargs grep -hE '#define WIFI_(SSID|PASS)' 2>/dev/null \
  | grep -v -e 'your-wifi-name' -e 'your-wifi-password' || true)
if [ -n "$wifi_hits" ]; then
  echo "FAIL [wifi credentials]:"
  echo "$wifi_hits" | sed 's/^/  /'
  fail=1
else
  echo "ok   [wifi credentials]"
fi

# Files that must never be tracked
for f in bridge/.env bridge/.env.save firmware/main/secrets.h; do
  if git ls-files --error-unmatch "$f" >/dev/null 2>&1; then
    echo "FAIL [tracked secret file]: $f"
    fail=1
  fi
done
echo "ok   [no secret files tracked]"

if [ "$fail" -ne 0 ]; then
  echo
  echo "Secret scan failed — remove the flagged content before committing."
  exit 1
fi
echo
echo "Secret scan clean."
