#include "core/task_manager.h"
#include "app/app_config.h"
#include "collaboration/collab.h"
#include "common/memory.h"
#include "common/string_utils.h"
#include "common/time_utils.h"
#include "conversation/context_builder.h"
#include "core/event_bus.h"
#include "core/task_state.h"
#include "observability/logger.h"
#include "observability/metrics.h"
#include "permissions/approval_manager.h"
#include "protocol/json_codec.h"
#include "protocol/request_validator.h"
#include "storage/repository.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

static task_ctx_t *g_head = NULL;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;

int task_manager_init(void) { return 0; }

void task_emit_status(task_ctx_t *t, const char *status, const char *stage) {
  task_update_status(t->task_id, status, stage, t->error[0] && (!strcmp(status, "failed")) ? t->error : NULL);
  cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "status", status); if (stage) cJSON_AddStringToObject(p, "stage", stage);
  if (t->error[0] && !strcmp(status, "failed")) cJSON_AddStringToObject(p, "error", t->error);
  event_publish(t->task_id, t->conv_id, "task_status", p);
}
void task_set_stage(task_ctx_t *t, const char *stage, int round) {
  task_update_status(t->task_id, "running", stage, NULL);
  cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "stage", stage); cJSON_AddNumberToObject(p, "round", round);
  event_publish(t->task_id, t->conv_id, "stage", p);
}
int task_wait_decision(task_ctx_t *t, int round, const char *reason) {
  task_emit_status(t, "waiting_for_user", "round_limit");
  cJSON *p = cJSON_CreateObject(); cJSON_AddNumberToObject(p, "round", round); cJSON_AddStringToObject(p, "reason", reason);
  event_publish(t->task_id, t->conv_id, "round_limit_reached", p);
  int d = 0;
  pthread_mutex_lock(&t->mu);
  while (!t->decision && !cancel_is(&t->cancel)) { struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_sec += 1; pthread_cond_timedwait(&t->cv, &t->mu, &ts); }
  d = t->decision; t->decision = 0; pthread_mutex_unlock(&t->mu);
  if (d) task_emit_status(t, "running", "discussion");
  return d;
}

static task_ctx_t *ctx_load(const char *task_id, char *err, size_t en) {
  cJSON *row = task_get(task_id); if (!row) { snprintf(err, en, "task not found"); return NULL; }
  cJSON *cfg = json_parse(json_str(row, "config", "{}")); if (!cfg) cfg = cJSON_CreateObject();
  task_ctx_t *t = xcalloc(1, sizeof *t);
  str_copy(t->task_id, ID_LEN, task_id); str_copy(t->conv_id, ID_LEN, json_str(row, "conversation_id", "")); str_copy(t->type, sizeof t->type, json_str(row, "type", "chat"));
  str_copy(t->user_msg_id, ID_LEN, json_str(cfg, "user_message_id", ""));
  t->prompt = str_dup(json_str(row, "prompt", ""));
  pthread_mutex_init(&t->mu, NULL); pthread_cond_init(&t->cv, NULL);
  cJSON *models = cJSON_GetObjectItemCaseSensitive(cfg, "models"), *m;
  cJSON_ArrayForEach(m, models) {
    if (t->n_models >= MAX_TASK_MODELS) break;
    model_ref_t *r = &t->models[t->n_models]; str_copy(r->provider, sizeof r->provider, json_str(m, "provider", "")); str_copy(r->model, sizeof r->model, json_str(m, "model", ""));
    char model_ref[96]; snprintf(model_ref, sizeof model_ref, "%s/%s", r->provider, r->model); str_copy(r->ref, sizeof r->ref, model_ref);
    cJSON *mr = model_get(r->provider, r->model); str_copy(r->display, sizeof r->display, json_str(mr, "display_name", r->model)); cJSON_Delete(mr);
    task_model_set_active(r, 1); cancel_reset(&t->model_cancel[t->n_models]); t->n_models++;
  }
  cJSON *plan = json_parse(json_str(row, "plan", NULL));
  cJSON *stopped = cJSON_GetObjectItemCaseSensitive(plan, "stopped_models"), *stop_ref;
  cJSON_ArrayForEach(stop_ref, stopped) if (cJSON_IsString(stop_ref)) {
    for (int i = 0; i < t->n_models; i++) if (!strcmp(t->models[i].ref, stop_ref->valuestring)) {
      task_model_set_active(&t->models[i], 0); cancel_set(&t->model_cancel[i]);
    }
  }
  cJSON_Delete(plan);
  cJSON *o = json_obj(cfg, "options"); const char *rs = json_str(o, "research", "auto");
  t->research_mode = !strcmp(rs, "on") ? 1 : !strcmp(rs, "off") ? 2 : 0;
  t->preflight = json_bool(o, "preflight", 1);
  t->tools_enabled = json_bool(o, "tools", 0);
  const char *environment = json_str(o, "environment", "workspace");
  if (!strcmp(environment, "termux")) {
    str_copy(t->environment, sizeof t->environment, "termux");
    str_copy(t->path_root, sizeof t->path_root, app_config()->home_dir);
  } else {
    str_copy(t->environment, sizeof t->environment, "workspace");
    str_copy(t->path_root, sizeof t->path_root, app_config()->workspace);
  }
  t->isolated = !strcmp(t->environment, "workspace");
  t->bash_enabled = t->tools_enabled && !t->isolated && json_bool(o, "bash", 0);
  t->fallback = json_bool(o, "fallback", 1);
  t->soft_limit = json_int(o, "soft_round_limit", app_config()->soft_round_limit); t->hard_ceiling = app_config()->hard_round_ceiling; { int mr = json_int(o, "max_rounds", 0); if (mr > 0 && mr <= 50) t->hard_ceiling = mr; }
  t->max_tool_steps = app_config()->max_tool_steps; str_copy(t->synth_ref, sizeof t->synth_ref, json_str(o, "synthesizer", ""));
  t->history = context_build_history(t->conv_id, t->user_msg_id, app_config()->context_max_chars, &t->history_trimmed);
  cJSON_Delete(cfg); cJSON_Delete(row);
  if (t->n_models == 0) { snprintf(err, en, "task has no models"); free(t->prompt); free(t->history); free(t); return NULL; }
  return t;
}
static void ctx_free(task_ctx_t *t) { free(t->prompt); free(t->history); free(t->research_text); pthread_mutex_destroy(&t->mu); pthread_cond_destroy(&t->cv); free(t); }

