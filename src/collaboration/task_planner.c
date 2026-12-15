#include "collaboration/collab.h"
#include "common/string_utils.h"
#include "core/event_bus.h"
#include "observability/logger.h"
#include "protocol/json_codec.h"
#include "research/research.h"
#include "storage/repository.h"
#include "common/ids.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

static pthread_mutex_t g_plan_mu = PTHREAD_MUTEX_INITIALIZER;
static cJSON *load_plan(const char *task_id) {
  cJSON *row = task_get(task_id), *plan = row ? json_parse(json_str(row, "plan", NULL)) : NULL;
  cJSON_Delete(row);
  if (!plan || !cJSON_IsObject(plan)) { cJSON_Delete(plan); plan = cJSON_CreateObject(); }
  return plan;
}
static void save_plan(const char *task_id, cJSON *plan) {
  char *pj = json_dump(plan); task_set_plan(task_id, pj); free(pj); cJSON_Delete(plan);
}
void plan_set_key(const char *task_id, const char *key, cJSON *val) {
  if (!val) return;
  pthread_mutex_lock(&g_plan_mu);
  cJSON *plan = load_plan(task_id);
  cJSON_DeleteItemFromObjectCaseSensitive(plan, key); cJSON_AddItemToObject(plan, key, val);
  save_plan(task_id, plan);
  pthread_mutex_unlock(&g_plan_mu);
}
void plan_record_stopped_model(const char *task_id, const char *model_ref) {
  if (!task_id || !model_ref || !*model_ref) return;
  pthread_mutex_lock(&g_plan_mu);
  cJSON *plan = load_plan(task_id), *stopped = cJSON_GetObjectItemCaseSensitive(plan, "stopped_models");
  if (!cJSON_IsArray(stopped)) {
    cJSON_DeleteItemFromObjectCaseSensitive(plan, "stopped_models");
    stopped = cJSON_AddArrayToObject(plan, "stopped_models");
  }
  int exists = 0; cJSON *item;
  cJSON_ArrayForEach(item, stopped) if (cJSON_IsString(item) && !strcmp(item->valuestring, model_ref)) { exists = 1; break; }
  if (!exists) cJSON_AddItemToArray(stopped, cJSON_CreateString(model_ref));
  save_plan(task_id, plan);
  pthread_mutex_unlock(&g_plan_mu);
}
/* Decides whether the task needs external research (engine decision, recorded with its reason) and runs it. Never fatal. */
int stage_research(task_ctx_t *t) {
  int mode = t->research_mode;
  research_decision_t d = research_classify(t->prompt, mode);
  if (mode == 0 && !strcmp(t->type, "coding_split")) { d.needs = 0; str_copy(d.kind, sizeof d.kind, "coding"); str_copy(d.reason, sizeof d.reason, "coding task: no web research by default"); }
  { cJSON *r = cJSON_CreateObject(); cJSON_AddBoolToObject(r, "needed", d.needs); cJSON_AddStringToObject(r, "kind", d.kind); cJSON_AddStringToObject(r, "reason", d.reason); plan_set_key(t->task_id, "research", r); }
  cJSON *p = cJSON_CreateObject(); cJSON_AddBoolToObject(p, "needed", d.needs); cJSON_AddStringToObject(p, "kind", d.kind); cJSON_AddStringToObject(p, "reason", d.reason);
  event_publish(t->task_id, t->conv_id, "research_decision", p);
  if (!d.needs) return 0;
  cJSON *existing = sources_list(t->task_id);
  if (cJSON_GetArraySize(existing) > 0) { t->research_text = research_context_from_db(t->task_id); t->n_sources = cJSON_GetArraySize(existing); cJSON_Delete(existing); return 0; }
  cJSON_Delete(existing);
  task_set_stage(t, "research", 0);
  const model_ref_t *qm = &t->models[0]; for (int i = 0; i < t->n_models; i++) if (task_model_active(&t->models[i])) { qm = &t->models[i]; break; }
  char err[300] = ""; char *ctx = NULL; int ns = 0; cJSON *queries = NULL;
  char adapter[32] = ""; research_run(t->task_id, t->prompt, qm->provider, qm->model, &t->cancel, &ctx, &ns, &queries, adapter, err, sizeof err);
  t->research_text = ctx; t->n_sources = ns;
  if (ns == 0) snprintf(t->research_note, sizeof t->research_note, "Research was needed but no usable sources were found (%.170s). Do not assert recent facts you cannot support; say what is missing.", err[0] ? err : "no results");
  { cJSON *r = cJSON_CreateObject(); cJSON_AddBoolToObject(r, "needed", 1); cJSON_AddStringToObject(r, "kind", d.kind); cJSON_AddStringToObject(r, "reason", d.reason);
    cJSON_AddStringToObject(r, "adapter", adapter); cJSON_AddNumberToObject(r, "sources", ns); if (queries) cJSON_AddItemToObject(r, "queries", cJSON_Duplicate(queries, 1)); plan_set_key(t->task_id, "research", r); }
  cJSON *e = cJSON_CreateObject(); cJSON_AddNumberToObject(e, "sources", ns); cJSON_AddStringToObject(e, "adapter", adapter); if (queries) cJSON_AddItemToObject(e, "queries", queries); if (err[0]) cJSON_AddStringToObject(e, "note", err);
  event_publish(t->task_id, t->conv_id, "research", e);
  LOGI(LOG_ENGINE, "task %s research: %d sources", t->task_id, ns);
  return 0;
}

