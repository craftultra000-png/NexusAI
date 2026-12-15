#include "collaboration/collab.h"
#include "common/string_utils.h"
#include "core/event_bus.h"
#include "observability/logger.h"
#include "protocol/json_codec.h"
#include "providers/provider.h"
#include "storage/repository.h"
#include <stdlib.h>
#include <string.h>

static const char *SYS_CHAT = "You are a helpful, accurate assistant. Reply in the same language as the user. If research sources are provided, rely on them for current facts "
                              "and cite them as [S#]; if they are missing or insufficient, say so rather than guessing recent facts.";
int chat_run(task_ctx_t *t) {
  stage_research(t);
  if (cancel_is(&t->cancel)) return -1;
  task_set_stage(t, "answer", 0);
  sb_t u; sb_init(&u);
  if (t->history && *t->history) sb_appendf(&u, "Previous conversation:\n%s\nUser's new message:\n", t->history);
  sb_append(&u, t->prompt);
  if (t->research_text && *t->research_text) sb_appendf(&u, "\n\n%s", t->research_text); else if (t->research_note[0]) sb_appendf(&u, "\n\nNOTE: %s", t->research_note);
  char *user = sb_take(&u);
  run_spec_t sp = {"chat", 0, SYS_CHAT, user, 0, t->tools_enabled, 0}; run_out_t out; int rc = -1;
  model_ref_t cand[4]; int nc = 0; cand[nc++] = t->models[0];
  if (t->fallback) {
    cJSON *all = models_list(), *m;
    cJSON_ArrayForEach(m, all) {
      if (nc >= 4) break; const char *p = json_str(m, "provider", ""), *mo = json_str(m, "model", "");
      if (!json_int(m, "enabled", 1) || !provider_has_key(p) || (!strcmp(p, t->models[0].provider) && !strcmp(mo, t->models[0].model))) continue;
      model_ref_t *c = &cand[nc++]; memset(c, 0, sizeof *c); str_copy(c->provider, sizeof c->provider, p); str_copy(c->model, sizeof c->model, mo);
      snprintf(c->ref, sizeof c->ref, "%s/%s", p, mo); str_copy(c->display, sizeof c->display, json_str(m, "display_name", mo)); c->active = 1;
    }
    cJSON_Delete(all);
  }
  model_ref_t *used = &cand[0];
  for (int i = 0; i < nc; i++) {
    rc = run_model(t, &cand[i], &sp, &out);
    if (rc == 0) {
      used = &cand[i];
      if (i > 0) { cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "from", cand[0].ref); cJSON_AddStringToObject(p, "to", cand[i].ref); event_publish(t->task_id, t->conv_id, "fallback_switch", p); }
      break;
    }
    str_copy(t->error, sizeof t->error, out.error); run_out_free(&out);
    if (cancel_is(&t->cancel)) break;
    if (i + 1 < nc) LOGW(LOG_ENGINE, "task %s: model %s failed (%s); trying fallback", t->task_id, cand[i].ref, t->error);
  }
  free(user);
  if (rc != 0) return -1;
  char mid[ID_LEN]; char *meta = str_fmt("{\"run_id\":\"%s\",\"model_ref\":\"%s\"}", out.run_id, used->ref);
  msg_add(t->conv_id, "assistant", used->display, out.text, t->task_id, meta, mid); free(meta);
  task_set_report(t->task_id, out.text);
  cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "message_id", mid); event_publish(t->task_id, t->conv_id, "report_ready", p);
  run_out_free(&out); return 0;
}
