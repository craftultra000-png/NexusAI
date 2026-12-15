#include "protocol/request_validator.h"
#include "common/string_utils.h"
#include "protocol/json_codec.h"
#include <ctype.h>
#include <string.h>

int validate_name(const char *s, size_t max) {
  if (!s || !*s || strlen(s) > max) return 0;
  for (; *s; s++) if (!(islower((unsigned char)*s) || isdigit((unsigned char)*s) || *s == '_' || *s == '-')) return 0;
  return 1;
}
int validate_model_name(const char *s) {
  if (!s || !*s || strlen(s) > 96) return 0;
  for (; *s; s++) if (!(isalnum((unsigned char)*s) || strchr("._:/@+-", *s))) return 0;
  return 1;
}
int split_model_ref(const char *ref, char *prov, size_t pn, char *model, size_t mn) {
  if (!ref) return -1;
  const char *sl = strchr(ref, '/'); if (!sl || sl == ref || !sl[1]) return -1;
  size_t l = (size_t)(sl - ref); if (l >= pn) return -1;
  memcpy(prov, ref, l); prov[l] = 0; str_copy(model, mn, sl + 1);
  return validate_name(prov, 32) && validate_model_name(model) ? 0 : -1;
}
static int fail(char *err, size_t n, const char *m) { str_copy(err, n, m); return -1; }
int validate_task_stop(const cJSON *body, char *scope, size_t scope_n, char *model_ref, size_t ref_n, char *err, size_t err_n) {
  if (body && !cJSON_IsObject(body)) return fail(err, err_n, "body must be a JSON object");
  const char *s = json_str(body, "scope", "all");
  if (strcmp(s, "all") && strcmp(s, "model")) return fail(err, err_n, "scope must be all or model");
  str_copy(scope, scope_n, s); model_ref[0] = 0;
  if (!strcmp(s, "model")) {
    const char *ref = json_str(body, "model_ref", NULL); char provider[32], model[64];
    if (!ref || strlen(ref) >= ref_n || split_model_ref(ref, provider, sizeof provider, model, sizeof model) != 0)
      return fail(err, err_n, "model_ref must be provider/model");
    str_copy(model_ref, ref_n, ref);
  }
  return 0;
}
int validate_send_message(const cJSON *b, int max_models, char *err, size_t n) {
  if (!cJSON_IsObject(b)) return fail(err, n, "body must be a JSON object");
  const char *content = json_str(b, "content", NULL);
  if (!content || !*content) return fail(err, n, "content is required");
  if (strlen(content) > 200000) return fail(err, n, "content is too long");
  const char *cid = json_str(b, "conversation_id", NULL);
  if (cid && !(strlen(cid) < 40 && *cid)) return fail(err, n, "invalid conversation_id");
  cJSON *models = cJSON_GetObjectItemCaseSensitive(b, "models");
  if (!cJSON_IsArray(models) || cJSON_GetArraySize(models) < 1) return fail(err, n, "select at least one model");
  if (cJSON_GetArraySize(models) > max_models) return fail(err, n, "too many models selected");
  cJSON *m;
  cJSON_ArrayForEach(m, models) {
    if (!validate_name(json_str(m, "provider", NULL), 32) || !validate_model_name(json_str(m, "model", NULL))) return fail(err, n, "invalid model entry");
  }
  const char *mode = json_str(b, "mode", "auto");
  if (strcmp(mode, "auto") && strcmp(mode, "coding") && strcmp(mode, "analysis")) return fail(err, n, "invalid mode");
  cJSON *o = json_obj(b, "options");
  if (o) {
    const char *r = json_str(o, "research", "auto");
    if (strcmp(r, "auto") && strcmp(r, "on") && strcmp(r, "off")) return fail(err, n, "invalid research option");
    const char *environment = json_str(o, "environment", "workspace");
    if (strcmp(environment, "termux") && strcmp(environment, "workspace")) return fail(err, n, "invalid environment option");
    if (json_bool(o, "bash", 0) && !json_bool(o, "tools", 0)) return fail(err, n, "Bash requires tools to be enabled");
    if (json_bool(o, "bash", 0) && strcmp(environment, "termux")) return fail(err, n, "Bash is unavailable in workspace isolation mode");
    int sl = json_int(o, "soft_round_limit", 3); if (sl < 1 || sl > 50) return fail(err, n, "invalid soft_round_limit");
    int mr = json_int(o, "max_rounds", 0); if (mr < 0 || mr > 50) return fail(err, n, "invalid max_rounds");
  }
  return 0;
}