static int has_arabic(const char *s) { for (; s && *s; s++) if ((unsigned char)*s >= 0xD8 && (unsigned char)*s <= 0xDB) return 1; return 0; }
/* One cheap call before spending tokens on a whole collaboration: is the request clear enough to work on? Never blocks on errors. */
int stage_preflight(task_ctx_t *t) {
  if (!t->preflight) return 0;
  task_set_stage(t, "preflight", 0);
  const char *sys = "You decide whether a request is clear enough for several AI analysts to work on it. Output ONLY JSON: "
                    "{\"clear\":true|false,\"question\":\"one short clarifying question, in the user's language\",\"reason\":\"why\"}. "
                    "Be lenient: answer clear=true when a reasonable interpretation exists even if details are missing. Answer clear=false only when the request is meaningless, "
                    "garbled, or so ambiguous that the analysts would have to guess what is wanted.";
  char *blk = prompt_task_block(t); run_spec_t sp = {"preflight", 0, sys, blk, 1, 0, 0}; run_out_t out;
  const model_ref_t *m = &t->models[0]; for (int i = 0; i < t->n_models; i++) if (task_model_active(&t->models[i])) { m = &t->models[i]; break; }
  int rc = run_model(t, m, &sp, &out); free(blk);
  if (rc != 0) { LOGW(LOG_ENGINE, "task %s: preflight skipped (%s)", t->task_id, out.error); return 0; }
  cJSON *j = json_extract_parse(out.text); run_out_free(&out);
  int clear = j ? json_bool(j, "clear", 1) : 1; const char *q = j ? json_str(j, "question", "") : "";
  cJSON *r = cJSON_CreateObject(); cJSON_AddBoolToObject(r, "clear", clear); cJSON_AddStringToObject(r, "question", q); cJSON_AddStringToObject(r, "reason", j ? json_str(j, "reason", "") : "");
  plan_set_key(t->task_id, "preflight", r);
  cJSON *ev = cJSON_CreateObject(); cJSON_AddBoolToObject(ev, "clear", clear); cJSON_AddStringToObject(ev, "question", q); event_publish(t->task_id, t->conv_id, "preflight", ev);
  int stop = !clear && q[0];
  if (stop) {
    char mid[ID_LEN]; int ar = has_arabic(t->prompt);
    char *body = str_fmt("%s\n\n%s", q, ar ? "_لم أبدأ التحليل الجماعي حتى لا تُهدر الرموز على طلب غير واضح. أجب عن السؤال أو أعد الإرسال مع إيقاف «فحص وضوح الطلب»._"
                                              : "_I did not start the collaboration so tokens are not spent on an unclear request. Answer the question, or resend with “request clarity check” turned off._");
    msg_add(t->conv_id, "assistant", ar ? "تحقق قبل البدء" : "Before starting", body, t->task_id, "{\"kind\":\"clarification\"}", mid);
    task_set_report(t->task_id, q); free(body);
    cJSON *p2 = cJSON_CreateObject(); cJSON_AddStringToObject(p2, "message_id", mid); event_publish(t->task_id, t->conv_id, "report_ready", p2);
  }
  cJSON_Delete(j); return stop;
}
