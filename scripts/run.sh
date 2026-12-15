#!/bin/sh
# Starts the engine. On Termux it asks Android not to suspend Termux while the engine works (termux-wake-lock).
cd "$(dirname "$0")/.."
sh ./scripts/init_environment.sh >/dev/null
BIN=build/aip-engine; [ -x "$BIN" ] || BIN=build-cmake/aip-engine
[ -x "$BIN" ] || { echo "engine is not built yet: sh ./scripts/build.sh"; exit 1; }
command -v termux-wake-lock >/dev/null 2>&1 && termux-wake-lock && trap 'termux-wake-unlock 2>/dev/null' EXIT INT TERM
"$BIN" --root . "$@"
