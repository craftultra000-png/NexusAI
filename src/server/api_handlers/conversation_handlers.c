#include "server/http_types.h"
#include "common/ids.h"
#include "common/string_utils.h"
#include "common/time_utils.h"
#include "core/engine.h"
#include "core/event_bus.h"
#include "core/task_manager.h"
#include "observability/health_status.h"
#include "protocol/json_codec.h"
#include "security/redaction.h"
#include "storage/repository.h"
#include <stdlib.h>
#include <string.h>

static void parse_field(cJSON *row, const char *key) {
  const char *s = json_str(row, key, NULL); if (!s) return; cJSON *j = json_parse(s);
  if (j) cJSON_ReplaceItemInObjectCaseSensitive(row, key, j);
}
static void redact_field(cJSON *row, const char *key) {
  const char *s = json_str(row, key, NULL); if (!s) return;
  char *safe = redact_dup(s); if (safe) { cJSON_ReplaceItemInObjectCaseSensitive(row, key, cJSON_CreateString(safe)); free(safe); }
}
static void redact_json_field(cJSON *row, const char *key) {
  cJSON *value = cJSON_GetObjectItemCaseSensitive(row, key); if (!value) return;
  char *encoded = cJSON_PrintUnformatted(value); if (!encoded) return;
  char *safe = redact_dup(encoded); cJSON *parsed = safe ? cJSON_Parse(safe) : NULL;
  if (parsed) cJSON_ReplaceItemInObjectCaseSensitive(row, key, parsed);
  free(encoded); free(safe);
}
static size_t utf8_prefix_len(const char *s, size_t limit) {
  size_t n = limit; while (n > 0 && (((unsigned char)s[n] & 0xc0) == 0x80)) n--; return n;
}
static int cap_json_field(cJSON *row, const char *key, size_t limit) {
  cJSON *value = cJSON_GetObjectItemCaseSensitive(row, key); if (!value) return 0;
  char *encoded = cJSON_PrintUnformatted(value); if (!encoded) return 0;
  size_t len = strlen(encoded); if (len <= limit) { free(encoded); return 0; }
  encoded[utf8_prefix_len(encoded, limit)] = '\0';
  cJSON_ReplaceItemInObjectCaseSensitive(row, key, cJSON_CreateString(encoded)); free(encoded); return 1;
}
static cJSON *task_export(const char *id) {
  cJSON *task = task_get(id); if (!task) return NULL;
  parse_field(task, "config"); parse_field(task, "plan"); parse_field(task, "outcome");
  redact_json_field(task, "config"); redact_json_field(task, "plan"); redact_json_field(task, "outcome");
  redact_field(task, "error"); redact_field(task, "report"); cJSON_AddBoolToObject(task, "active", task_manager_is_active(id));
  cJSON *out = cJSON_CreateObject(); cJSON_AddItemToObject(out, "task", task);
  cJSON *runs = run_list(id, NULL), *row;
  cJSON_ArrayForEach(row, runs) { parse_field(row, "meta"); redact_json_field(row, "meta"); redact_field(row, "error"); redact_field(row, "response"); }
  cJSON_AddItemToObject(out, "runs", runs);
  cJSON *rounds = rounds_list(id); cJSON_ArrayForEach(row, rounds) { parse_field(row, "summary"); redact_json_field(row, "summary"); }
  cJSON_AddItemToObject(out, "rounds", rounds);
  cJSON *revisions = revisions_list(id); cJSON_ArrayForEach(row, revisions) { parse_field(row, "changes"); parse_field(row, "remaining_objections"); redact_json_field(row, "changes"); redact_json_field(row, "remaining_objections"); }
  cJSON_AddItemToObject(out, "revisions", revisions);
  cJSON *sources = sources_list(id); cJSON_ArrayForEach(row, sources) { redact_field(row, "title"); redact_field(row, "url"); redact_field(row, "snippet"); }
  cJSON_AddItemToObject(out, "sources", sources);
  cJSON *calls = toolcall_list(id);
  cJSON_ArrayForEach(row, calls) {
    int result_truncated = 0;
    const char *call_id = json_str(row, "id", ""); cJSON *full = toolcall_get(call_id);
    if (full) {
      const char *result = json_str(full, "result", NULL), *error = json_str(full, "error", NULL);
      if (result) {
        char *safe = redact_dup(result); size_t len = safe ? strlen(safe) : 0;
        if (safe && len > 16 * 1024) { len = utf8_prefix_len(safe, 16 * 1024); safe[len] = '\0'; result_truncated = 1; }
        cJSON_ReplaceItemInObjectCaseSensitive(row, "result", cJSON_CreateString(safe ? safe : result)); free(safe);
      }
      if (error) { char *safe = redact_dup(error); cJSON_ReplaceItemInObjectCaseSensitive(row, "error", cJSON_CreateString(safe ? safe : error)); free(safe); }
      cJSON_Delete(full);
    }
    parse_field(row, "params"); redact_json_field(row, "params");
    if (!result_truncated) { parse_field(row, "result"); redact_json_field(row, "result"); }
    cJSON_AddBoolToObject(row, "result_truncated", result_truncated);
  }
  cJSON_AddItemToObject(out, "tool_calls", calls);
  cJSON_AddItemToObject(out, "usage", run_usage_totals(id));
  cJSON *events = event_list(id, 0, 2000);
  cJSON_ArrayForEach(row, events) { parse_field(row, "payload"); redact_json_field(row, "payload"); cJSON_AddBoolToObject(row, "payload_truncated", cap_json_field(row, "payload", 32 * 1024)); }
  cJSON_AddItemToObject(out, "events", events);
  cJSON_AddBoolToObject(out, "events_limit_reached", cJSON_GetArraySize(events) == 2000);
  return out;
}

