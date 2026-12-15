#include "providers/openai_compat.h"
#include "common/string_utils.h"
#include "providers/http_client.h"
#include <stdlib.h>
#include <string.h>

static void fill_error(presp_t *r, const http_resp_t *h) {
  if (h->status == 0) { r->err = h->err; snprintf(r->error, sizeof r->error, "%s", h->curl_err); return; }
  r->err = http_status_to_err(h->status); r->http_status = h->status;
  char m[400]; http_error_message(h->body, m, sizeof m);
  snprintf(r->error, sizeof r->error, "HTTP %ld: %s", h->status, m);
}
static int build_headers(const provider_cfg_t *cfg, const char *key, char *auth, size_t an, const char **hdr, int max) {
  snprintf(auth, an, "Authorization: Bearer %s", key);
  int n = 0; hdr[n++] = "Content-Type: application/json"; hdr[n++] = auth;
  for (int i = 0; i < cfg->n_extra && n < max; i++) hdr[n++] = cfg->extra_headers[i];
  return n;
}
int openai_generate(const provider_cfg_t *cfg, const char *key, const preq_t *rq, presp_t *rs) {
  cJSON *body = cJSON_CreateObject(); cJSON_AddStringToObject(body, "model", rq->model);
  cJSON *msgs = cJSON_AddArrayToObject(body, "messages");
  for (int i = 0; i < rq->n_msgs; i++) {
    cJSON *m = cJSON_CreateObject(); cJSON_AddStringToObject(m, "role", rq->msgs[i].role); cJSON_AddStringToObject(m, "content", rq->msgs[i].text);
    cJSON_AddItemToArray(msgs, m);
  }
  if (rq->temperature >= 0) cJSON_AddNumberToObject(body, "temperature", rq->temperature);
  if (rq->max_tokens > 0) cJSON_AddNumberToObject(body, "max_tokens", rq->max_tokens);
  if (rq->json_mode) { cJSON *rf = cJSON_AddObjectToObject(body, "response_format"); cJSON_AddStringToObject(rf, "type", "json_object"); }
  char *bs = cJSON_PrintUnformatted(body); cJSON_Delete(body);
  char *url = str_fmt("%s/chat/completions", cfg->base_url);
  char auth[700]; const char *hdr[8]; int nh = build_headers(cfg, key, auth, sizeof auth, hdr, 8);
  http_req_t hq = {"POST", url, hdr, nh, bs, strlen(bs), cfg->timeout_s, 15, 0, 0, rq->cancel, 0};
  http_resp_t h; int rc = http_perform(&hq, &h); free(url); cJSON_free(bs);
  if (rc != 0 || h.status != 200) { fill_error(rs, &h); http_resp_free(&h); return -1; }
  cJSON *j = cJSON_Parse(h.body); http_resp_free(&h);
  if (!j) { rs->err = E_PROVIDER; snprintf(rs->error, sizeof rs->error, "invalid JSON from provider"); return -1; }
  cJSON *ch = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(j, "choices"), 0);
  cJSON *c = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(ch, "message"), "content");
  sb_t out; sb_init(&out);
  if (cJSON_IsString(c)) sb_append(&out, c->valuestring);
  else if (cJSON_IsArray(c)) { cJSON *p; cJSON_ArrayForEach(p, c) { cJSON *t = cJSON_GetObjectItemCaseSensitive(p, "text"); if (cJSON_IsString(t)) sb_append(&out, t->valuestring); } }
  cJSON *u = cJSON_GetObjectItemCaseSensitive(j, "usage");
  if (u) {
    cJSON *a = cJSON_GetObjectItemCaseSensitive(u, "prompt_tokens"), *b = cJSON_GetObjectItemCaseSensitive(u, "completion_tokens");
    rs->prompt_tokens = cJSON_IsNumber(a) ? (int64_t)a->valuedouble : 0; rs->completion_tokens = cJSON_IsNumber(b) ? (int64_t)b->valuedouble : 0;
  }
  if (!out.n) { rs->err = E_PROVIDER; snprintf(rs->error, sizeof rs->error, "empty response"); sb_free(&out); cJSON_Delete(j); return -1; }
  rs->text = sb_take(&out); rs->ok = 1; cJSON_Delete(j); return 0;
}
int openai_discover(const provider_cfg_t *cfg, const char *key, cJSON **out, char *err, size_t en) {
  char *url = str_fmt("%s/models", cfg->base_url);
  char auth[700]; const char *hdr[8]; int nh = build_headers(cfg, key, auth, sizeof auth, hdr, 8);
  http_req_t hq = {"GET", url, hdr, nh, NULL, 0, cfg->timeout_s, 15, 0, 0, NULL, 0};
  http_resp_t h; int rc = http_perform(&hq, &h); free(url);
  if (rc != 0 || h.status != 200) { snprintf(err, en, "%s", rc != 0 ? h.curl_err : "request failed"); http_resp_free(&h); return -1; }
  cJSON *j = cJSON_Parse(h.body); http_resp_free(&h);
  cJSON *arr = cJSON_CreateArray(), *m;
  cJSON_ArrayForEach(m, cJSON_GetObjectItemCaseSensitive(j, "data")) {
    cJSON *id = cJSON_GetObjectItemCaseSensitive(m, "id"); if (!cJSON_IsString(id)) continue;
    if (strstr(id->valuestring, "whisper") || strstr(id->valuestring, "tts") || strstr(id->valuestring, "embed") || strstr(id->valuestring, "guard")) continue;
    cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "model", id->valuestring);
    cJSON *nm = cJSON_GetObjectItemCaseSensitive(m, "name"); cJSON_AddStringToObject(o, "display", cJSON_IsString(nm) ? nm->valuestring : id->valuestring);
    cJSON_AddItemToArray(arr, o);
  }
  cJSON_Delete(j); *out = arr; return 0;
}
const adapter_t ADAPTER_OPENAI = {"openai", openai_generate, openai_discover};
