#include "evaluation/evaluation.h"
#include "common/string_utils.h"
#include "protocol/json_codec.h"
#include "storage/repository.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static void norm(char *dst, size_t n, const char *s) { str_copy(dst, n, s ? s : ""); char *t = str_trim(dst); memmove(dst, t, strlen(t) + 1); str_lower(dst); }
static void majority(char labels[][64], int n, char *out, size_t on) {
  int best = 0, tie = 0; out[0] = 0;
  for (int i = 0; i < n; i++) {
    if (!labels[i][0]) continue;
    int c = 0; for (int j = 0; j < n; j++) if (!strcmp(labels[i], labels[j])) c++;
    if (c > best) { best = c; str_copy(out, on, labels[i]); tie = 0; } else if (c == best && strcmp(out, labels[i])) tie = 1;
  }
  if (tie) str_copy(out, on, "tie");
}
cJSON *evaluation_comparison(const char *task_id) {
  cJSON *revs = revisions_list(task_id), *task = task_get(task_id), *r;
  cJSON *plan = task ? json_parse(json_str(task, "plan", NULL)) : NULL;
  cJSON *stopped = cJSON_GetObjectItemCaseSensitive(plan, "stopped_models");
  cJSON *out = cJSON_CreateObject(), *models = cJSON_AddArrayToObject(out, "models");
  char before[16][64], after[16][64]; int n = 0, changed = 0;
  cJSON *oc = task ? json_parse(json_str(task, "outcome", "{}")) : NULL; char outcome[64]; norm(outcome, sizeof outcome, json_str(oc, "label", ""));
  int cb = 0, ca = 0;
  cJSON_ArrayForEach(r, revs) {
    int is_stopped = 0; cJSON *stop_ref;
    cJSON_ArrayForEach(stop_ref, stopped) if (cJSON_IsString(stop_ref) && !strcmp(stop_ref->valuestring, json_str(r, "model_ref", ""))) { is_stopped = 1; break; }
    if (is_stopped) continue;
    if (n >= 16) break;
    norm(before[n], 64, json_str(r, "initial_label", "")); norm(after[n], 64, json_str(r, "revised_label", ""));
    cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "model_ref", json_str(r, "model_ref", "")); cJSON_AddStringToObject(o, "initial_label", before[n]); cJSON_AddStringToObject(o, "revised_label", after[n]);
    cJSON_AddBoolToObject(o, "changed", json_int(r, "changed", 0)); cJSON_AddNumberToObject(o, "confidence", json_num(r, "confidence", -1));
    if (json_int(r, "changed", 0)) changed++;
    if (outcome[0]) { int b = !strcmp(before[n], outcome), a = !strcmp(after[n], outcome); cJSON_AddBoolToObject(o, "initial_correct", b); cJSON_AddBoolToObject(o, "revised_correct", a); cb += b; ca += a; }
    cJSON_AddItemToArray(models, o); n++;
  }
  char mb[64], ma[64]; majority(before, n, mb, sizeof mb); majority(after, n, ma, sizeof ma);
  cJSON_AddNumberToObject(out, "model_count", n); cJSON_AddNumberToObject(out, "changed_count", changed);
  cJSON_AddStringToObject(out, "majority_before", mb); cJSON_AddStringToObject(out, "majority_after", ma);
  cJSON_AddBoolToObject(out, "has_outcome", outcome[0] != 0);
  if (outcome[0]) {
    cJSON_AddStringToObject(out, "outcome", outcome); cJSON_AddNumberToObject(out, "correct_before", cb); cJSON_AddNumberToObject(out, "correct_after", ca);
    cJSON_AddBoolToObject(out, "majority_before_correct", !strcmp(mb, outcome)); cJSON_AddBoolToObject(out, "majority_after_correct", !strcmp(ma, outcome));
    cJSON_AddStringToObject(out, "verdict", ca > cb ? "improved" : ca < cb ? "worse" : "unchanged");
  }
  cJSON_Delete(revs); cJSON_Delete(task); cJSON_Delete(plan); cJSON_Delete(oc); return out;
}
int evaluation_set_outcome(const char *task_id, const char *label, const char *note) {
  cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "label", label); if (note) cJSON_AddStringToObject(o, "note", note);
  char *j = json_dump(o); cJSON_Delete(o); int rc = task_set_outcome(task_id, j); free(j); return rc;
}
