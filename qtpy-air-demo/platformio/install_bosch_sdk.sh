#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 HeySalad Payments Ltd
# SPDX-License-Identifier: MIT
#
# Copy the Bosch BMV080 SDK blob into the SparkFun library that PlatformIO
# fetched into .pio/libdeps. Bosch's files are proprietary and gitignored —
# they live only on your machine, never in this repo.
#
# One-time setup:
#   1. Download the BMV080 SDK (accept Bosch's licence):
#        https://www.bosch-sensortec.com/products/environmental-sensors/particulate-matter-sensor/bmv080/#documents
#   2. Unzip it somewhere.
#   3. From this folder:  pio pkg install        # fetches the SparkFun library
#   4.                    ./install_bosch_sdk.sh /path/to/unzipped/bmv080-sdk
#   5.                    pio run
#
set -euo pipefail

SDK="${1:?Usage: $0 /path/to/unzipped/bosch-bmv080-sdk}"
ENV="adafruit_qtpy_esp32s3_nopsram"                 # keep in sync with platformio.ini
LIB=".pio/libdeps/${ENV}/SparkFun BMV080 Arduino Library"
ARCH="esp32s3"                                      # QT Py ESP32-S3

if [ ! -d "$LIB" ]; then
    echo "ERROR: '$LIB' not found. Run 'pio pkg install' first."
    exit 1
fi

find_one() {  # find_one <filename> [path-filter]
    local hit
    hit="$(find "$SDK" -type f -name "$1" ${2:+-path "$2"} 2>/dev/null | head -1)"
    [ -n "$hit" ] || { echo "ERROR: could not find $1 ${2:+(filter $2)} under $SDK"; exit 1; }
    printf '%s\n' "$hit"
}

echo "Locating Bosch SDK files under: $SDK"
H1="$(find_one bmv080.h)"
H2="$(find_one bmv080_defs.h)"
A1="$(find_one lib_bmv080.a "*${ARCH}*")"
A2="$(find_one lib_postProcessor.a "*${ARCH}*")"

echo "Installing into: $LIB"
cp -v "$H1" "$LIB/src/sfTk/bmv080.h"
cp -v "$H2" "$LIB/src/sfTk/bmv080_defs.h"
cp -v "$A1" "$LIB/src/${ARCH}/lib_bmv080.a"
cp -v "$A2" "$LIB/src/${ARCH}/lib_postProcessor.a"

echo "Done. Now run: pio run"
