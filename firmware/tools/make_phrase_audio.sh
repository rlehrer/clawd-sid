#!/bin/bash
# Trip Buddy phrasebook: regenerate the phrase table and the offline audio image.
#
#   firmware/tools/make_phrase_audio.sh            # header + audio image
#   firmware/tools/make_phrase_audio.sh --fonts    # also the two subset fonts (needs npx / network once)
#
# Outputs
#   firmware/src/trip_phrases.h        committed: ids, English, pronunciation, native text, hash
#   firmware/phrase_audio/phrases.bin  gitignored: the raw "phrases" partition image (~0.5 MB)
#   firmware/phrase_audio/clips/*.wav  gitignored: one IMA ADPCM WAV per (phrase, language),
#                                      plus x00.wav ... for the extras (the Clawd alarm's
#                                      "Good morning! Time to get up!", Samantha, en_US)
#   firmware/src/font_trip_pron_44.c   committed (--fonts): Latin + macrons/pinyin tones, 44 px
#   firmware/src/font_trip_cjk_36.c    committed (--fonts): exactly the CJK characters used, 36 px
#
# Audio: macOS `say` (Kyoko = ja, Sinji = zh_HK Cantonese, Tingting = zh_CN
# Mandarin, Samantha = the English extras), then ffmpeg: trim silence, high-pass for the tiny speaker, gentle
# compression, peak-normalize to -1 dBFS, 16 kHz mono IMA ADPCM in 256-byte WAV
# blocks: the same format and rate the board already decodes for spoken
# replies (trip_adpcm.h), 8 KB per second of audio.
#
# Flash the image (board on USB; this never touches NVS or the app):
#   firmware/tools/flash_phrase_audio.sh [/dev/cu.usbmodemXXXX]
# which is esptool write_flash 0x800000 firmware/phrase_audio/phrases.bin
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
FW="$(cd "$HERE/.." && pwd)"
PHRASES_TS="${PHRASES_TS:-$HOME/projects/jumpround/src/utils/phrases.ts}"
OUT="$FW/phrase_audio"
CLIPS="$OUT/clips"
PART_SIZE=$((0x200000))          # partitions_c6_trip.csv "phrases"

[ -f "$PHRASES_TS" ] || { echo "phrases.ts not found: $PHRASES_TS (set PHRASES_TS)"; exit 1; }
command -v node >/dev/null || { echo "node is required"; exit 1; }
command -v ffmpeg >/dev/null || { echo "ffmpeg is required (brew install ffmpeg)"; exit 1; }
command -v say >/dev/null || { echo "macOS 'say' is required"; exit 1; }

# Voices: report a missing one and stop (don't install anything).
missing=0
for v in Kyoko Sinji Tingting Samantha; do
    if ! say -v '?' | grep -q "^$v "; then
        echo "MISSING VOICE: $v  (System Settings > Accessibility > Spoken Content > System Voice > Manage Voices)"
        missing=1
    fi
done
[ $missing = 0 ] || exit 1

echo "== phrase table -> src/trip_phrases.h"
node "$HERE/phrases.mjs" header "$PHRASES_TS" "$FW/src/trip_phrases.h"

