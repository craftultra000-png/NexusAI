#include "collaboration/collab.h"
#include "common/memory.h"
#include "common/string_utils.h"
#include "common/time_utils.h"
#include "core/event_bus.h"
#include "observability/logger.h"
#include "protocol/json_codec.h"
#include "providers/provider.h"
#include "storage/repository.h"
#include "tools/tool.h"
#include <stdlib.h>
#include <string.h>

void run_out_free(run_out_t *o) { free(o->text); o->text = NULL; }
int active_models(const task_ctx_t *t) { int n = 0; for (int i = 0; i < t->n_models; i++) if (task_model_active(&t->models[i])) n++; return n; }
static cancel_t *model_cancel_token(task_ctx_t *t, const model_ref_t *m) {
  for (int i = 0; i < t->n_models; i++) if (!strcmp(t->models[i].ref, m->ref)) return &t->model_cancel[i];
  return &t->cancel;
}

typedef struct { task_ctx_t *t; const model_ref_t *m; } wait_ctx_t;
static void on_wait(void *p, const char *kind, int wait_ms, const char *prov) {
  wait_ctx_t *w = p; cJSON *e = cJSON_CreateObject(); cJSON_AddStringToObject(e, "model_ref", w->m->ref); cJSON_AddStringToObject(e, "provider", prov);
  cJSON_AddStringToObject(e, "kind", kind); cJSON_AddNumberToObject(e, "wait_ms", wait_ms); event_publish(w->t->task_id, w->t->conv_id, "provider_wait", e);
}
typedef struct { pmsg_t *v; int n, cap; } mlist_t;
static void mpush(mlist_t *l, const char *role, char *text) {
  if (l->n == l->cap) { l->cap = l->cap ? l->cap * 2 : 8; l->v = xrealloc(l->v, (size_t)l->cap * sizeof *l->v); }
  l->v[l->n].role = role; l->v[l->n].text = text; l->n++;
}
static void mfree(mlist_t *l) { for (int i = 0; i < l->n; i++) free((char *)l->v[i].text); free(l->v); l->v = NULL; l->n = l->cap = 0; }

