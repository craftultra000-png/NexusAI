#include "server/http_types.h"
#include "common/string_utils.h"
#include "common/time_utils.h"
#include "protocol/json_codec.h"
#include "protocol/request_validator.h"
#include "providers/provider.h"
#include "security/secret_store.h"
#include "storage/repository.h"
#include <stdlib.h>
#include <string.h>

H(h_providers) { (void)rq; (void)params; cJSON *o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "providers", provider_list_json()); resp_json(rs, 200, o); return 0; }
H(h_provider_key_put) {
  cJSON *b = body_json(rq); const char *k = json_str(b, "key", NULL);
  if (!provider_find(params[0])) { cJSON_Delete(b); resp_error(rs, 404, "not_found", "unknown provider"); return 0; }
  if (!k || secret_set(params[0], k) != 0) { cJSON_Delete(b); resp_error(rs, 400, "invalid", "the key must be 8-512 characters without spaces"); return 0; }
  cJSON_Delete(b); cJSON *o = cJSON_CreateObject(); cJSON_AddBoolToObject(o, "key_present", 1); resp_json(rs, 200, o); return 0;   /* the key is never echoed */
}
H(h_provider_key_delete) {
  (void)rq; if (!provider_find(params[0])) { resp_error(rs, 404, "not_found", "unknown provider"); return 0; }
  secret_delete(params[0]); cJSON *o = cJSON_CreateObject(); cJSON_AddBoolToObject(o, "key_present", provider_has_key(params[0])); resp_json(rs, 200, o); return 0;
}
H(h_provider_discover) {
  (void)rq; cJSON *models = NULL; char err[300] = "";
  if (provider_discover(params[0], &models, err, sizeof err) != 0) { resp_error(rs, 400, "discover_failed", err); return 0; }
  cJSON *o = cJSON_CreateObject(); cJSON_AddItemToObject(o, "models", models); resp_json(rs, 200, o); return 0;
}
static int need_model(cJSON *b, const char **p, const char **m, http_response_t *rs) {
  *p = json_str(b, "provider", NULL); *m = json_str(b, "model", NULL);
  if (!*p || !*m || !validate_name(*p, 32) || !validate_model_name(*m)) { resp_error(rs, 400, "invalid", "provider and model are required"); return -1; }
  if (!provider_find(*p)) { resp_error(rs, 404, "not_found", "unknown provider"); return -1; }
  return 0;
}
H(h_model_add) {
  (void)params; cJSON *b = body_json(rq); const char *p, *m; if (need_model(b, &p, &m, rs) != 0) { cJSON_Delete(b); return 0; }
  model_upsert(p, m, json_str(b, "display", m), NULL); cJSON_Delete(b); resp_ok(rs); return 0;
}
H(h_model_update) {
  (void)params; cJSON *b = body_json(rq); const char *p, *m; if (need_model(b, &p, &m, rs) != 0) { cJSON_Delete(b); return 0; }
  model_set_enabled(p, m, json_bool(b, "enabled", 1)); cJSON_Delete(b); resp_ok(rs); return 0;
}
H(h_model_delete) {
  (void)params; cJSON *b = body_json(rq); const char *p, *m; if (need_model(b, &p, &m, rs) != 0) { cJSON_Delete(b); return 0; }
  model_delete(p, m); cJSON_Delete(b); resp_ok(rs); return 0;
}
H(h_model_test) {
  (void)params; cJSON *b = body_json(rq); const char *p, *m; if (need_model(b, &p, &m, rs) != 0) { cJSON_Delete(b); return 0; }
  pmsg_t msg = {"user", "Reply with the single word OK."}; preq_t rq2 = {m, &msg, 1, 0.0, 16, 0, NULL, NULL, NULL}; presp_t r;
  int rc = provider_generate(p, &rq2, &r); cJSON *o = cJSON_CreateObject(); cJSON_AddBoolToObject(o, "ok", rc == 0); cJSON_AddNumberToObject(o, "latency_ms", (double)r.latency_ms);
  if (rc == 0) cJSON_AddStringToObject(o, "reply", r.text); else cJSON_AddStringToObject(o, "error", r.error);
  presp_free(&r); cJSON_Delete(b); resp_json(rs, 200, o); return 0;
}
