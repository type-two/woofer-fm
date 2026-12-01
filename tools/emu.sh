#!/bin/sh
# Run a built package in the fm1-emu chip emulator (the real compiled code, not the Mac simulator), in Docker.
#   tools/emu.sh APP [MS] [KEYS] [SNAPS]
#     MS     how long to run, in ms (4500)
#     KEYS   fm1-emu's input script, e.g. '2500-3800:n7,4000:PLAY,4200:enc0:+3,4300:midi:903c64'
#     SNAPS  when to save the screen, e.g. 2000,3200
# Writes apps/APP/build/emu/CHIP.wav and CHIP_MS.bmp for both flash chips an FM-1 can have.
# The emulator is built once from third_party/fm1-emu (see README) and lives in the main checkout.
set -e
cd "$(dirname "$0")/.."
APP="${1:-starter}"; MS="${2:-4500}"; KEYS="${3:-2500-3800:n7}"; SNAPS="${4:-2000,3200}"
EMU="${FM3000_HOME:-$HOME/Documents/FM-3000}/third_party/emu-target"
[ -x "$EMU/release/fm1-emu" ] || { echo "emu.sh: no emulator in $EMU (README: The chip emulator)"; exit 1; }
PKG="${FM3000_PKG:-$(ls apps/$APP/build/*-usb.fwsc 2>/dev/null | head -1)}"   # FM3000_PKG: another package of the app, e.g. its Bluetooth build
[ -n "$PKG" ] || { echo "emu.sh: build first: ./build.sh $APP"; exit 1; }
OUT="$PWD/apps/$APP/build/emu"; mkdir -p "$OUT/work"; cp "$PKG" "$OUT/pkg.fwsc"
for chip in uc25hq80 p25q80; do
    docker run --rm --network none -v "$EMU":/target:ro -v "$OUT":/out -w /out debian:trixie-slim sh -c \
        "/target/release/fm1-emu --fwsc pkg.fwsc --flash-chip $chip --ms $MS --keys '$KEYS' --wav $chip.wav --snap $SNAPS 2>&1 | grep -E '^(time|wav|lcd|fault|panic)' ; for f in work/lcd_*.bmp; do mv \$f ${chip}_\${f#work/lcd_}; done"
done
ls "$OUT"
