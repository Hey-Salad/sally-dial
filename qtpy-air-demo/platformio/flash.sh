#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 HeySalad Payments Ltd
# SPDX-License-Identifier: MIT
#
# Flash a SPECIFIC QT Py ESP32-S3 by its MAC/serial. Two identical boards sit
# on this Mac's USB bus and macOS swaps their /dev/cu.usbmodem* numbers, so
# pinning a port number flashes the wrong board. Matching on the MAC is stable
# in both app mode (VID 239A) and ROM download mode (VID 303A) — the ROM uses
# the MAC as its serial too.
#
# Usage:  ./flash.sh              # our Sally Air board (default MAC below)
#         ./flash.sh AA:BB:...    # some other board by MAC
#
# If it prints "No serial data received", the auto-reset didn't take:
#   hold BOOT (B0), tap RESET, release BOOT, then re-run this script.
set -euo pipefail

MAC="${1:-d8:3b:da:8e:f5:00}"   # Sally Air QT Py

PORT=$(pio device list --json-output \
  | python3 -c "import sys,json; d=json.load(sys.stdin); print(next((p['port'] for p in d if '${MAC}' in (p.get('hwid') or '')), ''))")

if [ -z "$PORT" ]; then
    echo "No board with MAC ${MAC} found. Connected ports:"
    pio device list
    exit 1
fi

echo "Flashing ${MAC} on ${PORT}"
pio run -t upload --upload-port "$PORT"
