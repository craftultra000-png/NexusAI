#include "collaboration/collab.h"
#include "common/memory.h"
#include "common/string_utils.h"
#include "core/event_bus.h"
#include "core/scheduler.h"
#include "observability/logger.h"
#include "protocol/json_codec.h"
#include "providers/pricing.h"
#include "storage/repository.h"
#include <stdlib.h>
#include <string.h>

#define MAX_SUB 12
typedef struct { char id[24], title[120], deps[160]; char *desc, *result; int assignee, done; } sub_t;
typedef struct { task_ctx_t *t; sub_t *subs; int n; int ready[MAX_SUB]; int nready; char **reviews; } cx_t;
static const char *SYS_CODER = "You are a software engineer working inside a sandboxed workspace through the tools listed below. Make focused changes, verify them with tests "
                               "when possible, and finish with a short report: what you did, which files changed, and anything left undone. Reply in the user's language.";

static void sub_worker(int k, void *a) {
  cx_t *x = a; sub_t *s = &x->subs[x->ready[k]]; task_ctx_t *t = x->t; const model_ref_t *m = &t->models[s->assignee];
  sb_t ov; sb_init(&ov); for (int i = 0; i < x->n; i++) sb_appendf(&ov, "- %s: %s (assigned to %s)\n", x->subs[i].id, x->subs[i].title, t->models[x->subs[i].assignee].display);
  char *blk = prompt_task_block(t);
  char *user = str_fmt("%sPLAN (all subtasks):\n%s\nYOUR SUBTASK %s — %s:\n%s\n\nOther engineers handle the other subtasks in the same workspace; touch only what your subtask needs.", blk, ov.d, s->id, s->title, s->desc);
  char stage[48]; snprintf(stage, sizeof stage, "code:%.40s", s->id);
  run_spec_t sp = {stage, 0, SYS_CODER, user, 0, 1, 0}; run_out_t out;
  if (run_model(t, m, &sp, &out) == 0) s->result = str_dup(out.text); else s->result = str_fmt("(failed: %s)", out.error);
  run_out_free(&out); free(user); free(blk); sb_free(&ov);
}
static void review_worker(int i, void *a) {
  cx_t *x = a; task_ctx_t *t = x->t; if (!task_model_active(&t->models[i])) return;
  sb_t b; sb_init(&b); for (int k = 0; k < x->n; k++) sb_appendf(&b, "### %s — %s (by %s)\n%.2500s\n\n", x->subs[k].id, x->subs[k].title, t->models[x->subs[k].assignee].display, x->subs[k].result ? x->subs[k].result : "");
  char *blk = prompt_task_block(t);
  char *user = str_fmt("%sThe engineers reported:\n%s\nReview the actual result in the workspace using READ-ONLY tools (list, read, search). Do not modify anything. "
                       "List concrete problems (bugs, missing pieces, risks) with file names, or reply \"OK\" if you find none.", blk, b.d);
  run_spec_t sp = {"code_review", 0, SYS_CODER, user, 0, 1, 1}; run_out_t out;
  x->reviews[i] = run_model(t, &t->models[i], &sp, &out) == 0 ? str_dup(out.text) : str_fmt("(review failed: %s)", out.error);
  run_out_free(&out); free(user); free(blk); sb_free(&b);
}
int coding_run(task_ctx_t *t) {
  if (stage_preflight(t) == 1) return 0;
  if (active_models(t) == 0) return -1;
  task_set_stage(t, "planning", 0);
  sub_t subs[MAX_SUB]; memset(subs, 0, sizeof subs); int n = 0;
  if (active_models(t) > 1) {
    char *blk = prompt_task_block(t);
    char *user = str_fmt("%sSplit this work into between 2 and %d subtasks that different engineers can do mostly in parallel. Output ONLY JSON: "
                         "{\"subtasks\":[{\"id\":\"t1\",\"title\":\"...\",\"description\":\"precise instructions\",\"depends_on\":[]}]}", blk, t->n_models * 2 < MAX_SUB ? t->n_models * 2 : MAX_SUB);
    run_spec_t sp = {"code_plan", 0, "You are a pragmatic software planner.", user, 1, 0, 0}; run_out_t out;
    int planner = 0; while (planner < t->n_models && !task_model_active(&t->models[planner])) planner++;
    if (planner < t->n_models && run_model(t, &t->models[planner], &sp, &out) == 0) {
      cJSON *j = json_extract_parse(out.text), *s;
      cJSON_ArrayForEach(s, cJSON_GetObjectItemCaseSensitive(j, "subtasks")) {
        if (n >= MAX_SUB) break;
        const char *id = json_str(s, "id", NULL), *ti = json_str(s, "title", NULL), *de = json_str(s, "description", NULL);
        if (!id || !de) continue;
        str_copy(subs[n].id, sizeof subs[n].id, id); str_copy(subs[n].title, sizeof subs[n].title, ti ? ti : id); subs[n].desc = str_dup(de);
        cJSON *dep = cJSON_GetObjectItemCaseSensitive(s, "depends_on"), *d; sb_t db; sb_init(&db); cJSON_ArrayForEach(d, dep) if (cJSON_IsString(d)) sb_appendf(&db, ",%s,", d->valuestring);
        char *ds = sb_take(&db); str_copy(subs[n].deps, sizeof subs[n].deps, ds); free(ds); n++;
      }
      cJSON_Delete(j);
    }
    run_out_free(&out); free(user); free(blk);
  }
  if (n == 0) { str_copy(subs[0].id, sizeof subs[0].id, "t1"); str_copy(subs[0].title, sizeof subs[0].title, "Complete the task"); subs[0].desc = str_dup(t->prompt); n = 1; }
  int eligible[MAX_TASK_MODELS], neligible = 0; for (int i = 0; i < t->n_models; i++) if (task_model_active(&t->models[i])) eligible[neligible++] = i;
  if (!neligible) { for (int i = 0; i < n; i++) free(subs[i].desc); return -1; }
  int rr = 0; for (int i = 0; i < n; i++) subs[i].assignee = eligible[rr++ % neligible];
  cJSON *plan = cJSON_CreateObject(), *arr = cJSON_AddArrayToObject(plan, "subtasks");
  for (int i = 0; i < n; i++) { cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "id", subs[i].id); cJSON_AddStringToObject(o, "title", subs[i].title); cJSON_AddStringToObject(o, "assignee", t->models[subs[i].assignee].display); cJSON_AddItemToArray(arr, o); }
  plan_set_key(t->task_id, "subtasks", cJSON_Duplicate(arr, 1)); event_publish(t->task_id, t->conv_id, "plan", plan);
  cx_t x; memset(&x, 0, sizeof x); x.t = t; x.subs = subs; x.n = n; int remaining = n;
  task_set_stage(t, "implementation", 0);
  while (remaining > 0 && !cancel_is(&t->cancel)) {
    x.nready = 0;
    for (int i = 0; i < n; i++) {
      if (subs[i].done) continue;
      int ok = 1;
      for (int k = 0; k < n; k++) {
        char pat[sizeof subs[k].id + 3];
        size_t id_len = strnlen(subs[k].id, sizeof subs[k].id);
        pat[0] = ',';
        memcpy(pat + 1, subs[k].id, id_len);
        pat[id_len + 1] = ',';
        pat[id_len + 2] = '\0';
        if (!subs[k].done && k != i && strstr(subs[i].deps, pat)) ok = 0;
      }
      if (ok) x.ready[x.nready++] = i;
    }
    if (x.nready == 0) for (int i = 0; i < n; i++) if (!subs[i].done) { x.ready[x.nready++] = i; break; }
    sched_parallel(x.nready, sub_worker, &x);
    for (int k = 0; k < x.nready; k++) { subs[x.ready[k]].done = 1; remaining--; }
  }
  int rc = cancel_is(&t->cancel) ? -1 : 0;
  if (rc == 0) {
    task_set_stage(t, "review", 0); x.reviews = calloc((size_t)t->n_models, sizeof *x.reviews); sched_parallel(t->n_models, review_worker, &x);
    if (cancel_is(&t->cancel)) rc = -1;
  }
  if (rc == 0) {
    task_set_stage(t, "report", 0); sb_t b; sb_init(&b);
    sb_append(&b, "# Coding report\n\n## Subtasks\n\n");
    for (int i = 0; i < n; i++) sb_appendf(&b, "### %s — %s (%s)\n%.3000s\n\n", subs[i].id, subs[i].title, t->models[subs[i].assignee].display, subs[i].result ? subs[i].result : "");
    sb_append(&b, "## Cross-review\n\n");
    for (int i = 0; i < t->n_models; i++) if (x.reviews[i]) sb_appendf(&b, "**%s:** %.3000s\n\n", t->models[i].display, x.reviews[i]);
    sb_append(&b, "## Actions recorded by the engine\n\n"); cJSON *calls = toolcall_list(t->task_id), *c; int any = 0;
    cJSON_ArrayForEach(c, calls) {
      const char *tool = json_str(c, "tool", ""), *st = json_str(c, "status", "");
      if (!strcmp(tool, "read_file") || !strcmp(tool, "list_directory") || !strcmp(tool, "search_files")) continue;
      char *p = str_truncate_dup(json_str(c, "params", ""), 140); sb_appendf(&b, "- `%s` %s — %s (%s)\n", tool, p, st, json_str(c, "requester", "")); free(p); any = 1;
    }
    if (!any) sb_append(&b, "(no file or process actions)\n");
    cJSON_Delete(calls); cJSON *u = run_usage_totals(t->task_id);
    sb_appendf(&b, "\n**Usage:** %.0f calls · %.0f prompt tokens · %.0f completion tokens\n", json_num(u, "runs", 0), json_num(u, "prompt_tokens", 0), json_num(u, "completion_tokens", 0)); cJSON_Delete(u);
    { int un = 0; double cost = pricing_task_cost(t->task_id, &un); sb_appendf(&b, "**Estimated cost (list prices):** $%.4f%s\n", cost, un ? " (some calls have no price)" : ""); }
    char *rep = sb_take(&b); task_set_report(t->task_id, rep); char mid[ID_LEN];
    msg_add(t->conv_id, "assistant", "Coding report", rep, t->task_id, "{\"kind\":\"coding_report\"}", mid); free(rep);
    cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "message_id", mid); event_publish(t->task_id, t->conv_id, "report_ready", p);
  }
  for (int i = 0; i < n; i++) { free(subs[i].desc); free(subs[i].result); }
  if (x.reviews) { for (int i = 0; i < t->n_models; i++) free(x.reviews[i]); free(x.reviews); }
  return rc;
}
