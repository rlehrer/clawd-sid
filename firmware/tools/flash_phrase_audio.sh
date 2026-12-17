#!/bin/bash
# Write the phrasebook audio image to the board's "phrases" partition
# (0x800000, 2 MB; see partitions_c6_trip.csv). Touches only that range:
# NVS (Wi-Fi creds, alarms), the app and LittleFS are left alone.
#
#   firmware/tools/flash_phrase_audio.sh [port]     # default: the first /dev/cu.usbmodem*
#
# Needs firmware/phrase_audio/phrases.bin (tools/make_phrase_audio.sh) and a
# firmware with the new partition table already uploaded once (the regular
# `pio run -t upload` writes the table; without it the board reports
# "no phrases partition" and the image just sits unused).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
IMG="$HERE/../phrase_audio/phrases.bin"
OFFSET=0x800000
PART_SIZE=$((0x200000))

[ -f "$IMG" ] || { echo "No $IMG - run tools/make_phrase_audio.sh first"; exit 1; }
size=$(stat -f %z "$IMG")
[ "$size" -le "$PART_SIZE" ] || { echo "image ($size B) is larger than the partition"; exit 1; }

PORT="${1:-}"
if [ -z "$PORT" ]; then
    PORT=$(ls /dev/cu.usbmodem* 2>/dev/null | head -1 || true)
    [ -n "$PORT" ] || { echo "No /dev/cu.usbmodem* - plug the board in or pass the port"; exit 1; }
fi

# PlatformIO's own esptool (the one `pio run -t upload` uses).
ESPTOOL="$HOME/.platformio/penv/bin/esptool"
[ -x "$ESPTOOL" ] || ESPTOOL="$(command -v esptool || command -v esptool.py || true)"
[ -n "$ESPTOOL" ] || { echo "esptool not found (build once with pio, or pip install esptool)"; exit 1; }

echo "Writing $size B to $OFFSET on $PORT"
"$ESPTOOL" --chip esp32c6 --port "$PORT" --baud 921600 write-flash "$OFFSET" "$IMG"
echo "Done. On the board: serial 'phrase' should say image=ok."
