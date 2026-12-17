#!/bin/sh
# NexusAI SearXNG manager: keeps SearXNG as a separate local HTTP process.
set -eu

ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
SEARXNG_DIR=${AIP_SEARXNG_DIR:-"$ROOT/data/searxng"}
SEARXNG_REPO=${AIP_SEARXNG_REPO:-https://github.com/LukasSR04/SearXNG-Termux-Android-noRoot.git}
SEARXNG_HOST=${AIP_SEARXNG_HOST:-127.0.0.1}
SEARXNG_PORT=${AIP_SEARXNG_PORT:-8888}
SEARXNG_URL="http://$SEARXNG_HOST:$SEARXNG_PORT"
PIDFILE=${AIP_SEARXNG_PIDFILE:-"$SEARXNG_DIR/searxng.pid"}
LOGFILE=${AIP_SEARXNG_LOG:-"$ROOT/logs/searxng.log"}
VENV="$SEARXNG_DIR/venv"

say() { printf '%s\n' "[searxng] $*"; }
fail() { say "error: $*" >&2; exit 1; }

pid() { [ -f "$PIDFILE" ] && cat "$PIDFILE" 2>/dev/null || true; }
running() { p=$(pid); [ -n "$p" ] && kill -0 "$p" 2>/dev/null; }
ready() {
  command -v curl >/dev/null 2>&1 || return 1
  curl -fsS --max-time 3 "$SEARXNG_URL/search?q=nexusai&format=json" 2>/dev/null | grep -q '"results"'
}

status() {
  if ready; then say "running at $SEARXNG_URL"; exit 0; fi
  if running; then say "process exists but is not ready at $SEARXNG_URL"; exit 2; fi
  if [ -d "$SEARXNG_DIR" ] && [ -x "$VENV/bin/python" ]; then say "installed but stopped"; exit 3; fi
  say "not installed"; exit 4
}

install_engine() {
  command -v git >/dev/null 2>&1 || fail "git is required"
  command -v python3 >/dev/null 2>&1 || fail "python3 is required"
  mkdir -p "$(dirname "$SEARXNG_DIR")"
  if [ ! -d "$SEARXNG_DIR/.git" ]; then
    [ ! -e "$SEARXNG_DIR" ] || fail "$SEARXNG_DIR exists but is not a git checkout"
    say "cloning SearXNG Termux integration"
    git clone --depth 1 "$SEARXNG_REPO" "$SEARXNG_DIR"
  fi
  if [ ! -x "$VENV/bin/python" ]; then
    say "creating Python virtualenv"
    python3 -m venv "$VENV"
  fi
  [ -x "$VENV/bin/pip" ] || fail "virtualenv pip is unavailable"
  if [ -f "$SEARXNG_DIR/requirements.txt" ]; then
    "$VENV/bin/pip" install -r "$SEARXNG_DIR/requirements.txt"
  elif [ -f "$SEARXNG_DIR/pyproject.toml" ] || [ -f "$SEARXNG_DIR/setup.py" ]; then
    "$VENV/bin/pip" install -e "$SEARXNG_DIR"
  else
    fail "the SearXNG Termux checkout has no supported Python install manifest"
  fi
  say "installed at $SEARXNG_DIR"
}

start_engine() {
  running && { say "already running at $SEARXNG_URL"; return 0; }
  [ -x "$VENV/bin/python" ] || fail "SearXNG is not installed; run: $0 install"
  mkdir -p "$(dirname "$LOGFILE")" "$SEARXNG_DIR"
  command -v curl >/dev/null 2>&1 || fail "curl is required for readiness checks"
  if [ -x "$VENV/bin/searxng-run" ]; then
    "$VENV/bin/searxng-run" --bind-address "$SEARXNG_HOST" --port "$SEARXNG_PORT" >"$LOGFILE" 2>&1 &
  elif [ -x "$VENV/bin/searxng" ]; then
    "$VENV/bin/searxng" --bind-address "$SEARXNG_HOST" --port "$SEARXNG_PORT" >"$LOGFILE" 2>&1 &
  else
    "$VENV/bin/python" -m searx.webapp --bind-address "$SEARXNG_HOST" --port "$SEARXNG_PORT" >"$LOGFILE" 2>&1 &
  fi
  p=$!; printf '%s\n' "$p" >"$PIDFILE"; chmod 600 "$PIDFILE"
  i=0
  while [ "$i" -lt 60 ]; do
    ready && { say "ready at $SEARXNG_URL"; return 0; }
    kill -0 "$p" 2>/dev/null || break
    sleep 0.5; i=$((i + 1))
  done
  say "failed to become ready; see $LOGFILE" >&2
  kill "$p" 2>/dev/null || true; rm -f "$PIDFILE"; return 1
}

stop_engine() {
  if running; then
    p=$(pid); kill "$p" 2>/dev/null || true
    i=0; while kill -0 "$p" 2>/dev/null && [ "$i" -lt 20 ]; do sleep 0.2; i=$((i + 1)); done
  fi
  rm -f "$PIDFILE"; say "stopped"
}

case "${1:-status}" in
  status) status ;;
  install) install_engine ;;
  start) start_engine ;;
  ensure) if ! ready; then start_engine; fi ;;
  stop) stop_engine ;;
  url) printf '%s\n' "$SEARXNG_URL" ;;
  *) echo "usage: $0 {status|install|start|ensure|stop|url}" >&2; exit 2 ;;
esac
