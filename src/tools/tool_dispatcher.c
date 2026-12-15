#include "tools/tools_impl.h"
#include "common/string_utils.h"
#include "core/event_bus.h"
#include "observability/logger.h"
#include "observability/metrics.h"
#include "permissions/approval_manager.h"
#include "permissions/policy_engine.h"
#include "protocol/json_codec.h"
#include "security/redaction.h"
#include "storage/repository.h"
#include "security/path_guard.h"
#include <stdlib.h>
#include <string.h>

static char *audit_params(const cJSON *args) {
  cJSON *c = cJSON_Duplicate(args, 1); cJSON *it;
  cJSON_ArrayForEach(it, c) if (cJSON_IsString(it) && strlen(it->valuestring) > 300) {
    char *s = str_fmt("<%zu chars>", strlen(it->valuestring)); free(it->valuestring); it->valuestring = s; }
  char *j = json_dump(c); cJSON_Delete(c); char *r = redact_dup(j); free(j); return r;
}
static void finish(const tool_ctx_t *ctx, const char *call_id, const char *status, const tool_result_t *res, const char *approval, const op_info_t *op, const char *tool) {
  char *out = redact_dup(res->output ? res->output : ""); char *tr = str_truncate_dup(out, 4000); free(out);
  toolcall_finish(call_id, status, tr, res->error[0] ? res->error : NULL, approval); free(tr);
  cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "call_id", call_id); cJSON_AddStringToObject(p, "tool", tool); cJSON_AddStringToObject(p, "status", status);
  cJSON_AddStringToObject(p, "requester", ctx->requester ? ctx->requester : ""); if (op) cJSON_AddStringToObject(p, "effect", op->effect);
  event_publish(ctx->task_id, ctx->conv_id, "tool_call", p);
  LOGI(LOG_TOOLS, "task=%s tool=%s status=%s requester=%s %s", ctx->task_id ? ctx->task_id : "-", tool, status, ctx->requester ? ctx->requester : "-", op ? op->effect : "");
}
static void tool_dispatch_scoped(const tool_ctx_t *ctx, const char *name, const cJSON *args, tool_result_t *res) {
  memset(res, 0, sizeof *res); metric_add(M_TOOL_CALLS, 1);
  const tool_def_t *t = tool_find(name); char *pj = args ? audit_params(args) : str_dup("{}"); char call_id[ID_LEN];
  if (!t) { tool_fail(res, "unknown tool: %s", name ? name : "?"); toolcall_create(ctx->task_id, ctx->run_id, ctx->requester, name ? name : "?", pj, NULL, call_id); finish(ctx, call_id, "rejected", res, NULL, NULL, name ? name : "?"); free(pj); return; }
  if ((!strcmp(name, "run_bash") && (!ctx->bash_enabled || ctx->isolated || !ctx->environment || strcmp(ctx->environment, "termux"))) ||
      (ctx->isolated && (!strcmp(name, "run_process") || !strcmp(name, "run_test") || !strcmp(name, "build_project")))) {
    tool_fail(res, "this process tool is disabled in the selected environment");
    toolcall_create(ctx->task_id, ctx->run_id, ctx->requester, name, pj, NULL, call_id); free(pj);
    finish(ctx, call_id, "rejected", res, NULL, NULL, name); return;
  }
  op_info_t op; char err[300];
  if (op_describe(name, args, &op, err, sizeof err) != 0) {
    tool_fail(res, "%s", err); toolcall_create(ctx->task_id, ctx->run_id, ctx->requester, name, pj, NULL, call_id); finish(ctx, call_id, "rejected", res, NULL, NULL, name); free(pj); return; }
  toolcall_create(ctx->task_id, ctx->run_id, ctx->requester, name, pj, op_class_name(op.cls), call_id); free(pj);
  char reason[200]; policy_decision_t d = policy_decide(&op, reason, sizeof reason); char approval[ID_LEN] = ""; const char *appr = NULL;
  if (d == POL_DENY) { tool_fail(res, "denied by policy"); finish(ctx, call_id, "denied", res, NULL, &op, name); return; }
  if (d == POL_ASK) {
    int ok = approval_request(ctx, call_id, &op, approval); appr = approval;
    if (!ok) { tool_fail(res, cancel_is(ctx->cancel) ? "cancelled while waiting for approval" : "the user denied this action (or the request expired)"); finish(ctx, call_id, "denied", res, appr, &op, name); return; }
  }
  int lock = op.cls == OP_WRITE_NEW || op.cls == OP_WRITE_OVERWRITE || op.cls == OP_DELETE;
  if (lock) path_lock_acquire(op.target, ctx->cancel);
  int rc = t->execute(ctx, args, &op, res);
  if (lock) path_lock_release(op.target);
  if (rc == 0 && res->ok) finish(ctx, call_id, "completed", res, appr, &op, name);
  else { if (!res->error[0]) tool_fail(res, "tool failed"); finish(ctx, call_id, "failed", res, appr, &op, name); }
}
void tool_dispatch(const tool_ctx_t *ctx, const char *name, const cJSON *args, tool_result_t *res) {
  char err[160];
  if (!ctx || path_guard_scope_enter(ctx->path_root, err, sizeof err) != 0) {
    memset(res, 0, sizeof *res); tool_fail(res, "%s", ctx ? err : "missing tool context"); return;
  }
  tool_dispatch_scoped(ctx, name, args, res);
  path_guard_scope_leave();
}
