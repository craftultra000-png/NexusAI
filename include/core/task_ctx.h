#ifndef CORE_TASK_CTX_H
#define CORE_TASK_CTX_H
#include "common/cancel.h"
#include "common/ids.h"
#include <cjson/cJSON.h>
#include <limits.h>
#include <pthread.h>
#define MAX_TASK_MODELS 8
typedef struct { char ref[96], provider[32], model[64], display[96]; int active; } model_ref_t;
static inline int task_model_active(const model_ref_t *m) { return m && __atomic_load_n(&m->active, __ATOMIC_ACQUIRE); }
static inline void task_model_set_active(model_ref_t *m, int active) { if (m) __atomic_store_n(&m->active, active, __ATOMIC_RELEASE); }
typedef struct task_ctx {
  char task_id[ID_LEN], conv_id[ID_LEN], type[24], user_msg_id[ID_LEN], path_root[PATH_MAX], environment[16];
  char *prompt, *history;
  model_ref_t models[MAX_TASK_MODELS]; int n_models;
  cancel_t model_cancel[MAX_TASK_MODELS];
  int preflight, research_mode, tools_enabled, bash_enabled, isolated, fallback, soft_limit, hard_ceiling, max_tool_steps, history_trimmed;
  char synth_ref[96];
  char *research_text; int n_sources; char research_note[300];
  cancel_t cancel;
  pthread_mutex_t mu; pthread_cond_t cv; int decision; /* 0 none, 1 continue, 2 finish */
  pthread_t thread; int started, finished;
  char error[400];
  struct task_ctx *next;
} task_ctx_t;
/* status/stage helpers (persist + publish an event) */
void task_emit_status(task_ctx_t *t, const char *status, const char *stage);
void task_set_stage(task_ctx_t *t, const char *stage, int round);
/* blocks in waiting_for_user until the user decides. returns 1 continue, 2 finish, 0 cancelled */
int task_wait_decision(task_ctx_t *t, int round, const char *reason);
#endif
