#ifndef COLLAB_H
#define COLLAB_H
/* Internal contract between the task pipelines (chat, collaboration, coding) and the model runner. */
#include "core/task_ctx.h"
#include <stdint.h>

typedef struct { const char *stage; int round; const char *system; const char *user; int json_mode; int use_tools; int read_only_tools; } run_spec_t;
typedef struct { char run_id[ID_LEN]; char *text; int ok, reused; char error[300]; int64_t ptok, ctok; } run_out_t;
void run_out_free(run_out_t *o);
/* one model call (or agent loop) with checkpointing, events, token accounting. 0 on success */
int run_model(task_ctx_t *t, const model_ref_t *m, const run_spec_t *spec, run_out_t *out);
int active_models(const task_ctx_t *t);

/* prompts */
char *prompt_task_block(const task_ctx_t *t);
char *prompt_independent(const task_ctx_t *t);
char *prompt_discussion(const task_ctx_t *t, const char *own, const char *others, int round);
char *prompt_revision(const task_ctx_t *t, const char *own_initial, const char *discussion_digest);
char *prompt_synthesis(const task_ctx_t *t, const char *digest);
extern const char *SYS_COLLAB;

/* stages */
void plan_set_key(const char *task_id, const char *key, cJSON *val);   /* merges one key into tasks.plan (takes ownership of val) */
void plan_record_stopped_model(const char *task_id, const char *model_ref);
int stage_preflight(task_ctx_t *t);                /* 1 = the request needs clarification and the task ended with a question */
int stage_research(task_ctx_t *t);                 /* task_planner.c: decides + runs research when needed */
int stage_independent(task_ctx_t *t);
int stage_discussion(task_ctx_t *t, int *rounds_done);
int stage_revision(task_ctx_t *t);
int stage_final_report(task_ctx_t *t, int rounds);
char *exchange_build(const task_ctx_t *t, int round, int exclude_idx);   /* others' latest analyses, attributed */
double text_similarity(const char *a, const char *b);
char *position_text(const task_ctx_t *t, int idx, int round);            /* round 0 = independent analysis; stripped of the JSON footer */
int last_round_done(const task_ctx_t *t);                    /* shingle Jaccard, 0..1 */

/* pipelines */
int chat_run(task_ctx_t *t);
int collab_run(task_ctx_t *t);
int coding_run(task_ctx_t *t);
#endif
