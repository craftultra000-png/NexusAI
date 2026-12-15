# Local HTTP + WebSocket API (protocol v1)

All `/api/*` calls need the session (cookie `aip_session` set by opening `/?token=…`, or header `X-Session-Token`). `Host` must be `127.0.0.1:PORT`/`localhost:PORT`;
non-GET requests must be same-origin. Errors: `{"error":{"code","message"}}`.

| Method | Path | Purpose |
|---|---|---|
| POST | /api/session/rotate | new session token; the response replaces the cookie, the old link/cookie stop working, WebSocket clients reconnect |
| GET | /api/session, /api/health, /api/workspace, /api/tools | status, metrics, sandbox path, tool catalogue |
| GET/POST | /api/conversations ; GET/PATCH/DELETE /api/conversations/:id | list, create, read (messages + tasks), rename, delete (409 if a task runs) |
| GET | /api/conversations/:id/export | JSON export: conversation, messages, tasks, runs, tool calls, sources, events, usage, runtime health, and known diagnostics; recognized secrets are redacted, each tool result is capped at 16 KiB, each event payload at 32 KiB, and events at 2,000 |
| POST | /api/messages , /api/conversations/:id/messages | `{content, models:[{provider,model}], mode:auto\|coding, options:{research:auto\|on\|off, tools, fallback, soft_round_limit, max_rounds (hard cap, 0=none), preflight (default true), synthesizer}}` → `{conversation_id, message_id, task_id, type}` |
| GET | /api/tasks/:id | task, runs, rounds, revisions, sources, tool_calls, usage, comparison |
| GET | /api/tool_calls/:id | one tool call with params, status, error and result |
| POST | /api/tasks/:id/stop `{scope:all}` or `{scope:model,model_ref:"provider/model"}` \| continue `{action:continue\|finish}` \| resume \| outcome `{label,note?}` | stop the whole task or one active model; control and record outcomes |
| GET | /api/tasks/:id/events?after=N , /api/events?after=N | replay the event log (used to resync after a disconnect) |
| GET | /api/providers | providers, models, `key_present`, `key_source` (never the key) |
| PUT/DELETE | /api/providers/:name/key | store / remove a key (file mode 0600) |
| POST | /api/providers/:name/discover ; /api/models ; /api/models/update ; /api/models/delete ; /api/models/test | model management |
| GET/POST | /api/approvals?status=pending ; /api/approvals/:id `{decision:approve\|deny}` | sensitive tool operations |
| GET/PUT | /api/settings | UI settings; `approval.edit` and `approval.delete` accept `allow`, `ask`, or `deny` and persist in SQLite |
| POST | /api/shutdown `{force}` | 409 `tasks_running` unless `force` |

## WebSocket `/ws`
Requires cookie + `Origin` of the engine. Server → client JSON: `{"v":1,"seq":N,"type":T,"task_id":…,"conversation_id":…,"ts":ms,"data":{…}}`.
First frame `{"type":"hello","last_seq":N}`; client may send `{"type":"ping"}`.
Types: `task_status, stage, research_decision, research, model_run, round, stagnation_warning, round_limit_reached, position_revision, report_ready, model_dropped,
fallback_switch, approval_required, approval_decided, provider_wait, synthesizer_fallback, round_cap_reached, preflight, tool_call, plan, outcome_recorded, note`.
The same events are persisted (`task_events`) so a client that was away simply calls `GET /api/events?after=<last seq>` or reloads the task.

`GET /api/tool_calls/:id` returns `{ "tool_call": {"id", "tool", "params", "status", "error", "result", "started_at", "finished_at"}, "truncated": false, "limit_bytes": 16384 }`. Valid JSON in `params` and `result` is returned as JSON; otherwise the stored value remains a string. The `result` is redacted before being returned and capped at 16 KiB without cutting a UTF-8 character. If capped, `truncated` is `true` and `result` is the truncated string. A missing call returns `404` and an invalid ID returns `400`. This endpoint does not change `GET /api/tasks/:id`: its `tool_calls[].result` remains limited to 600 characters for compatibility.

### Stop a task or one model

`POST /api/tasks/:id/stop` with no body keeps the original behavior and stops the entire task. `{}` and `{ "scope": "all" }` also stop the whole task. A request with `{ "scope": "model", "model_ref": "provider/model" }` stops only that active model when another model remains. Stopping the last active model cancels the task. A partial stop returns `200` with `{ "ok": true, "status": "running", "stopped": ["provider/model"], "remaining": ["provider/other"] }`; a whole-task stop returns `status: "cancelling"` and the active references in `stopped`.

Malformed scopes or model references return `400`. A reference that is not part of the task also returns `400`. A task that is no longer running, or a model that has already finished or stopped, returns `409`. The no-body request remains supported for existing clients. Each user-stopped model emits `model_dropped` with `reason: "user_stopped"`; provider failures use `reason: "error"`. User-stopped references are saved in `task.plan.stopped_models`, are left out of resumed work and evaluation, and appear in the collaborative report ledger.
