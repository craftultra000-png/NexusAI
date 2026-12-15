#include "permissions/approval_manager.h"
#include "app/app_config.h"
#include "common/string_utils.h"
#include "core/event_bus.h"
#include "observability/logger.h"
#include "observability/metrics.h"
#include "protocol/json_codec.h"
#include "storage/repository.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_PENDING 64
static struct { char id[ID_LEN], task_id[ID_LEN], requester[96]; int decision; int used; } g_pend[MAX_PENDING]; /* decision: 0 pending 1 approved 2 denied */
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;

int approval_pending_count(void) {
  pthread_mutex_lock(&g_mu); int n = 0; for (int i = 0; i < MAX_PENDING; i++) if (g_pend[i].used && g_pend[i].decision == 0) n++;
  pthread_mutex_unlock(&g_mu); return n;
}
void approval_cancel_pending(const char *task_id, const char *model_ref) {
  char ids[MAX_PENDING][ID_LEN]; int n = 0;
  pthread_mutex_lock(&g_mu);
  for (int i = 0; i < MAX_PENDING; i++) {
    if (!g_pend[i].used || g_pend[i].decision != 0) continue;
    if (task_id && strcmp(g_pend[i].task_id, task_id)) continue;
    if (model_ref && strcmp(g_pend[i].requester, model_ref)) continue;
    g_pend[i].decision = 2; str_copy(ids[n++], ID_LEN, g_pend[i].id);
  }
  if (n) pthread_cond_broadcast(&g_cv);
  pthread_mutex_unlock(&g_mu);
  for (int i = 0; i < n; i++) {
    approval_decide(ids[i], "cancelled");
    cJSON *a = approval_get(ids[i]); const char *tid = json_str(a, "task_id", task_id);
    cJSON *e = cJSON_CreateObject(); cJSON_AddStringToObject(e, "approval_id", ids[i]); cJSON_AddStringToObject(e, "decision", "cancelled");
    event_publish(tid, NULL, "approval_decided", e); cJSON_Delete(a);
  }
}
int approval_resolve(const char *id, int approve) {
  int rc = -1;
  pthread_mutex_lock(&g_mu);
  for (int i = 0; i < MAX_PENDING; i++) if (g_pend[i].used && !strcmp(g_pend[i].id, id) && g_pend[i].decision == 0) { g_pend[i].decision = approve ? 1 : 2; rc = 0; }
  pthread_cond_broadcast(&g_cv); pthread_mutex_unlock(&g_mu);
  if (rc == 0) {
    approval_decide(id, approve ? "approved" : "denied");
    cJSON *a = approval_get(id); const char *tid = json_str(a, "task_id", NULL);
    cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "approval_id", id); cJSON_AddStringToObject(p, "decision", approve ? "approved" : "denied");
    event_publish(tid, NULL, "approval_decided", p); cJSON_Delete(a);
  }
  return rc;
}
int approval_request(const tool_ctx_t *ctx, const char *toolcall_id, const op_info_t *op, char id_out[ID_LEN]) {
  cJSON *sum = cJSON_CreateObject();
  cJSON_AddStringToObject(sum, "tool", op->tool); cJSON_AddStringToObject(sum, "class", op_class_name(op->cls)); cJSON_AddStringToObject(sum, "effect", op->effect);
  cJSON_AddStringToObject(sum, "target", op->cls == OP_EXECUTE || op->cls == OP_EXTERNAL_READ ? op->target : op_display_path(op->target)); cJSON_AddStringToObject(sum, "destination", op->destination);
  cJSON_AddNumberToObject(sum, "bytes", (double)op->bytes); cJSON_AddStringToObject(sum, "requester", ctx->requester ? ctx->requester : "");
  char *sj = cJSON_PrintUnformatted(sum);
  approval_create(ctx->task_id, toolcall_id, sj, id_out);
  pthread_mutex_lock(&g_mu);
  int slot = -1; for (int i = 0; i < MAX_PENDING; i++) if (!g_pend[i].used) { slot = i; break; }
  if (slot < 0) { pthread_mutex_unlock(&g_mu); approval_decide(id_out, "denied"); cJSON_free(sj); cJSON_Delete(sum); return 0; }
  g_pend[slot].used = 1; g_pend[slot].decision = 0; str_copy(g_pend[slot].id, ID_LEN, id_out);
  str_copy(g_pend[slot].task_id, ID_LEN, ctx->task_id ? ctx->task_id : "");
  str_copy(g_pend[slot].requester, sizeof g_pend[slot].requester, ctx->requester ? ctx->requester : "");
  pthread_mutex_unlock(&g_mu);
  metric_add(M_APPROVALS, 1);
  cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "approval_id", id_out); cJSON_AddItemToObject(p, "summary", sum);
  if (ctx->task_id) task_update_status(ctx->task_id, "waiting_for_approval", NULL, NULL);
  event_publish(ctx->task_id, ctx->conv_id, "approval_required", p); cJSON_free(sj);
  int timeout = app_config()->approval_timeout_s, result = 0; time_t start = time(NULL);
  pthread_mutex_lock(&g_mu);
  for (;;) {
    if (g_pend[slot].decision) { result = g_pend[slot].decision == 1; break; }
    if (cancel_is(ctx->cancel) || time(NULL) - start >= timeout) break;
    struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_sec += 1; pthread_cond_timedwait(&g_cv, &g_mu, &ts);
  }
  int decided = g_pend[slot].decision != 0; g_pend[slot].used = 0;
  pthread_mutex_unlock(&g_mu);
  if (!decided) {
    approval_decide(id_out, "expired");
    cJSON *e = cJSON_CreateObject(); cJSON_AddStringToObject(e, "approval_id", id_out); cJSON_AddStringToObject(e, "decision", cancel_is(ctx->cancel) ? "cancelled" : "expired");
    event_publish(ctx->task_id, ctx->conv_id, "approval_decided", e);
  }
  if (ctx->task_id && !cancel_is(ctx->cancel)) task_update_status(ctx->task_id, "running", NULL, NULL);
  LOGI(LOG_SECURITY, "approval %s tool=%s class=%s result=%s", id_out, op->tool, op_class_name(op->cls), result ? "approved" : decided ? "denied" : "expired");
  return result;
}
