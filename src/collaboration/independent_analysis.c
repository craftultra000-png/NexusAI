#include "collaboration/collab.h"
#include "common/string_utils.h"
#include "core/event_bus.h"
#include "core/scheduler.h"
#include "protocol/json_codec.h"
#include <stdlib.h>
#include <string.h>

typedef struct { task_ctx_t *t; char *user; run_out_t out[MAX_TASK_MODELS]; int rc[MAX_TASK_MODELS]; } ia_t;
static void worker(int i, void *a) {
  ia_t *x = a; if (!task_model_active(&x->t->models[i])) { x->rc[i] = 1; return; }
  run_spec_t sp = {"independent", 0, SYS_COLLAB, x->user, 0, 0, 0}; x->rc[i] = run_model(x->t, &x->t->models[i], &sp, &x->out[i]);
}
int stage_independent(task_ctx_t *t) {
  task_set_stage(t, "independent", 0);
  ia_t x; memset(&x, 0, sizeof x); x.t = t; x.user = prompt_independent(t);
  sched_parallel(t->n_models, worker, &x);
  for (int i = 0; i < t->n_models; i++) {
    if (x.rc[i] == 0) { run_out_free(&x.out[i]); continue; }
    if (x.rc[i] == 1) continue;
    if (cancel_requested(&t->model_cancel[i])) continue;
    task_model_set_active(&t->models[i], 0);
    cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "model_ref", t->models[i].ref); cJSON_AddStringToObject(p, "reason", x.out[i].error); cJSON_AddStringToObject(p, "stage", "independent");
    event_publish(t->task_id, t->conv_id, "model_dropped", p);
  }
  free(x.user);
  if (active_models(t) == 0) { str_copy(t->error, sizeof t->error, "no model produced an analysis"); return -1; }
  return cancel_is(&t->cancel) ? -1 : 0;
}