static void *task_thread(void *arg) {
  task_ctx_t *t = arg; int rc;
  metric_add(M_TASKS_STARTED, 1); task_emit_status(t, "running", "starting");
  if (!strcmp(t->type, "collaborative")) rc = collab_run(t); else if (!strcmp(t->type, "coding_split")) rc = coding_run(t); else rc = chat_run(t);
  if (rc == 0) { task_emit_status(t, "completed", "done"); metric_add(M_TASKS_COMPLETED, 1); }
  else if (cancel_is(&t->cancel)) { task_emit_status(t, global_stop_is() ? "interrupted" : "cancelled", NULL); }
  else { if (!t->error[0]) str_copy(t->error, sizeof t->error, "task failed"); task_emit_status(t, "failed", NULL); metric_add(M_TASKS_FAILED, 1); }
  LOGI(LOG_ENGINE, "task %s finished rc=%d", t->task_id, rc);
  __atomic_store_n(&t->finished, 1, __ATOMIC_RELEASE); return NULL;
}
static void reap_locked(void) {
  task_ctx_t **pp = &g_head;
  while (*pp) {
    task_ctx_t *t = *pp;
    if (__atomic_load_n(&t->finished, __ATOMIC_ACQUIRE)) { pthread_join(t->thread, NULL); *pp = t->next; ctx_free(t); } else pp = &t->next;
  }
}
int task_manager_start(const char *task_id, char *err, size_t en) {
  pthread_mutex_lock(&g_mu); reap_locked();
  for (task_ctx_t *x = g_head; x; x = x->next) if (!strcmp(x->task_id, task_id)) { pthread_mutex_unlock(&g_mu); snprintf(err, en, "task is already running"); return -1; }
  pthread_mutex_unlock(&g_mu);
  task_ctx_t *t = ctx_load(task_id, err, en); if (!t) return -1;
  if (active_models(t) == 0) { snprintf(err, en, "no active models remain for this task"); ctx_free(t); return -1; }
  pthread_mutex_lock(&g_mu); t->next = g_head; g_head = t; t->started = 1;
  if (pthread_create(&t->thread, NULL, task_thread, t) != 0) { g_head = t->next; pthread_mutex_unlock(&g_mu); snprintf(err, en, "cannot start worker"); ctx_free(t); return -1; }
  pthread_mutex_unlock(&g_mu); return 0;
}
static void stop_all_locked(task_ctx_t *t, char stopped[][96], int *nstopped) {
  cancel_set(&t->cancel);
  for (int i = 0; i < t->n_models; i++) {
    if (task_model_active(&t->models[i])) str_copy(stopped[(*nstopped)++], 96, t->models[i].ref);
    cancel_set(&t->model_cancel[i]); task_model_set_active(&t->models[i], 0);
  }
  pthread_mutex_lock(&t->mu); pthread_cond_broadcast(&t->cv); pthread_mutex_unlock(&t->mu);
}
int task_manager_stop_scoped(const char *id, const char *ref, cJSON **result) {
  char stopped[8][96] = {{0}}, remaining[8][96] = {{0}}, task_id[ID_LEN] = "", conv_id[ID_LEN] = "", stopped_ref[96] = "";
  int nstopped = 0, nremaining = 0, rc = -1, cancelling = 0; pthread_mutex_lock(&g_mu);
  for (task_ctx_t *t = g_head; t; t = t->next) {
    if (strcmp(t->task_id, id) || __atomic_load_n(&t->finished, __ATOMIC_ACQUIRE)) continue;
    str_copy(task_id, sizeof task_id, t->task_id);
    str_copy(conv_id, sizeof conv_id, t->conv_id);
    int idx = -1;
    if (ref) {
      for (int i = 0; i < t->n_models; i++) if (!strcmp(t->models[i].ref, ref)) { idx = i; break; }
      if (idx < 0) { rc = -2; break; }
      if (!task_model_active(&t->models[idx])) { rc = -3; break; }
      str_copy(stopped_ref, sizeof stopped_ref, t->models[idx].ref);
      if (active_models(t) <= 1) {
        stop_all_locked(t, stopped, &nstopped); cancelling = 1;
      } else {
        cancel_set(&t->model_cancel[idx]); task_model_set_active(&t->models[idx], 0);
        str_copy(stopped[nstopped++], sizeof stopped[0], t->models[idx].ref);
        for (int i = 0; i < t->n_models; i++) if (task_model_active(&t->models[i])) str_copy(remaining[nremaining++], sizeof remaining[0], t->models[i].ref);
      }
    } else {
      stop_all_locked(t, stopped, &nstopped); cancelling = 1;
    }
    rc = 0; break;
  }
  pthread_mutex_unlock(&g_mu);
  if (rc != 0) return rc;
  if (ref) { plan_record_stopped_model(task_id, stopped_ref); approval_cancel_pending(task_id, stopped_ref); }
  else approval_cancel_pending(task_id, NULL);
  for (int i = 0; i < nstopped; i++) {
    cJSON *event = cJSON_CreateObject(); cJSON_AddStringToObject(event, "model_ref", stopped[i]);
    cJSON_AddStringToObject(event, "reason", "user_stopped"); event_publish(task_id, conv_id, "model_dropped", event);
  }
  if (result) {
    cJSON *body = cJSON_CreateObject(), *sa = cJSON_AddArrayToObject(body, "stopped"), *ra = cJSON_AddArrayToObject(body, "remaining");
    for (int i = 0; i < nstopped; i++) cJSON_AddItemToArray(sa, cJSON_CreateString(stopped[i]));
    for (int i = 0; i < nremaining; i++) cJSON_AddItemToArray(ra, cJSON_CreateString(remaining[i]));
    cJSON_AddBoolToObject(body, "ok", 1); cJSON_AddStringToObject(body, "status", cancelling ? "cancelling" : "running"); *result = body;
  }
  return 0;
}
int task_manager_stop(const char *id) {
  return task_manager_stop_scoped(id, NULL, NULL);
}
int task_manager_decide(const char *id, int decision) {
  int rc = -1; pthread_mutex_lock(&g_mu);
  for (task_ctx_t *t = g_head; t; t = t->next) if (!strcmp(t->task_id, id) && !__atomic_load_n(&t->finished, __ATOMIC_ACQUIRE)) { pthread_mutex_lock(&t->mu); t->decision = decision; pthread_cond_broadcast(&t->cv); pthread_mutex_unlock(&t->mu); rc = 0; }
  pthread_mutex_unlock(&g_mu); return rc;
}
int task_manager_active(void) { int n = 0; pthread_mutex_lock(&g_mu); for (task_ctx_t *t = g_head; t; t = t->next) if (!__atomic_load_n(&t->finished, __ATOMIC_ACQUIRE)) n++; pthread_mutex_unlock(&g_mu); return n; }
int task_manager_is_active(const char *id) { int r = 0; pthread_mutex_lock(&g_mu); for (task_ctx_t *t = g_head; t; t = t->next) if (!__atomic_load_n(&t->finished, __ATOMIC_ACQUIRE) && !strcmp(t->task_id, id)) r = 1; pthread_mutex_unlock(&g_mu); return r; }
int task_manager_recover(void) {
  const char *states[] = {"running", "queued", "waiting_for_approval", "waiting_for_user"}; int n = 0;
  for (size_t i = 0; i < 4; i++) {
    cJSON *rows = task_list_by_status(states[i]), *r;
    cJSON_ArrayForEach(r, rows) {
      const char *id = json_str(r, "id", ""), *conv = json_str(r, "conversation_id", "");
      task_update_status(id, "interrupted", NULL, "the engine stopped while this task was running");
      cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "status", "interrupted"); cJSON_AddStringToObject(p, "reason", "engine restarted");
      event_publish(id, conv, "task_status", p); n++;
    }
    cJSON_Delete(rows);
  }
  if (n) LOGW(LOG_ENGINE, "marked %d unfinished task(s) as interrupted", n);
  return n;
}
void task_manager_shutdown(int wait_ms) {
  pthread_mutex_lock(&g_mu); for (task_ctx_t *t = g_head; t; t = t->next) { char dropped[8][96] = {{0}}; int n = 0; stop_all_locked(t, dropped, &n); } pthread_mutex_unlock(&g_mu);
  int64_t t0 = mono_ms();
  while (task_manager_active() > 0 && mono_ms() - t0 < wait_ms) sleep_ms(100);
  pthread_mutex_lock(&g_mu); reap_locked(); pthread_mutex_unlock(&g_mu);
}
