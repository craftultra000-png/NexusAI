#include "collaboration/collab.h"
#include "common/memory.h"
#include "common/string_utils.h"
#include "core/event_bus.h"
#include "core/scheduler.h"
#include "observability/logger.h"
#include "protocol/json_codec.h"
#include "storage/repository.h"
#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---- text similarity (3-word shingles, Jaccard) used by the stagnation detector ---- */
static int cmp32(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }
static size_t shingles(const char *s, uint32_t **out) {
  size_t cap = 256, n = 0; uint32_t *h = xmalloc(cap * sizeof *h); uint32_t w[3] = {0, 0, 0}; int nw = 0;
  const char *p = s;
    while (*p) {
    while (*p && !(isalnum((unsigned char)*p) || (unsigned char)*p >= 0x80)) p++;
    if (!*p) break;
    uint32_t hv = 2166136261u;
    while (*p && (isalnum((unsigned char)*p) || (unsigned char)*p >= 0x80)) { hv = (hv ^ (uint32_t)tolower((unsigned char)*p)) * 16777619u; p++; }
    w[0] = w[1]; w[1] = w[2]; w[2] = hv; nw++;
    if (nw >= 3) { if (n == cap) { cap *= 2; h = xrealloc(h, cap * sizeof *h); } h[n++] = (w[0] * 31u + w[1]) * 31u + w[2]; }
  }
  qsort(h, n, sizeof *h, cmp32); size_t u = 0; for (size_t i = 0; i < n; i++) if (i == 0 || h[i] != h[i - 1]) h[u++] = h[i];
  *out = h; return u;
}
double text_similarity(const char *a, const char *b) {
  uint32_t *x, *y; size_t nx = shingles(a, &x), ny = shingles(b, &y);
  if (nx == 0 && ny == 0) { free(x); free(y); return 1.0; }
  size_t i = 0, j = 0, inter = 0; while (i < nx && j < ny) { if (x[i] == y[j]) { inter++; i++; j++; } else if (x[i] < y[j]) i++; else j++; }
  double r = (double)inter / (double)(nx + ny - inter); free(x); free(y); return r;
}

/* ---- positions and the exchange between analysts ---- */
char *position_text(const task_ctx_t *t, int idx, int round) {
  for (int r = round; r >= 0; r--) {
    cJSON *run = run_find_completed(t->task_id, t->models[idx].ref, r == 0 ? "independent" : "discussion", r);
    if (run) { char *s = json_strip_trailing(json_str(run, "response", "")); cJSON_Delete(run); return s; }
  }
  return str_dup("(no output)");
}
int last_round_done(const task_ctx_t *t) {
  cJSON *rows = rounds_list(t->task_id), *r; int last = 0;
  cJSON_ArrayForEach(r, rows) if (!strcmp(json_str(r, "status", ""), "completed")) last = json_int(r, "round_no", last);
  cJSON_Delete(rows); return last;
}
char *exchange_build(const task_ctx_t *t, int round, int exclude) {
  sb_t b; sb_init(&b);
  for (int j = 0; j < t->n_models; j++) {
    if (!task_model_active(&t->models[j]) || j == exclude) continue;
    char *txt = position_text(t, j, round); sb_appendf(&b, "### Analyst: %s\n%s\n\n", t->models[j].display, txt); free(txt);
  }
  return sb_take(&b);
}

typedef struct { task_ctx_t *t; int round; run_out_t out[MAX_TASK_MODELS]; int rc[MAX_TASK_MODELS]; } dr_t;
static void worker(int i, void *a) {
  dr_t *x = a; task_ctx_t *t = x->t; if (!task_model_active(&t->models[i])) { x->rc[i] = 1; return; }
  char *own = position_text(t, i, x->round - 1), *others = exchange_build(t, x->round - 1, i), *user = prompt_discussion(t, own, others, x->round);
  run_spec_t sp = {"discussion", x->round, SYS_COLLAB, user, 0, 0, 0}; x->rc[i] = run_model(t, &t->models[i], &sp, &x->out[i]);
  free(own); free(others); free(user);
}
static int converged_footer(const cJSON *f) {
  if (!f) return 0;
  if (json_bool(f, "converged", 0)) return 1;
  cJSON *rd = cJSON_GetObjectItemCaseSensitive(f, "remaining_disagreements"); return cJSON_IsArray(rd) && cJSON_GetArraySize(rd) == 0;
}
static int get_setting_int(const char *task, const char *k) { char key[100]; snprintf(key, sizeof key, "task:%s:%s", task, k); char *v = setting_get(key, "0"); int r = atoi(v); free(v); return r; }
static void set_setting_int(const char *task, const char *k, int v) { char key[100], val[16]; snprintf(key, sizeof key, "task:%s:%s", task, k); snprintf(val, sizeof val, "%d", v); setting_set(key, val); }

