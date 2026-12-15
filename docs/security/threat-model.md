# Threat model (local single-user engine)

| Threat | Mitigation | Test |
|---|---|---|
| Another website calls the local API (CSRF / DNS rebinding) | bind 127.0.0.1; session token + HttpOnly SameSite=Strict cookie; `Host` allow-list; Origin check on writes and WebSocket; CSP | `t_security`, `t_websocket` |
| Session link leaked (screenshot, chat, log) | token rotation from the menu / `scripts/rotate_session.sh` / `--new-token`; rotation closes live WebSocket clients | `t_rotate_token` |
| API keys leak | files 0600, env override, never returned by the API, registered for log redaction (+ common key prefixes, Bearer tokens) | `t_provider_keys`, `test_redaction` |
| Model reads/writes outside the selected tool scope | task-local `path_guard`: realpath, symlink-safe, traversal refused and deny-list applied. Termux mode roots built-in file tools at `$HOME`; workspace mode confines built-in file tools to `data/workspace` and disables process tools | `test_path_guard`, `t_tools_and_approvals` |
| Full Bash execution | opt-in per message, only in Termux mode; commands are not classified for file effects and do not trigger file-approval prompts. Bash bypasses the executable allow-list and can access any path the Termux app user can access. Keep it disabled for untrusted tasks if edits or deletions must be gated | UI scope tests |
| Limits of workspace mode | workspace mode is tool-level path scoping, not an OS/container sandbox. It blocks this app's shell/process tools but cannot provide kernel-level isolation; do not describe it as a security boundary against native code vulnerabilities | documented in composer and UI |
| SSRF via fetch/search | http/https only, DNS-resolved address must be public (loopback, RFC1918, link-local, metadata IPs blocked), redirects not followed by the tool | `test_policy_engine` |
| Prompt injection from web pages | sources are labelled untrusted data; path guards and the configured edit/delete policy remain in force for classified file tools. Bash is a separate high-trust capability | by design |
| XSS from model output | Markdown renderer escapes first and emits only its own tags; links limited to http(s); CSP `default-src 'self'` | `markdown` smoke test |
| Runaway cost | soft round limit with user decision; stop button; per-provider concurrency; token usage shown per task | `t_soft_limit`, `t_stop_task` |
