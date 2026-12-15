# Decisions (ADR index)
1. **C modular monolith + HTTP/WS contract** — one process; UI replaceable later (Kotlin/JNI) without touching the engine.
2. **Own HTTP/WebSocket server** (sockets + threads, SHA-1/base64 inline) — no extra dependency on Termux; only sqlite3, libcurl, cJSON.
3. **SQLite (WAL) + event log + checkpoints** — closing the browser or killing the engine never loses completed model work; tasks resume.
4. **Search on demand** (engine decides and records why) — replaces the earlier "always search" idea; forced on/off per task.
5. **Soft discussion limit** — the engine asks the user instead of cutting silently or looping forever.
6. **Text tool protocol** (fenced JSON) instead of vendor function-calling — works with every provider, validated by the engine.
7. **Approvals block the task thread** (not a queue) — simplest model of "the user decides"; timeout denies.
