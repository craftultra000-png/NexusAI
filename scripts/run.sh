#!/bin/sh
# Starts the engine. On Termux it asks Android not to suspend Termux while the engine works (termux-wake-lock).
cd "$(dirname "$0")/.."
sh ./scripts/init_environment.sh >/dev/null
BIN=build/aip-engine; [ -x "$BIN" ] || BIN=build-cmake/aip-engine
[ -x "$BIN" ] || { echo "engine is not built yet: sh ./scripts/build.sh"; exit 1; }
RUSTXNG_PID=
RUSTXNG_URL="${AIP_RUSTXNG_URL:-}"
RUSTXNG_BIN="${AIP_RUSTXNG_BIN:-artifacts/rustxng/v0.40.1/rustxng-v0.40.1-aarch64-android}"
RUSTXNG_LOG="${AIP_RUSTXNG_LOG:-logs/rustxng.log}"

cleanup() {
  if [ -n "$RUSTXNG_PID" ] && kill -0 "$RUSTXNG_PID" 2>/dev/null; then
    kill "$RUSTXNG_PID" 2>/dev/null || true
    wait "$RUSTXNG_PID" 2>/dev/null || true
  fi
  command -v termux-wake-unlock >/dev/null 2>&1 && termux-wake-unlock 2>/dev/null || true
}
trap cleanup EXIT INT TERM

command -v termux-wake-lock >/dev/null 2>&1 && termux-wake-lock

# Start the bundled RustXNG automatically so Termux only needs one session.
# An explicitly supplied AIP_RUSTXNG_URL always takes precedence and is never stopped here.
if [ -z "$RUSTXNG_URL" ] && [ -x "$RUSTXNG_BIN" ]; then
  RUSTXNG_URL="http://127.0.0.1:29483"
  if command -v curl >/dev/null 2>&1 && curl -fsS "$RUSTXNG_URL/healthz" >/dev/null 2>&1; then
    echo "RustXNG already running at $RUSTXNG_URL"
  else
    echo "Starting bundled RustXNG at $RUSTXNG_URL"
    mkdir -p "$(dirname "$RUSTXNG_LOG")"
    "$RUSTXNG_BIN" --bind 127.0.0.1 --port 29483 >"$RUSTXNG_LOG" 2>&1 &
    RUSTXNG_PID=$!
    ready=0
    if command -v curl >/dev/null 2>&1; then
      i=0
      while [ "$i" -lt 25 ]; do
        if curl -fsS "$RUSTXNG_URL/healthz" >/dev/null 2>&1; then ready=1; break; fi
        sleep 0.2
        i=$((i + 1))
      done
    else
      ready=1
    fi
    if [ "$ready" -ne 1 ]; then
      echo "warning: bundled RustXNG did not become ready; see $RUSTXNG_LOG" >&2
      kill "$RUSTXNG_PID" 2>/dev/null || true
      wait "$RUSTXNG_PID" 2>/dev/null || true
      RUSTXNG_PID=
      RUSTXNG_URL=
    else
      echo "RustXNG ready"
    fi
  fi
fi

[ -n "$RUSTXNG_URL" ] && export AIP_RUSTXNG_URL="$RUSTXNG_URL"
"$BIN" --root . "$@"
