#!/bin/sh
# Build one of the firmwares in apps/.
#   ./build.sh APP          the package for the FM-1: apps/APP/build/*.fwsc   (APP defaults to starter)
#   ./build.sh APP ble      the package with Bluetooth MIDI built in (apps with ble_stack = "own" only)
#   ./build.sh APP host     the same app as a Mac program, then its checks (apps/APP/tests/*.txt except screens.txt);
#                           screens and sound land in apps/APP/build/host
# First time, in the main checkout: git submodule update --init --recursive, brew install fribidi,
#   base/tools/setup_toolchain.sh --only jieli,ac79-sdk,python      (Docker must be running)
# A git worktree has no compiler of its own: it borrows the main checkout's ($FM3000_HOME, ~/Documents/FM-3000).
set -e
cd "$(dirname "$0")"
APP="${1:-starter}"
[ -f "apps/$APP/fm1.toml" ] || { echo "build.sh: no apps/$APP/fm1.toml"; exit 1; }
[ -f base/tools/build.py ] || git submodule update --init --recursive
HOME_TC="${FM3000_HOME:-$HOME/Documents/FM-3000}/base"
TC=base; [ -d base/.toolchain/jieli ] || TC="$HOME_TC"
PY="$TC/.venv/bin/python"
[ -x "$PY" ] || { echo "build.sh: no toolchain in base/ or $HOME_TC (base/tools/setup_toolchain.sh --only jieli,ac79-sdk,python)"; exit 1; }
export JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$(cd "$TC/.toolchain/jieli/toolchain" && pwd)}"
export AC79_SDK="${AC79_SDK:-$(cd "$TC/.toolchain/ac79-sdk" && pwd)}"
if [ "$2" = host ]; then
    # the command-line tools' newest SDK is one this linker cannot read; Xcode's own works
    [ "$(uname -s)" = Darwin ] && export SDKROOT="$(xcrun --sdk macosx --show-sdk-path)"
    "$PY" base/tools/build.py "apps/$APP" --host
    bin=$(ls apps/$APP/build/host/*_host)
    for t in apps/$APP/tests/*.txt; do
        [ "$(basename "$t")" = screens.txt ] && continue
        echo "$(basename "$t"): $("$bin" "$t" "apps/$APP/build/host" | tail -1)"
    done
elif [ "$2" = ble ]; then
    # Bluetooth MIDI built in. Only for an app with ble_stack = "own" in its fm1.toml (the other stack needs JieLi's SDK).
    grep -q '^ble_stack = "own"' "apps/$APP/fm1.toml" || { echo "build.sh: apps/$APP/fm1.toml has no ble_stack = \"own\""; exit 1; }
    "$PY" base/tools/build.py "apps/$APP"
else
    "$PY" base/tools/build.py "apps/$APP" --no-ble
fi
