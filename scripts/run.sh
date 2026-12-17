#!/bin/sh
# Starts the engine. On Termux it asks Android not to suspend Termux while the engine works (termux-wake-lock).
cd "$(dirname "$0")/.."
sh ./scripts/init_environment.sh >/dev/null
BIN=build/aip-engine; [ -x "$BIN" ] || BIN=build-cmake/aip-engine
[ -x "$BIN" ] || { echo "engine is not built yet: sh ./scripts/build.sh"; exit 1; }
RUSTXNG_PID=
SEARXNG_STARTED=0
RUSTXNG_URL="${AIP_RUSTXNG_URL:-}"
SEARXNG_URL="${AIP_SEARXNG_URL:-}"
RUSTXNG_BIN="${AIP_RUSTXNG_BIN:-artifacts/rustxng/v0.40.1/rustxng-v0.40.1-aarch64-android}"
RUSTXNG_LOG="${AIP_RUSTXNG_LOG:-logs/rustxng.log}"
SEARXNG_MANAGER="${AIP_SEARXNG_MANAGER:-scripts/searxng-manager.sh}"

selected_search_engine="${AIP_SEARCH_ENGINE:-}"
if [ -z "$selected_search_engine" ]; then
  search_engine_file="${AIP_DATA_DIR:-data}/search-engine"
  [ -f "$search_engine_file" ] && selected_search_engine=$(tr -d '[:space:]' <"$search_engine_file") || true
fi
[ -n "$selected_search_engine" ] || selected_search_engine=rustxng

cleanup() {
  if [ -n "$RUSTXNG_PID" ] && kill -0 "$RUSTXNG_PID" 2>/dev/null; then
    kill "$RUSTXNG_PID" 2>/dev/null || true
    wait "$RUSTXNG_PID" 2>/dev/null || true
  fi
  if [ "$SEARXNG_STARTED" -eq 1 ] && [ -x "$SEARXNG_MANAGER" ]; then
    "$SEARXNG_MANAGER" stop >/dev/null 2>&1 || true
  fi
  command -v termux-wake-unlock >/dev/null 2>&1 && termux-wake-unlock 2>/dev/null || true
}
trap cleanup EXIT INT TERM

command -v termux-wake-lock >/dev/null 2>&1 && termux-wake-lock

# Start the bundled RustXNG automatically so Termux only needs one session.
# An explicitly supplied AIP_RUSTXNG_URL always takes precedence and is never stopped here.
if { [ "$selected_search_engine" = "rustxng" ] || [ "$selected_search_engine" = "auto" ]; } && [ -z "$RUSTXNG_URL" ] && [ -x "$RUSTXNG_BIN" ]; then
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

# SearXNG is a separate local HTTP service. It is started only when the
# persisted/user-selected engine is searxng; no silent fallback is performed.
if [ "$selected_search_engine" = "searxng" ] && [ -z "$SEARXNG_URL" ]; then
  if [ -x "$SEARXNG_MANAGER" ]; then
    if "$SEARXNG_MANAGER" ensure; then
      SEARXNG_URL=$("$SEARXNG_MANAGER" url)
      SEARXNG_STARTED=1
      echo "SearXNG ready at $SEARXNG_URL"
    else
      echo "SearXNG was selected but is not installed or failed to start; no fallback will be used." >&2
    fi
  else
    echo "SearXNG was selected but manager is missing: $SEARXNG_MANAGER" >&2
  fi
fi

[ -n "$RUSTXNG_URL" ] && export AIP_RUSTXNG_URL="$RUSTXNG_URL"
[ -n "$SEARXNG_URL" ] && export AIP_SEARXNG_URL="$SEARXNG_URL"
"$BIN" --root . "$@"
