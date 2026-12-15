#include "server/http_types.h"
#include "common/ids.h"
#include "common/string_utils.h"
#include "core/engine.h"
#include "core/event_bus.h"
#include "core/task_manager.h"
#include "evaluation/evaluation.h"
#include "protocol/json_codec.h"
#include "protocol/request_validator.h"
#include "protocol/protocol_message.h"
#include "providers/pricing.h"
#include "storage/repository.h"
#include <stdlib.h>
#include <string.h>

static void parse_field(cJSON *row, const char *key) {
  const char *s = json_str(row, key, NULL); if (!s) return; cJSON *j = json_parse(s);
  if (j) cJSON_ReplaceItemInObjectCaseSensitive(row, key, j);
}
H(h_task_get) {
  (void)rq; const char *id = params[0]; if (!id_valid(id)) { resp_error(rs, 400, "invalid", "bad id"); return 0; }
  cJSON *t = task_get(id); if (!t) { resp_error(rs, 404, "not_found", "task not found"); return 0; }
  parse_field(t, "config"); parse_field(t, "plan"); parse_field(t, "outcome");
  cJSON_AddBoolToObject(t, "active", task_manager_is_active(id));
  cJSON *o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "task", t);
  cJSON *runs = run_list(id, NULL), *r; cJSON_ArrayForEach(r, runs) parse_field(r, "meta"); cJSON_AddItemToObject(o, "runs", runs);
  cJSON *rounds = rounds_list(id); cJSON_ArrayForEach(r, rounds) parse_field(r, "summary"); cJSON_AddItemToObject(o, "rounds", rounds);
  cJSON *revs = revisions_list(id); cJSON_ArrayForEach(r, revs) { parse_field(r, "changes"); parse_field(r, "remaining_objections"); } cJSON_AddItemToObject(o, "revisions", revs);
  cJSON_AddItemToObject(o, "sources", sources_list(id)); cJSON_AddItemToObject(o, "tool_calls", toolcall_list(id)); { cJSON *u = run_usage_totals(id); int un = 0; double cost = pricing_task_cost(id, &un); cJSON_AddNumberToObject(u, "cost_usd", cost); cJSON_AddNumberToObject(u, "unpriced_runs", un); cJSON_AddItemToObject(o, "usage", u); }
  if (!strcmp(json_str(t, "type", ""), "collaborative")) cJSON_AddItemToObject(o, "comparison", evaluation_comparison(id));
  cJSON_AddNumberToObject(o, "last_seq", (double)event_last_seq()); resp_json(rs, 200, o); return 0;
}
H(h_task_stop) {
  if (!id_valid(params[0])) { resp_error(rs, 400, "invalid", "bad id"); return 0; }
  cJSON *b = body_json(rq);
  if (rq->body_len && !b) { resp_error(rs, 400, "invalid", "body must be a JSON object"); return 0; }
  if (!rq->body_len) {
    if (engine_stop_task(params[0]) != 0) resp_error(rs, 409, "not_running", "the task is not running"); else resp_ok(rs);
    return 0;
  }
  char scope[8] = "", ref[96] = "", err[160] = "";
  if (validate_task_stop(b, scope, sizeof scope, ref, sizeof ref, err, sizeof err) != 0) {
    cJSON_Delete(b); resp_error(rs, 400, "invalid", err); return 0;
  }
  cJSON_Delete(b); cJSON *out = NULL;
  int rc = engine_stop_task_scoped(params[0], !strcmp(scope, "model") ? ref : NULL, &out);
  if (rc == -1 || rc == -3) { cJSON_Delete(out); resp_error(rs, 409, rc == -3 ? "not_running" : "not_running", rc == -3 ? "the model is not running" : "the task is not running"); }
  else if (rc == -2) { cJSON_Delete(out); resp_error(rs, 400, "invalid", "model_ref is not part of this task"); }
  else resp_json(rs, 200, out);
  return 0;
}
H(h_task_continue) {
  cJSON *b = body_json(rq); const char *a = json_str(b, "action", ""); int d = !strcmp(a, "continue") ? 1 : !strcmp(a, "finish") ? 2 : 0;
  if (!d) { cJSON_Delete(b); resp_error(rs, 400, "invalid", "action must be continue or finish"); return 0; }
  cJSON_Delete(b); if (engine_decide(params[0], d) != 0) resp_error(rs, 409, "not_waiting", "the task is not waiting for a decision"); else resp_ok(rs); return 0;
}
H(h_task_resume) {
  (void)rq; char err[300] = ""; if (engine_resume_task(params[0], err, sizeof err) != 0) resp_error(rs, 409, "cannot_resume", err); else resp_ok(rs); return 0;
}
H(h_task_outcome) {
  cJSON *b = body_json(rq); const char *l = json_str(b, "label", NULL);
  if (!l || !*l || strlen(l) > 60 || !id_valid(params[0])) { cJSON_Delete(b); resp_error(rs, 400, "invalid", "label is required (<=60 chars)"); return 0; }
  cJSON *t = task_get(params[0]); if (!t) { cJSON_Delete(b); resp_error(rs, 404, "not_found", "task not found"); return 0; }
  evaluation_set_outcome(params[0], l, json_str(b, "note", NULL)); cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "label", l);
  event_publish(params[0], json_str(t, "conversation_id", NULL), "outcome_recorded", p); cJSON_Delete(t); cJSON_Delete(b); resp_json(rs, 200, evaluation_comparison(params[0])); return 0;
}
H(h_task_events) {
  char a[32] = "0"; query_param(rq, "after", a, sizeof a); cJSON *rows = event_list(params[0], atoll(a), 1000), *r, *arr = cJSON_CreateArray();
  cJSON_ArrayForEach(r, rows) cJSON_AddItemToArray(arr, proto_event_from_row(r)); cJSON_Delete(rows);
  cJSON *o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "events", arr); resp_json(rs, 200, o); return 0;
}
H(h_task_comparison) { (void)rq; resp_json(rs, 200, evaluation_comparison(params[0])); return 0; }
