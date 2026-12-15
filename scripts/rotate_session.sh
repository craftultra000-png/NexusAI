#!/bin/sh
# Invalidates the current session link/cookie. If the link (with ?token=...) was ever pasted in a chat, a log or a screenshot, run this.
# Stop the engine first (Ctrl+C), then run this script, then start the engine again: it prints a NEW link.
cd "$(dirname "$0")/.."
F=data/secrets/session.token
if [ -f "$F" ]; then rm -f "$F" && echo "old session token deleted. Start sh ./scripts/run.sh to get a new link."; else echo "no session token yet."; fi
