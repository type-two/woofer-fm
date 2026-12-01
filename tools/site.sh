#!/bin/sh
# Make the public site: for each firmware a front page, a web installer (Chrome or Edge), its manual, the firmware
# running in the browser, and the package to download.
#   tools/site.sh VERSION [APP...]      -> build/site/APP/...   (APP defaults to cats dog parrot)
# Needs emcc (brew install emscripten) for the in-browser version. Nothing is uploaded: build/site is for a
# gh-pages branch, or any web server with https (the installer's Web MIDI needs https or localhost).
set -e
cd "$(dirname "$0")/.."
V="${1:?usage: tools/site.sh VERSION [APP...]}"; shift
[ $# -gt 0 ] || set -- cats dog parrot
PY=base/.venv/bin/python
export JIELI_TOOLCHAIN="$(cd base/.toolchain/jieli/toolchain && pwd)" AC79_SDK="$(cd base/.toolchain/ac79-sdk && pwd)"
mkdir -p build/site
for APP in "$@"; do
    NAME="$(sed -n 's/^name *= *"\([^"]*\)".*/\1/p' "apps/$APP/fm1.toml" | tr 'A-Z' 'a-z')"
    "$PY" base/tools/build.py "apps/$APP" --no-ble --release "$V"
    "$PY" base/tools/build.py "apps/$APP" --no-ble --web --release "$V"
    rm -rf "build/site/$APP"
    "$PY" base/tools/make_site.py "apps/$APP" "apps/$APP/build/$NAME-usb-$V.fwsc" "$V" "build/site/$APP"
done
cp LICENSE NOTICE build/site/