int stage_discussion(task_ctx_t *t, int *rounds_done) {
  *rounds_done = 0; int cleared = get_setting_int(t->task_id, "cleared_round"), finish_at = get_setting_int(t->task_id, "finish_at");
  for (int r = 1;; r++) {
    if (cancel_is(&t->cancel)) return -1;
    if (active_models(t) < 2) break;
    task_set_stage(t, "discussion", r); round_upsert(t->task_id, r, "running", NULL);
    cJSON *ev = cJSON_CreateObject(); cJSON_AddNumberToObject(ev, "round_no", r); cJSON_AddStringToObject(ev, "status", "running"); event_publish(t->task_id, t->conv_id, "round", ev);
    dr_t x; memset(&x, 0, sizeof x); x.t = t; x.round = r; sched_parallel(t->n_models, worker, &x);
    int ok = 0, conv = 0, simn = 0; double simsum = 0;
    for (int i = 0; i < t->n_models; i++) {
      if (x.rc[i] != 0) continue;
      ok++;
      cJSON *f = json_extract_parse(x.out[i].text); if (converged_footer(f)) conv++; cJSON_Delete(f);
      if (r >= 2) { char *prev = position_text(t, i, r - 1), *cur = json_strip_trailing(x.out[i].text); simsum += text_similarity(prev, cur); simn++; free(prev); free(cur); }
      run_out_free(&x.out[i]);
    }
    if (cancel_is(&t->cancel)) return -1;
    double mean = simn ? simsum / simn : 0; int stagnant = simn > 0 && mean >= 0.85;
    cJSON *sum = cJSON_CreateObject(); cJSON_AddNumberToObject(sum, "responded", ok); cJSON_AddNumberToObject(sum, "converged", conv);
    cJSON_AddNumberToObject(sum, "of", active_models(t)); cJSON_AddNumberToObject(sum, "mean_similarity", mean); cJSON_AddBoolToObject(sum, "stagnant", stagnant);
    char *sj = json_dump(sum); round_upsert(t->task_id, r, "completed", sj); free(sj);
    cJSON *ev2 = cJSON_Duplicate(sum, 1); cJSON_AddNumberToObject(ev2, "round_no", r); cJSON_AddStringToObject(ev2, "status", "completed"); event_publish(t->task_id, t->conv_id, "round", ev2);
    if (stagnant) { cJSON *w = cJSON_CreateObject(); cJSON_AddNumberToObject(w, "round_no", r); cJSON_AddNumberToObject(w, "mean_similarity", mean); event_publish(t->task_id, t->conv_id, "stagnation_warning", w); }
    cJSON_Delete(sum);
    *rounds_done = r;
    if (ok == 0) { LOGW(LOG_ENGINE, "task %s: no model answered round %d", t->task_id, r); break; }
    if (conv >= ok && ok == active_models(t)) break;
    if (finish_at && r >= finish_at) break;
    if (t->hard_ceiling > 0 && r >= t->hard_ceiling) { cJSON *cp = cJSON_CreateObject(); cJSON_AddNumberToObject(cp, "round_no", r); event_publish(t->task_id, t->conv_id, "round_cap_reached", cp); break; }
    if (t->soft_limit > 0 && r % t->soft_limit == 0 && r > cleared) {
      int d = task_wait_decision(t, r, "soft round limit reached; the models still disagree");
      if (d == 0) return -1;
      if (d == 2) { set_setting_int(t->task_id, "finish_at", r); break; }
      set_setting_int(t->task_id, "cleared_round", r); cleared = r;
    }
  }
  if (active_models(t) == 1) {
    cJSON *note = cJSON_CreateObject();
    cJSON_AddStringToObject(note, "message", "discussion was skipped or ended after a model was stopped by the user; one model remained");
    event_publish(t->task_id, t->conv_id, "note", note);
  }
  return 0;
}
