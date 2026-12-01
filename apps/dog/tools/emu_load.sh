#!/bin/sh
# The audio interrupt's load in the fm1-emu chip emulator: what tools/emu.sh runs, on one flash chip, with the
# emulator's "cpu0: N% in an ISR" line kept (emu.sh filters it out).
#   apps/dog/tools/emu_load.sh [MS] [KEYS] [NAME] [SNAPS]
#     MS    how long to run, in ms (9000)
#     KEYS  fm1-emu's input script (default: PLAY at 2.5 s, which starts walk 1)
#     NAME  the output's name in apps/dog/build/emu-load/ (load): NAME.wav, NAME.txt
# The emulator counts one instruction a cycle at 240 MHz, so 240 M ISR instructions a second would be 100 %.
set -e
cd "$(dirname "$0")/../../.."
MS="${1:-9000}"; KEYS="${2:-2500:PLAY}"; NAME="${3:-load}"; SNAPS="${4:-3000}"
EMU="${FM3000_HOME:-$HOME/Documents/FM-3000}/third_party/emu-target"
[ -x "$EMU/release/fm1-emu" ] || { echo "emu_load.sh: no emulator in $EMU (README: The chip emulator)"; exit 1; }
PKG=$(ls apps/dog/build/*-usb.fwsc 2>/dev/null | head -1)
[ -n "$PKG" ] || { echo "emu_load.sh: build first: ./build.sh dog"; exit 1; }
OUT="$PWD/apps/dog/build/emu-load"; mkdir -p "$OUT/work-$NAME/work"; cp "$PKG" "$OUT/$NAME.fwsc"
docker run --rm --network none -v "$EMU":/target:ro -v "$OUT":/out -w "/out/work-$NAME" debian:trixie-slim sh -c \
    "/target/release/fm1-emu --fwsc ../$NAME.fwsc --flash-chip uc25hq80 --ms $MS --keys '$KEYS' --wav ../$NAME.wav --snap $SNAPS 2>&1" > "$OUT/$NAME.txt"
grep -E '^(cpu0|time|wav|lcd|fault|panic)' "$OUT/$NAME.txt"
