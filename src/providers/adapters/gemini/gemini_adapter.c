#include "providers/provider.h"
#include "common/string_utils.h"
#include "providers/http_client.h"
#include <stdlib.h>
#include <string.h>

static void fill_error(presp_t *r, const http_resp_t *h) {
  if (h->curl_err[0] && h->status == 0) { r->err = h->err; snprintf(r->error, sizeof r->error, "%s", h->curl_err); return; }
  r->err = http_status_to_err(h->status); r->http_status = h->status;
  char m[400]; http_error_message(h->body, m, sizeof m);
  snprintf(r->error, sizeof r->error, "HTTP %ld: %s", h->status, m);
}
static int gemini_generate(const provider_cfg_t *cfg, const char *key, const preq_t *rq, presp_t *rs) {
  cJSON *body = cJSON_CreateObject(), *contents = cJSON_AddArrayToObject(body, "contents");
  sb_t sys; sb_init(&sys);
  for (int i = 0; i < rq->n_msgs; i++) {
    if (strcmp(rq->msgs[i].role, "system") == 0) { if (sys.n) sb_append(&sys, "\n\n"); sb_append(&sys, rq->msgs[i].text); continue; }
    cJSON *c = cJSON_CreateObject(); cJSON_AddStringToObject(c, "role", strcmp(rq->msgs[i].role, "assistant") == 0 ? "model" : "user");
    cJSON *parts = cJSON_AddArrayToObject(c, "parts"); cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "text", rq->msgs[i].text);
    cJSON_AddItemToArray(parts, p); cJSON_AddItemToArray(contents, c);
  }
  if (sys.n) {
    cJSON *si = cJSON_AddObjectToObject(body, "systemInstruction"); cJSON *parts = cJSON_AddArrayToObject(si, "parts");
    cJSON *p = cJSON_CreateObject(); cJSON_AddStringToObject(p, "text", sys.d); cJSON_AddItemToArray(parts, p);
  }
  sb_free(&sys);
  cJSON *gc = cJSON_AddObjectToObject(body, "generationConfig");
  if (rq->temperature >= 0) cJSON_AddNumberToObject(gc, "temperature", rq->temperature);
  if (rq->max_tokens > 0) cJSON_AddNumberToObject(gc, "maxOutputTokens", rq->max_tokens);
  if (rq->json_mode) cJSON_AddStringToObject(gc, "responseMimeType", "application/json");
  char *bs = cJSON_PrintUnformatted(body); cJSON_Delete(body);
  char *url = str_fmt("%s/models/%s:generateContent", cfg->base_url, rq->model);
  char kh[700]; snprintf(kh, sizeof kh, "x-goog-api-key: %s", key);
  const char *hdr[] = {"Content-Type: application/json", kh};
  http_req_t hq = {"POST", url, hdr, 2, bs, strlen(bs), cfg->timeout_s, 15, 0, 0, rq->cancel, 0};
  http_resp_t h; int rc = http_perform(&hq, &h);
  free(url); cJSON_free(bs);
  if (rc != 0 || h.status != 200) { fill_error(rs, &h); http_resp_free(&h); return -1; }
  cJSON *j = cJSON_Parse(h.body); http_resp_free(&h);
  if (!j) { rs->err = E_PROVIDER; snprintf(rs->error, sizeof rs->error, "invalid JSON from provider"); return -1; }
  sb_t out; sb_init(&out);
  cJSON *cand = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(j, "candidates"), 0);
  cJSON *parts = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(cand, "content"), "parts"), *p;
  cJSON_ArrayForEach(p, parts) {
    cJSON *t = cJSON_GetObjectItemCaseSensitive(p, "text"), *th = cJSON_GetObjectItemCaseSensitive(p, "thought");
    if (cJSON_IsString(t) && !cJSON_IsTrue(th)) sb_append(&out, t->valuestring);
  }
  cJSON *um = cJSON_GetObjectItemCaseSensitive(j, "usageMetadata");
  if (um) {
    cJSON *a = cJSON_GetObjectItemCaseSensitive(um, "promptTokenCount"), *b = cJSON_GetObjectItemCaseSensitive(um, "candidatesTokenCount"),
          *th = cJSON_GetObjectItemCaseSensitive(um, "thoughtsTokenCount");
    rs->prompt_tokens = cJSON_IsNumber(a) ? (int64_t)a->valuedouble : 0;
    rs->completion_tokens = (cJSON_IsNumber(b) ? (int64_t)b->valuedouble : 0) + (cJSON_IsNumber(th) ? (int64_t)th->valuedouble : 0);
  }
  if (!out.n) {
    cJSON *pf = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "promptFeedback"), "blockReason");
    cJSON *fr = cJSON_GetObjectItemCaseSensitive(cand, "finishReason");
    rs->err = E_PROVIDER;
    snprintf(rs->error, sizeof rs->error, "empty response (%s)", cJSON_IsString(pf) ? pf->valuestring : cJSON_IsString(fr) ? fr->valuestring : "no content");
    sb_free(&out); cJSON_Delete(j); return -1;
  }
  rs->text = sb_take(&out); rs->ok = 1; cJSON_Delete(j); return 0;
}
static int gemini_discover(const provider_cfg_t *cfg, const char *key, cJSON **out, char *err, size_t en) {
  char *url = str_fmt("%s/models?pageSize=200", cfg->base_url);
  char kh[700]; snprintf(kh, sizeof kh, "x-goog-api-key: %s", key); const char *hdr[] = {kh};
  http_req_t hq = {"GET", url, hdr, 1, NULL, 0, cfg->timeout_s, 15, 0, 0, NULL, 0};
  http_resp_t h; int rc = http_perform(&hq, &h); free(url);
  if (rc != 0 || h.status != 200) { snprintf(err, en, "%s", rc != 0 ? h.curl_err : "request failed"); http_resp_free(&h); return -1; }
  cJSON *j = cJSON_Parse(h.body); http_resp_free(&h);
  cJSON *arr = cJSON_CreateArray(), *m;
  cJSON_ArrayForEach(m, cJSON_GetObjectItemCaseSensitive(j, "models")) {
    cJSON *n = cJSON_GetObjectItemCaseSensitive(m, "name"), *meth = cJSON_GetObjectItemCaseSensitive(m, "supportedGenerationMethods"), *x; int ok = 0;
    if (!cJSON_IsString(n)) continue;
    cJSON_ArrayForEach(x, meth) if (cJSON_IsString(x) && strcmp(x->valuestring, "generateContent") == 0) ok = 1;
    const char *id = n->valuestring + (str_starts(n->valuestring, "models/") ? 7 : 0);
    if (!ok || strstr(id, "tts") || strstr(id, "image") || strstr(id, "embedding") || strstr(id, "aqa") || strstr(id, "live") || strstr(id, "audio")) continue;
    cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "model", id);
    cJSON *d = cJSON_GetObjectItemCaseSensitive(m, "displayName"); cJSON_AddStringToObject(o, "display", cJSON_IsString(d) ? d->valuestring : id);
    cJSON_AddItemToArray(arr, o);
  }
  cJSON_Delete(j); *out = arr; return 0;
}
const adapter_t ADAPTER_GEMINI = {"gemini", gemini_generate, gemini_discover};
