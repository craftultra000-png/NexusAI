#include "permissions/policy_engine.h"
#include "app/app_config.h"
#include "common/string_utils.h"
#include "observability/logger.h"
#include "protocol/json_codec.h"
#include "security/path_guard.h"
#include "storage/repository.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static cJSON *g_pol = NULL;
static int g_max_out = 20000, g_max_file = 2000000, g_max_proc = 120;
static policy_decision_t g_edit_decision = POL_ASK, g_delete_decision = POL_ASK;

static policy_decision_t level_of(const char *s, policy_decision_t def) {
  if (!s) return def;
  if (!strcmp(s, "allow")) return POL_ALLOW;
  if (!strcmp(s, "deny")) return POL_DENY;
  if (!strcmp(s, "ask")) return POL_ASK;
  return def;
}

int policy_load(void) {
  char *txt = app_config_read_file("policies/tools-policy"); cJSON *j = txt ? cJSON_Parse(txt) : NULL; free(txt);
  if (!j) { LOGW(LOG_SECURITY, "tools policy missing or invalid; using restrictive defaults"); j = cJSON_CreateObject(); }
  if (g_pol) cJSON_Delete(g_pol);
  g_pol = j;
  g_max_out = json_int(j, "max_output_bytes", 20000); g_max_file = json_int(j, "max_file_bytes", 2000000); g_max_proc = json_int(j, "max_process_seconds", 120);
  const char *pats[32]; int n = 0; cJSON *d;
  cJSON_ArrayForEach(d, cJSON_GetObjectItemCaseSensitive(j, "denied_paths")) if (cJSON_IsString(d) && n < 32) pats[n++] = d->valuestring;
  if (n == 0) { pats[n++] = "*.key"; pats[n++] = "secrets"; pats[n++] = "*.sqlite"; pats[n++] = "session.token"; pats[n++] = ".env"; }
  path_guard_set_denied(pats, n);
  char *edit = setting_get("approval.edit", "ask");
  char *del = setting_get("approval.delete", "ask");
  g_edit_decision = level_of(edit, POL_ASK); g_delete_decision = level_of(del, POL_ASK);
  free(edit); free(del);
  return 0;
}
void policy_set_user_approval_level(const char *key, const char *value) {
  policy_decision_t d = level_of(value, POL_ASK);
  if (!strcmp(key, "approval.edit")) g_edit_decision = d;
  else if (!strcmp(key, "approval.delete")) g_delete_decision = d;
}
int policy_max_output(void) { return g_max_out; }
int policy_max_file(void) { return g_max_file; }
int policy_max_process_seconds(void) { return g_max_proc; }

policy_decision_t policy_decide(const op_info_t *op, char *reason, size_t n) {
  policy_decision_t d = POL_ALLOW;
  if (op->cls == OP_WRITE_OVERWRITE) d = g_edit_decision;
  else if (op->cls == OP_DELETE) d = g_delete_decision;
  else if (op->cls == OP_EXTERNAL_SEND && !strcmp(op->tool, "browser_open")) d = POL_ASK;
  snprintf(reason, n, "policy: class=%s -> %s", op_class_name(op->cls), d == POL_ALLOW ? "allow" : d == POL_ASK ? "ask" : "deny");
  return d;
}
int policy_exec_allowed(const char *exe) {
  cJSON *a; cJSON_ArrayForEach(a, cJSON_GetObjectItemCaseSensitive(g_pol, "allowed_executables")) if (cJSON_IsString(a) && !strcmp(a->valuestring, exe)) return 1;
  return 0;
}
char **policy_named_command(const char *group, const char *name) {
  cJSON *arr = cJSON_GetObjectItemCaseSensitive(json_obj(json_obj(g_pol, "named_commands"), group), name);
  if (!cJSON_IsArray(arr)) return NULL;
  int n = cJSON_GetArraySize(arr); char **v = calloc((size_t)n + 1, sizeof *v); int i = 0; cJSON *x;
  cJSON_ArrayForEach(x, arr) if (cJSON_IsString(x)) v[i++] = str_dup(x->valuestring);
  return v;
}
void policy_free_argv(char **v) { if (!v) return; for (char **p = v; *p; p++) free(*p); free(v); }