echo "== audio clips"
rm -rf "$CLIPS"
mkdir -p "$CLIPS"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
node "$HERE/phrases.mjs" list "$PHRASES_TS" > "$TMP/list.tsv"
# `say` now and then hangs (the speech server stalls; seen once in 60 clips):
# give each clip 30 s, then kill it and try again, three times.
say_clip() {   # voice text out
    local try pid t
    for try in 1 2 3; do
        rm -f "$3"
        say -v "$1" -r 165 -o "$3" -- "$2" &
        pid=$!
        for t in $(seq 1 60); do
            kill -0 $pid 2>/dev/null || break
            sleep 0.5
        done
        if kill -0 $pid 2>/dev/null; then
            kill $pid 2>/dev/null; wait $pid 2>/dev/null || true
            echo "  say stalled ($1, try $try), retrying" >&2
            continue
        fi
        wait $pid && [ -s "$3" ] && return 0
    done
    echo "say failed for: $2 ($1)" >&2
    return 1
}
# say -> trim silence, high-pass, compress, peak-normalize to -1 dBFS -> 16 kHz IMA ADPCM WAV.
make_clip() {   # voice text name   (leaves the gain it applied in $gain)
    say_clip "$1" "$2" "$TMP/$3.aiff" < /dev/null
    pre="silenceremove=start_periods=1:start_threshold=-50dB,areverse,silenceremove=start_periods=1:start_threshold=-50dB,areverse,highpass=f=150,acompressor=threshold=-20dB:ratio=3:attack=5:release=80:makeup=3"
    peak=$(ffmpeg -nostdin -hide_banner -nostats -i "$TMP/$3.aiff" -af "$pre,volumedetect" -f null - 2>&1 \
           | sed -n 's/.*max_volume: \(-*[0-9.]*\) dB.*/\1/p')
    gain=$(awk -v p="${peak:-0}" 'BEGIN { printf "%.2f", -1.0 - p }')
    ffmpeg -nostdin -hide_banner -loglevel error -y -i "$TMP/$3.aiff" \
        -af "$pre,volume=${gain}dB,adelay=40,apad=pad_dur=0.12" \
        -ar 16000 -ac 1 -c:a adpcm_ima_wav -block_size 256 "$CLIPS/$3.wav"
}
while IFS=$'\t' read -r idx lang voice text; do
    make_clip "$voice" "$text" "$idx" < /dev/null
    printf '  %s %-3s %-8s %+6sdB  %s\n' "$idx" "$lang" "$voice" "$gain" "$text"
done < "$TMP/list.tsv"
echo "== extra clips"
node "$HERE/phrases.mjs" extras "$PHRASES_TS" > "$TMP/extras.tsv"
while IFS=$'\t' read -r idx tag voice text; do
    make_clip "$voice" "$text" "$idx" < /dev/null
    printf '  %s %-4s %-8s %+6sdB  %s\n' "$idx" "$tag" "$voice" "$gain" "$text"
done < "$TMP/extras.tsv"

echo "== image -> phrase_audio/phrases.bin"
node "$HERE/phrases.mjs" pack "$PHRASES_TS" "$CLIPS" "$OUT/phrases.bin"
size=$(stat -f %z "$OUT/phrases.bin")
if [ "$size" -gt "$PART_SIZE" ]; then
    echo "phrases.bin is $size B, larger than the $PART_SIZE B partition"; exit 1
fi
echo "   $size of $PART_SIZE B ($((size * 100 / PART_SIZE))%)"

if [ "${1:-}" = "--fonts" ]; then
    echo "== subset fonts"
    LVFC=(npx --yes lv_font_conv@1.5.3)
    pron=$(node "$HERE/phrases.mjs" chars "$PHRASES_TS" pron)
    cjk=$(node "$HERE/phrases.mjs" chars "$PHRASES_TS" cjk)
    # Pronunciation: Arial Bold (big, plain, has the pinyin tone letters).
    (cd "$FW/src" && "${LVFC[@]}" --font "/System/Library/Fonts/Supplemental/Arial Bold.ttf" --symbols "$pron" \
        --size 44 --format lvgl --bpp 4 --no-compress -o font_trip_pron_44.c --lv-include lvgl.h)
    # Native text: Arial Unicode has kana and both simplified and traditional Han.
    (cd "$FW/src" && "${LVFC[@]}" --font "/System/Library/Fonts/Supplemental/Arial Unicode.ttf" --symbols "$cjk" \
        --size 36 --format lvgl --bpp 4 --no-compress -o font_trip_cjk_36.c --lv-include lvgl.h)
    # lv_font_conv writes LVGL 8 descriptors; patch them for LVGL 9 (CLAUDE.md gotcha 4).
    for f in font_trip_pron_44.c font_trip_cjk_36.c; do
        node "$HERE/lvgl9_font_patch.mjs" "$FW/src/$f"
    done
fi
echo "done"
