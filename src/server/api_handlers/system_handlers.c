#include "server/http_types.h"
#include "common/ids.h"
#include "common/string_utils.h"
#include "core/shutdown.h"
#include "core/task_manager.h"
#include "observability/health_status.h"
#include "observability/metrics.h"
#include "permissions/approval_manager.h"
#include "permissions/policy_engine.h"
#include "protocol/json_codec.h"
#include "app/app_config.h"
#include "protocol/protocol_message.h"
#include "security/local_access_control.h"
#include "server/http_server.h"
#include "security/path_guard.h"
#include "storage/database.h"
#include "storage/repository.h"
#include "tools/tool.h"
#include "research/research.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

H(h_session) { (void)rq; (void)params; cJSON *o = cJSON_CreateObject(); cJSON_AddBoolToObject(o, "authenticated", 1); cJSON_AddNumberToObject(o, "protocol", PROTO_VERSION); cJSON_AddStringToObject(o, "version", "0.1.0-beta"); resp_json(rs, 200, o); return 0; }
H(h_session_rotate) {
  (void)rq; (void)params;
  if (lac_rotate(app_config()->secrets_dir) != 0) { resp_error(rs, 500, "io", "could not store the new session token"); return 0; }
  snprintf(rs->headers, sizeof rs->headers, "Set-Cookie: aip_session=%s; Path=/; HttpOnly; SameSite=Strict\r\n", lac_token());
  ws_close_all(); resp_ok(rs); return 0;
}
H(h_health) { (void)rq; (void)params; resp_json(rs, 200, health_json()); return 0; }
H(h_metrics) { (void)rq; (void)params; resp_json(rs, 200, metrics_json()); return 0; }
H(h_settings_get) {
  (void)rq; (void)params; cJSON *rows = db_query("SELECT key,value FROM settings WHERE key NOT LIKE 'task:%'", ""), *r, *o = cJSON_CreateObject();
  cJSON_ArrayForEach(r, rows) cJSON_AddStringToObject(o, json_str(r, "key", ""), json_str(r, "value", "")); cJSON_Delete(rows);
  cJSON *res = cJSON_CreateObject(); cJSON_AddItemToObject(res, "settings", o); resp_json(rs, 200, res); return 0;
}
H(h_settings_put) {
  (void)params; cJSON *b = body_json(rq); const char *k = json_str(b, "key", NULL), *v = json_str(b, "value", NULL);
  int ok = k && v && strlen(k) > 0 && strlen(k) <= 48 && strlen(v) <= 4000 && !str_starts(k, "task:");
  for (const char *c = k; ok && *c; c++) if (!(islower((unsigned char)*c) || isdigit((unsigned char)*c) || *c == '_' || *c == '.' || *c == '-')) ok = 0;
  if (ok && (!strcmp(k, "approval.edit") || !strcmp(k, "approval.delete")))
    ok = !strcmp(v, "allow") || !strcmp(v, "ask") || !strcmp(v, "deny");
  if (ok && !strcmp(k, "search.engine"))
    ok = !strcmp(v, "rustxng") || !strcmp(v, "ddg") || !strcmp(v, "searxng") || !strcmp(v, "auto");
  if (!ok) { cJSON_Delete(b); resp_error(rs, 400, "invalid", "key must be [a-z0-9_.-] (<=48) and value a string (<=4000)"); return 0; }
  if (setting_set(k, v) != 0) { cJSON_Delete(b); resp_error(rs, 500, "db", "could not save setting"); return 0; }
  if (!strcmp(k, "approval.edit") || !strcmp(k, "approval.delete")) policy_set_user_approval_level(k, v);
  if (!strcmp(k, "search.engine")) {
    char path[PATH_MAX]; snprintf(path, sizeof path, "%s/search-engine", app_config()->data_dir);
    FILE *f = fopen(path, "w");
    if (f) { fputs(v, f); fputc('\n', f); fclose(f); chmod(path, 0600); }
    research_config_load();
  }
  cJSON_Delete(b); resp_ok(rs); return 0;
}
H(h_events) {
  (void)params; char a[32] = "0"; query_param(rq, "after", a, sizeof a); cJSON *rows = event_list(NULL, atoll(a), 500), *r, *arr = cJSON_CreateArray();
  cJSON_ArrayForEach(r, rows) cJSON_AddItemToArray(arr, proto_event_from_row(r)); cJSON_Delete(rows);
  cJSON *o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "events", arr); cJSON_AddNumberToObject(o, "last_seq", (double)event_last_seq()); resp_json(rs, 200, o); return 0;
}
H(h_shutdown) {
  (void)params; cJSON *b = body_json(rq); int force = json_bool(b, "force", 0); cJSON_Delete(b); int active = task_manager_active();
  if (active > 0 && !force) {
    cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "code", "tasks_running"); cJSON_AddNumberToObject(o, "active_tasks", active);
    cJSON_AddStringToObject(o, "message", "tasks are still running; they will be marked interrupted and can be resumed later. Send force=true to confirm.");
    cJSON *e = cJSON_CreateObject(); cJSON_AddItemToObject(e, "error", o); resp_json(rs, 409, e); return 0;
  }
  shutdown_request_async(400); cJSON *o = cJSON_CreateObject(); cJSON_AddBoolToObject(o, "ok", 1); cJSON_AddNumberToObject(o, "interrupted_tasks", active); resp_json(rs, 200, o); return 0;
}
H(h_tools) { (void)rq; (void)params; cJSON *o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "tools", tools_list_json()); resp_json(rs, 200, o); return 0; }
H(h_workspace) { (void)rq; (void)params; cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "path", path_guard_workspace()); resp_json(rs, 200, o); return 0; }
H(h_approvals) {
  (void)params; char st[24] = "pending"; query_param(rq, "status", st, sizeof st);
  cJSON *rows = approval_list(!strcmp(st, "all") ? NULL : st), *r;
  cJSON_ArrayForEach(r, rows) { cJSON *s = json_parse(json_str(r, "summary", "{}")); if (s) { cJSON_ReplaceItemInObjectCaseSensitive(r, "summary", s); } }
  cJSON *o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "approvals", rows); resp_json(rs, 200, o); return 0;
}
H(h_approval_decide) {
  cJSON *b = body_json(rq); const char *d = json_str(b, "decision", ""); int approve = !strcmp(d, "approve"), deny = !strcmp(d, "deny");
  if (!approve && !deny) { cJSON_Delete(b); resp_error(rs, 400, "invalid", "decision must be approve or deny"); return 0; }
  int rc = approval_resolve(params[0], approve); cJSON_Delete(b);
  if (rc != 0) resp_error(rs, 409, "not_pending", "approval not found or already decided"); else resp_ok(rs);
  return 0;
}