static void emit_run(task_ctx_t *t, const model_ref_t *m, const run_spec_t *s, const char *run_id, const char *status, const run_out_t *o, int reused) {
  cJSON *p = cJSON_CreateObject();
  cJSON_AddStringToObject(p, "run_id", run_id); cJSON_AddStringToObject(p, "model_ref", m->ref); cJSON_AddStringToObject(p, "display", m->display);
  cJSON_AddStringToObject(p, "stage", s->stage); cJSON_AddNumberToObject(p, "round", s->round); cJSON_AddStringToObject(p, "status", status);
  if (reused) cJSON_AddBoolToObject(p, "reused", 1);
  if (o) { cJSON_AddNumberToObject(p, "prompt_tokens", (double)o->ptok); cJSON_AddNumberToObject(p, "completion_tokens", (double)o->ctok); if (o->error[0]) cJSON_AddStringToObject(p, "error", o->error); }
  event_publish(t->task_id, t->conv_id, "model_run", p);
}
/* one generate call, or an agent loop when tools are enabled */
static int generate(task_ctx_t *t, const model_ref_t *m, const run_spec_t *s, const char *run_id, run_out_t *out) {
  cancel_t *cancel = model_cancel_token(t, m);
  char *tools_doc = s->use_tools ? tools_prompt_text(s->read_only_tools, !t->isolated, t->bash_enabled, t->isolated) : NULL;
  char *sys = tools_doc ? str_fmt("%s\n\n%s", s->system ? s->system : "", tools_doc) : str_dup(s->system ? s->system : "");
  free(tools_doc);
  mlist_t l = {0}; if (*sys) mpush(&l, "system", str_dup(sys)); mpush(&l, "user", str_dup(s->user)); free(sys);
  int steps = s->use_tools ? t->max_tool_steps : 1, rc = -1; char *final = NULL;
  tool_ctx_t tc = { .task_id = t->task_id, .conv_id = t->conv_id, .run_id = run_id, .requester = m->ref,
    .path_root = t->path_root, .environment = t->environment, .isolated = t->isolated, .bash_enabled = t->bash_enabled, .cancel = cancel };
  wait_ctx_t wc = {t, m};
  for (int step = 0; step < steps; step++) {
    preq_t rq = {m->model, l.v, l.n, -1.0, 0, s->json_mode, cancel, on_wait, &wc}; presp_t rs;
    if (provider_generate(m->provider, &rq, &rs) != 0) { str_copy(out->error, sizeof out->error, rs.error); out->ptok += rs.prompt_tokens; out->ctok += rs.completion_tokens; presp_free(&rs); goto done; }
    out->ptok += rs.prompt_tokens; out->ctok += rs.completion_tokens; char *text = rs.text; rs.text = NULL;
    char name[48]; cJSON *args = NULL; int tr = s->use_tools ? tool_extract_request(text, name, sizeof name, &args) : 0;
    if (tr == 0) { final = text; rc = 0; goto done; }
    mpush(&l, "assistant", text);
    if (tr < 0) { mpush(&l, "user", str_dup("Your tool block was malformed. Reply with one valid ```tool block containing JSON {\"name\":...,\"args\":{...}}, or answer normally.")); continue; }
    tool_result_t res; const tool_def_t *td = tool_find(name);
    if (s->read_only_tools && td && !td->read_only) { memset(&res, 0, sizeof res); snprintf(res.error, sizeof res.error, "tool not allowed in this stage (read-only)"); }
    else tool_dispatch(&tc, name, args, &res);
    if (res.ok) mpush(&l, "user", str_fmt("TOOL RESULT (%s): OK\n%s", name, res.output ? res.output : ""));
    else mpush(&l, "user", str_fmt("TOOL RESULT (%s): ERROR\n%s\nREQUIRED ARGUMENTS: %s\nFix the exact argument names and retry the tool. Do not answer as if the tool succeeded.",
                                     name, res.error, td ? td->params : "see the tool definition"));
    tool_result_free(&res); cJSON_Delete(args);
    if (cancel_is(cancel)) {
      str_copy(out->error, sizeof out->error, cancel_requested(&t->cancel) || global_stop_is() ? "cancelled" : "stopped_by_user");
      goto done;
    }
    if (step == steps - 1) { final = str_fmt("%s\n\n[stopped: tool step limit reached]", l.v[l.n - 2].text); rc = 0; }
  }
done:
  mfree(&l); out->text = final; return rc;
}
int run_model(task_ctx_t *t, const model_ref_t *m, const run_spec_t *s, run_out_t *out) {
  memset(out, 0, sizeof *out);
  cancel_t *cancel = model_cancel_token(t, m);
  if (cancel_is(cancel)) { str_copy(out->error, sizeof out->error, cancel_requested(&t->cancel) || global_stop_is() ? "cancelled" : "stopped_by_user"); return -1; }
  cJSON *prev = run_find_completed(t->task_id, m->ref, s->stage, s->round);
  if (prev) {
    out->text = str_dup(json_str(prev, "response", "")); str_copy(out->run_id, ID_LEN, json_str(prev, "id", "")); out->ok = 1; out->reused = 1; cJSON_Delete(prev);
    emit_run(t, m, s, out->run_id, "completed", out, 1); return 0;
  }
  cJSON *rq = cJSON_CreateObject(); cJSON_AddStringToObject(rq, "system", s->system ? s->system : ""); cJSON_AddStringToObject(rq, "user", s->user);
  char *rj = json_dump(rq); cJSON_Delete(rq);
  run_create(t->task_id, m->ref, m->provider, m->model, s->stage, s->round, rj, out->run_id); free(rj);
  if (t->n_sources > 0) { cJSON *src = sources_list(t->task_id), *x; cJSON_ArrayForEach(x, src) run_source_link(out->run_id, json_str(x, "id", "")); cJSON_Delete(src); }
  emit_run(t, m, s, out->run_id, "started", NULL, 0);
  int rc = generate(t, m, s, out->run_id, out);
  if (rc != 0 || !out->text) {
    if (!out->error[0]) str_copy(out->error, sizeof out->error, "no response");
    const int cancelled = cancel_is(cancel);
    if (cancelled) str_copy(out->error, sizeof out->error, cancel_requested(&t->cancel) || global_stop_is() ? "cancelled" : "stopped_by_user");
    const char *status = cancelled ? "cancelled" : "failed";
    run_finish(out->run_id, status, NULL, out->error, out->ptok, out->ctok, NULL);
    emit_run(t, m, s, out->run_id, status, out, 0); return -1;
  }
  cJSON *meta = json_extract_parse(out->text); if (!meta) meta = cJSON_CreateObject();
  if (t->n_sources > 0) cJSON_AddBoolToObject(meta, "has_citations", strstr(out->text, "[S") != NULL);
  char *mj = json_dump(meta); cJSON_Delete(meta);
  run_finish(out->run_id, "completed", out->text, NULL, out->ptok, out->ctok, mj); free(mj);
  out->ok = 1; emit_run(t, m, s, out->run_id, "completed", out, 0); return 0;
}