H(h_conv_list) { (void)rq; (void)params; cJSON *o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "conversations", conv_list()); resp_json(rs, 200, o); return 0; }
H(h_conv_create) {
  (void)params; cJSON *b = body_json(rq); const char *t = json_str(b, "title", ""); char id[ID_LEN];
  char *title = str_truncate_dup(t, 80); if (conv_create(title, NULL, id) != 0) { free(title); cJSON_Delete(b); resp_error(rs, 500, "db", "could not create conversation"); return 0; }
  free(title); cJSON_Delete(b); cJSON *c = conv_get(id), *o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "conversation", c); resp_json(rs, 200, o); return 0;
}
H(h_conv_get) {
  (void)rq; if (!id_valid(params[0])) { resp_error(rs, 400, "invalid", "bad id"); return 0; }
  cJSON *c = conv_get(params[0]); if (!c) { resp_error(rs, 404, "not_found", "conversation not found"); return 0; }
  cJSON *o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "conversation", c); cJSON_AddItemToObject(o, "messages", msg_list(params[0]));
  cJSON *tasks = task_list_by_conv(params[0]), *t; cJSON_ArrayForEach(t, tasks) cJSON_AddBoolToObject(t, "active", task_manager_is_active(json_str(t, "id", "")));
  cJSON_AddItemToObject(o, "tasks", tasks); resp_json(rs, 200, o); return 0;
}
H(h_conv_export) {
  (void)rq; if (!id_valid(params[0])) { resp_error(rs, 400, "invalid", "bad id"); return 0; }
  cJSON *conversation = conv_get(params[0]); if (!conversation) { resp_error(rs, 404, "not_found", "conversation not found"); return 0; }
  cJSON *out = cJSON_CreateObject(); char exported_at[32]; iso_now(exported_at);
  cJSON_AddStringToObject(out, "schema_version", "1.0"); cJSON_AddStringToObject(out, "exported_at", exported_at);
  cJSON_AddItemToObject(out, "conversation", conversation); cJSON *messages = msg_list(params[0]), *message;
  cJSON_ArrayForEach(message, messages) redact_field(message, "content");
  cJSON_AddItemToObject(out, "messages", messages);
  cJSON *task_rows = task_list_by_conv(params[0]), *tasks = cJSON_CreateArray(), *row;
  cJSON_ArrayForEach(row, task_rows) {
    const char *id = json_str(row, "id", NULL); cJSON *item = id ? task_export(id) : NULL;
    if (item) cJSON_AddItemToArray(tasks, item);
  }
  cJSON_Delete(task_rows); cJSON_AddItemToObject(out, "tasks", tasks);
  cJSON *diagnostics = cJSON_CreateObject(), *findings = cJSON_CreateArray(), *health = health_json();
  cJSON_AddItemToObject(diagnostics, "runtime_health", health);
  cJSON *ddg = cJSON_CreateObject(); cJSON_AddStringToObject(ddg, "component", "DuckDuckGo search adapter");
  cJSON_AddStringToObject(ddg, "observed_issue", "HTTP 202 challenge response reported in the supplied log");
  cJSON_AddStringToObject(ddg, "impact", "Automated search was rejected; this does not indicate a local SearXNG response"); cJSON_AddItemToArray(findings, ddg);
  cJSON *sx = cJSON_CreateObject(); cJSON_AddStringToObject(sx, "component", "SearXNG");
  cJSON_AddStringToObject(sx, "configuration", "The example policy disables the SearXNG adapter by default; enable it and provide a running instance URL");
  cJSON_AddStringToObject(sx, "json_requirement", "The instance must allow JSON output in search.formats and answer /search?format=json"); cJSON_AddItemToArray(findings, sx);
  cJSON *selenium = cJSON_CreateObject(); cJSON_AddStringToObject(selenium, "component", "Selenium browser and page fallback");
  cJSON_AddBoolToObject(selenium, "direct_tool_registered", 1);
  cJSON_AddBoolToObject(selenium, "fallback_enabled", getenv("AIP_SELENIUM_FALLBACK") && !strcmp(getenv("AIP_SELENIUM_FALLBACK"), "1"));
  cJSON_AddStringToObject(selenium, "direct_tool", "browser_open opens a supplied public URL with Chromium/Selenium without invoking web_search");
  cJSON_AddStringToObject(selenium, "requirements", "Python Selenium, Chromium, and a matching-major ChromeDriver must be installed in the engine environment");
  cJSON_AddStringToObject(selenium, "fallback_scope", "The automatic page-fetch fallback runs only for short HTTP 200 responses; redirects, HTTP errors, and challenges do not trigger it");
  cJSON_AddItemToArray(findings, selenium); cJSON_AddItemToObject(diagnostics, "known_findings", findings);
  cJSON_AddStringToObject(diagnostics, "tool_error_fields", "Each task includes model-run errors, tool-call errors/results, status history, and event payloads where retained");
  cJSON_AddItemToObject(diagnostics, "tool_result_limit_bytes", cJSON_CreateNumber(16 * 1024));
  cJSON_AddStringToObject(diagnostics, "redaction", "Recognized API-key and bearer-token patterns are redacted in exported user text and nested diagnostics");
  cJSON_AddItemToObject(out, "diagnostics", diagnostics); resp_json(rs, 200, out); return 0;
}
H(h_conv_rename) {
  cJSON *b = body_json(rq); const char *t = json_str(b, "title", NULL);
  if (!t || !*t || !id_valid(params[0])) { cJSON_Delete(b); resp_error(rs, 400, "invalid", "title is required"); return 0; }
  char *title = str_truncate_dup(t, 80); conv_rename(params[0], title); free(title); cJSON_Delete(b); resp_ok(rs); return 0;
}
H(h_conv_delete) {
  (void)rq; if (!id_valid(params[0])) { resp_error(rs, 400, "invalid", "bad id"); return 0; }
  cJSON *tasks = task_list_by_conv(params[0]), *t;
  cJSON_ArrayForEach(t, tasks) if (task_manager_is_active(json_str(t, "id", ""))) { cJSON_Delete(tasks); resp_error(rs, 409, "tasks_running", "stop the running task first"); return 0; }
  cJSON_Delete(tasks); conv_delete(params[0]); resp_ok(rs); return 0;
}
static int send_common(cJSON *body, http_response_t *rs) {
  cJSON *res = NULL; char err[300] = "";
  if (engine_send_message(body, &res, err, sizeof err) != 0) { resp_error(rs, 400, "rejected", err); return 0; }
  resp_json(rs, 200, res); return 0;
}
H(h_send_message) { (void)params; cJSON *b = body_json(rq); if (!b) { resp_error(rs, 400, "invalid", "JSON object body required"); return 0; } int r = send_common(b, rs); cJSON_Delete(b); return r; }
H(h_send_message_conv) {
  cJSON *b = body_json(rq); if (!b) { resp_error(rs, 400, "invalid", "JSON object body required"); return 0; }
  cJSON_DeleteItemFromObjectCaseSensitive(b, "conversation_id"); cJSON_AddStringToObject(b, "conversation_id", params[0]);
  int r = send_common(b, rs); cJSON_Delete(b); return r;
}
