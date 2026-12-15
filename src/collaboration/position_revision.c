#include "collaboration/collab.h"
#include "common/string_utils.h"
#include "core/event_bus.h"
#include "core/scheduler.h"
#include "protocol/json_codec.h"
#include "storage/repository.h"
#include <stdlib.h>
#include <string.h>

typedef struct { task_ctx_t *t; char *digest; run_out_t out[MAX_TASK_MODELS]; int rc[MAX_TASK_MODELS]; } pr_t;
static void worker(int i, void *a) {
  pr_t *x = a; task_ctx_t *t = x->t; if (!task_model_active(&t->models[i])) { x->rc[i] = 1; return; }
  char *own = position_text(t, i, 0), *user = prompt_revision(t, own, x->digest);
  run_spec_t sp = {"revision", 0, SYS_COLLAB, user, 1, 0, 0}; x->rc[i] = run_model(t, &t->models[i], &sp, &x->out[i]); free(own); free(user);
}
int stage_revision(task_ctx_t *t) {
  task_set_stage(t, "revision", 0);
  int last = last_round_done(t); pr_t x; memset(&x, 0, sizeof x); x.t = t;
  x.digest = last > 0 ? exchange_build(t, last, -1) : str_dup("(no discussion took place; positions are the independent analyses)");
  sched_parallel(t->n_models, worker, &x);
  for (int i = 0; i < t->n_models; i++) {
    if (x.rc[i] != 0) continue;
    cJSON *j = json_extract_parse(x.out[i].text); cJSON *init = run_find_completed(t->task_id, t->models[i].ref, "independent", 0);
    cJSON *imeta = init ? json_parse(json_str(init, "meta", "{}")) : NULL;
    const char *ilabel = json_str(imeta, "label", ""), *rlabel = json_str(j, "label", ""), *reason = j ? json_str(j, "reason", "") : "unstructured answer";
    int changed = j ? json_bool(j, "changed", 0) : 0; double conf = j ? json_num(j, "confidence", -1) : -1;
    cJSON *ch = j ? cJSON_GetObjectItemCaseSensitive(j, "what_changed") : NULL, *ob = j ? cJSON_GetObjectItemCaseSensitive(j, "remaining_objections") : NULL;
    char *chj = ch ? json_dump(ch) : str_dup("[]"), *obj = ob ? json_dump(ob) : str_dup("[]");
    revision_upsert(t->task_id, t->models[i].ref, json_str(init, "id", NULL), x.out[i].run_id, changed, reason, chj, obj, conf, ilabel, rlabel);
    cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "model_ref", t->models[i].ref); cJSON_AddBoolToObject(p, "changed", changed);
    cJSON_AddStringToObject(p, "initial_label", ilabel); cJSON_AddStringToObject(p, "revised_label", rlabel); event_publish(t->task_id, t->conv_id, "position_revision", p);
    free(chj); free(obj); cJSON_Delete(j); cJSON_Delete(init); cJSON_Delete(imeta); run_out_free(&x.out[i]);
  }
  free(x.digest); return cancel_is(&t->cancel) ? -1 : 0;
}
