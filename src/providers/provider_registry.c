#include "providers/provider.h"
#include "common/string_utils.h"
#include "common/time_utils.h"
#include "providers/http_client.h"
#include "app/app_config.h"
#include "observability/logger.h"
#include "observability/metrics.h"
#include "protocol/json_codec.h"
#include "security/secret_store.h"
#include "storage/repository.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_PROVIDERS 32
static provider_cfg_t g_p[MAX_PROVIDERS];
static int g_np = 0;

void presp_free(presp_t *r) { free(r->text); r->text = NULL; }
static const adapter_t *adapter_for(const char *type) {
  const adapter_t *all[] = {&ADAPTER_GEMINI, &ADAPTER_OPENAI, &ADAPTER_GROQ, &ADAPTER_OPENROUTER};
  for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) if (strcmp(all[i]->type, type) == 0) return all[i];
  return NULL;
}
int provider_count(void) { return g_np; }
provider_cfg_t *provider_at(int i) { return (i >= 0 && i < g_np) ? &g_p[i] : NULL; }
provider_cfg_t *provider_find(const char *name) {
  for (int i = 0; i < g_np; i++) if (name && strcmp(g_p[i].name, name) == 0) return &g_p[i];
  return NULL;
}
int provider_tpm(const char *name) { provider_cfg_t *c = provider_find(name); return c ? c->tpm : 0; }
int provider_has_key(const char *name) { provider_cfg_t *c = provider_find(name); return c && secret_present(c->name, c->key_env); }

int provider_registry_load(void) {
  char *txt = app_config_read_file("providers"); if (!txt) { LOGE(LOG_ENGINE, "providers config not found"); return -1; }
  cJSON *j = cJSON_Parse(txt); free(txt); if (!j) { LOGE(LOG_ENGINE, "providers config is invalid JSON"); return -1; }
  cJSON *p;
  cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(j, "providers")) {
    if (g_np >= MAX_PROVIDERS) break;
    const char *name = json_str(p, "name", NULL), *type = json_str(p, "type", NULL);
    if (!name || !type || !adapter_for(type)) { LOGW(LOG_ENGINE, "skipping provider with unknown type: %s", name ? name : "?"); continue; }
    provider_cfg_t *c = &g_p[g_np]; memset(c, 0, sizeof *c);
    str_copy(c->name, sizeof c->name, name); str_copy(c->type, sizeof c->type, type);
    str_copy(c->base_url, sizeof c->base_url, json_str(p, "base_url", ""));
    str_copy(c->key_env, sizeof c->key_env, json_str(p, "key_env", ""));
    c->max_concurrency = json_int(p, "max_concurrency", 2); if (c->max_concurrency < 1) c->max_concurrency = 1;
    c->rpm = json_int(p, "rpm", 0); c->tpm = json_int(p, "tpm", 0); if (c->rpm < 0) c->rpm = 0; if (c->tpm < 0) c->tpm = 0;
    c->min_interval_ms = json_int(p, "min_interval_ms", 0); c->timeout_s = json_int(p, "timeout_s", 90); c->retries = json_int(p, "retries", 2);
    c->enabled = json_bool(p, "enabled", 1);
    str_copy(c->label, sizeof c->label, json_str(p, "label", c->name)); str_copy(c->note, sizeof c->note, json_str(p, "note", ""));
    const char *lg = json_str(p, "logo", ""), *tr = json_str(p, "tier", ""); int lg_ok = *lg != 0;
    for (const char *q = lg; *q; q++) if (!(((*q >= 'a') && (*q <= 'z')) || ((*q >= '0') && (*q <= '9')) || *q == '-' || *q == '_')) lg_ok = 0;
    if (lg_ok) str_copy(c->logo, sizeof c->logo, lg);
    if (!strcmp(tr, "free") || !strcmp(tr, "trial") || !strcmp(tr, "paid")) str_copy(c->tier, sizeof c->tier, tr);
    size_t bl = strlen(c->base_url); while (bl > 0 && c->base_url[bl - 1] == '/') c->base_url[--bl] = 0;
    cJSON *eh = json_obj(p, "extra_headers"), *h;
    cJSON_ArrayForEach(h, eh) if (cJSON_IsString(h) && h->string && c->n_extra < MAX_EXTRA_HEADERS) snprintf(c->extra_headers[c->n_extra++], 200, "%s: %s", h->string, h->valuestring);
    pthread_mutex_init(&c->mu, NULL); pthread_cond_init(&c->cv, NULL);
    provider_upsert(c->name, c->type, c->base_url, "{}");
    cJSON *m; cJSON_ArrayForEach(m, cJSON_GetObjectItemCaseSensitive(p, "models")) {
      const char *id = cJSON_IsString(m) ? m->valuestring : json_str(m, "model", NULL), *disp = cJSON_IsString(m) ? m->valuestring : json_str(m, "display", NULL);
      cJSON *pr = cJSON_IsObject(m) ? json_obj(m, "price") : NULL;
      char *caps = pr ? str_fmt("{\"price_in\":%g,\"price_out\":%g}", json_num(pr, "in", 0), json_num(pr, "out", 0)) : NULL;
      if (id) model_upsert(c->name, id, disp, caps);
      free(caps);
    }
    g_np++;
  }
  cJSON_Delete(j); LOGI(LOG_ENGINE, "providers loaded: %d", g_np); return 0;
}

cJSON *provider_list_json(void) {
  cJSON *arr = cJSON_CreateArray(), *models = models_list();
  for (int i = 0; i < g_np; i++) {
    provider_cfg_t *c = &g_p[i]; cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "name", c->name); cJSON_AddStringToObject(o, "type", c->type); cJSON_AddStringToObject(o, "base_url", c->base_url);
    cJSON_AddBoolToObject(o, "enabled", c->enabled);
    cJSON_AddStringToObject(o, "label", c->label); cJSON_AddStringToObject(o, "logo", c->logo); cJSON_AddStringToObject(o, "tier", c->tier); cJSON_AddStringToObject(o, "note", c->note);
    const char *e = c->key_env[0] ? getenv(c->key_env) : NULL;
    cJSON_AddBoolToObject(o, "key_present", secret_present(c->name, c->key_env));
    cJSON_AddStringToObject(o, "key_source", e && *e ? "env" : secret_present(c->name, "") ? "file" : "none");
    cJSON_AddNumberToObject(o, "max_concurrency", c->max_concurrency);
    cJSON *ms = cJSON_AddArrayToObject(o, "models"), *m;
    cJSON_ArrayForEach(m, models) if (strcmp(json_str(m, "provider", ""), c->name) == 0) {
      cJSON *x = cJSON_CreateObject();
      cJSON_AddStringToObject(x, "model", json_str(m, "model", "")); cJSON_AddStringToObject(x, "display", json_str(m, "display_name", json_str(m, "model", "")));
      cJSON_AddBoolToObject(x, "enabled", json_int(m, "enabled", 1) != 0);
      cJSON *caps = json_parse(json_str(m, "capabilities", NULL));
      if (caps && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(caps, "price_in"))) { cJSON_AddNumberToObject(x, "price_in", json_num(caps, "price_in", 0)); cJSON_AddNumberToObject(x, "price_out", json_num(caps, "price_out", 0)); }
      cJSON_Delete(caps); cJSON_AddItemToArray(ms, x);
    }
    cJSON_AddItemToArray(arr, o);
  }
  cJSON_Delete(models); return arr;
}

/* Admission control: concurrency, min interval, and the sliding 60 s window for the vendor's requests/tokens-per-minute limits.
   0 = admitted; -1 = cancelled / waited too long; -2 = the request alone exceeds the per-minute token limit. */
static int acquire(provider_cfg_t *c, const preq_t *rq, int est, int64_t *slot, char *err, size_t en) {
  int64_t waited = 0; int notified = 0; *slot = 0;
  for (;;) {
    pthread_mutex_lock(&c->mu);
    if (cancel_is(rq->cancel)) { pthread_mutex_unlock(&c->mu); snprintf(err, en, "cancelled"); return -1; }
    if (c->tpm && est > c->tpm) { pthread_mutex_unlock(&c->mu); snprintf(err, en, "the request (~%d tokens) is larger than the provider's per-minute token limit (%d); shorten the context or pick another provider/model", est, c->tpm); return -2; }
    int64_t now = mono_ms(), wait = 0; int k = 0;
    for (int i = 0; i < c->win_n; i++) if (now - c->win_t[i] < 60000) { c->win_t[k] = c->win_t[i]; c->win_tok[k] = c->win_tok[i]; k++; }
    c->win_n = k;
    if (c->inflight >= c->max_concurrency) wait = 200;
    else {
      int used = 0; for (int i = 0; i < c->win_n; i++) used += c->win_tok[i];
      if ((c->rpm && c->win_n >= c->rpm) || (c->tpm && used + est > c->tpm)) {
        int i = 0, u = used, n = c->win_n;
        while (i < c->win_n && ((c->rpm && n >= c->rpm) || (c->tpm && u + est > c->tpm))) { u -= c->win_tok[i]; n--; i++; }
        wait = i > 0 ? c->win_t[i - 1] + 60000 - now + 50 : 200;
      } else if (c->min_interval_ms > 0 && c->last_start_ms + c->min_interval_ms > now) wait = c->last_start_ms + c->min_interval_ms - now;
    }
    if (wait <= 0) {
      c->inflight++; c->last_start_ms = now;
      if (c->win_n < 128) { c->win_t[c->win_n] = now; c->win_tok[c->win_n] = est; c->win_n++; *slot = now; }
      pthread_mutex_unlock(&c->mu); return 0;
    }
    pthread_mutex_unlock(&c->mu);
    if (wait > 1500 && !notified && rq->notify) { notified = 1; rq->notify(rq->notify_ctx, "rate_window", (int)wait, c->name); }
    int slice = wait > 250 ? 250 : (int)wait; sleep_ms(slice); waited += slice;
    if (waited > 150000) { snprintf(err, en, "waited more than 150 s for the provider's rate limit window"); return -1; }
  }
}
static void release(provider_cfg_t *c, int64_t slot, int actual_tokens) {
  pthread_mutex_lock(&c->mu); c->inflight--;
  if (slot && actual_tokens > 0) for (int i = 0; i < c->win_n; i++) if (c->win_t[i] == slot) { c->win_tok[i] = actual_tokens; break; }
  pthread_cond_signal(&c->cv); pthread_mutex_unlock(&c->mu);
}
static void backoff_sleep(int ms, cancel_t *cx) { while (ms > 0 && !cancel_is(cx)) { int s = ms > 100 ? 100 : ms; sleep_ms(s); ms -= s; } }
/* "try again in 4.2s" / "retry in 1m3.5s" / "retry after 250ms" -> milliseconds (0 when absent) */
static int retry_hint_ms(const char *msg) {
  static const char *keys[] = {"try again in ", "retry in ", "retry after ", "retry-after: "};
  for (size_t k = 0; k < sizeof keys / sizeof keys[0]; k++) {
    const char *p = strcasestr(msg, keys[k]); if (!p) continue; p += strlen(keys[k]); double total = 0; int any = 0;
    for (;;) {
      char *e; double v = strtod(p, &e); if (e == p) break; p = e;
      if (!strncmp(p, "ms", 2)) { total += v; p += 2; } else if (*p == 'h') { total += v * 3600000; p++; } else if (*p == 'm') { total += v * 60000; p++; if (*p == 'i') { while (*p && *p != ' ' && !(*p >= '0' && *p <= '9')) p++; } }
      else if (*p == 's') { total += v * 1000; p++; } else { total += v * 1000; any = 1; break; }
      any = 1;
    }
    if (any) return (int)(total > 600000 ? 600000 : total);
  }
  return 0;
}

int provider_generate(const char *name, const preq_t *rq, presp_t *rs) {
  memset(rs, 0, sizeof *rs);
  provider_cfg_t *c = provider_find(name);
  if (!c || !c->enabled) { rs->err = E_NOT_FOUND; snprintf(rs->error, sizeof rs->error, "unknown or disabled provider: %s", name ? name : "?"); return -1; }
  const adapter_t *ad = adapter_for(c->type);
  char key[600];
  if (!secret_resolve(c->name, c->key_env, key, sizeof key)) { rs->err = E_AUTH; snprintf(rs->error, sizeof rs->error, "no API key configured for provider %s", c->name); return -1; }
  size_t chars = 0; for (int i = 0; i < rq->n_msgs; i++) chars += strlen(rq->msgs[i].text);
  int est = (int)(chars / 3) + 600, extra429 = 0, max_attempts = c->retries + 1; int64_t t0 = mono_ms();
  for (int attempt = 0; attempt < max_attempts; attempt++) {
    char werr[300]; int64_t slot; int ar = acquire(c, rq, est, &slot, werr, sizeof werr);
    if (ar != 0) { presp_free(rs); rs->ok = 0; rs->err = ar == -2 ? E_INVALID : cancel_is(rq->cancel) ? E_CANCELLED : E_RATE_LIMIT; snprintf(rs->error, sizeof rs->error, "%s", werr); break; }
    presp_free(rs); rs->ok = 0; rs->error[0] = 0; rs->err = E_OK; rs->http_status = 0;
    metric_add(M_MODEL_CALLS, 1);
    ad->generate(c, key, rq, rs);
    release(c, slot, (int)(rs->prompt_tokens + rs->completion_tokens));
    rs->attempts = attempt + 1;
    if (rs->ok) { rs->http_status = 200; break; }
    metric_add(M_MODEL_ERRORS, 1);
    LOGW(LOG_PROVIDERS, "provider=%s model=%s attempt=%d failed: %s", c->name, rq->model, attempt + 1, rs->error);
    if (!http_status_retryable(rs->http_status) || cancel_is(rq->cancel)) break;
    if (attempt + 1 >= max_attempts) { if (rs->http_status == 429 && extra429 < 2) { extra429++; max_attempts++; } else break; }
    int back = 2000 * (1 << (attempt < 5 ? attempt : 5)) + (int)(mono_ms() % 400), hint = retry_hint_ms(rs->error);
    if (hint > 0) back = hint + 400;
    if (back > 90000) back = 90000;
    if (rq->notify && back > 1500) rq->notify(rq->notify_ctx, "retry_after", back, c->name);
    backoff_sleep(back, rq->cancel);
  }
  rs->latency_ms = mono_ms() - t0;
  metric_add(M_TOKENS_IN, rs->prompt_tokens); metric_add(M_TOKENS_OUT, rs->completion_tokens);
  LOGI(LOG_PROVIDERS, "provider=%s model=%s ok=%d status=%ld ms=%lld tokens=%lld/%lld attempts=%d", c->name, rq->model, rs->ok, rs->http_status,
       (long long)rs->latency_ms, (long long)rs->prompt_tokens, (long long)rs->completion_tokens, rs->attempts);
  return rs->ok ? 0 : -1;
}
int provider_discover(const char *name, cJSON **out, char *err, size_t en) {
  provider_cfg_t *c = provider_find(name); if (!c) { snprintf(err, en, "unknown provider"); return -1; }
  char key[600]; if (!secret_resolve(c->name, c->key_env, key, sizeof key)) { snprintf(err, en, "no API key configured"); return -1; }
  const adapter_t *ad = adapter_for(c->type); if (!ad || !ad->discover) { snprintf(err, en, "discovery not supported"); return -1; }
  return ad->discover(c, key, out, err, en);
}
int provider_simple(const char *provider, const char *model, const char *system, const char *user, int json_mode, cancel_t *cancel,
                    char **text_out, char *err, size_t en) {
  pmsg_t msgs[2]; int n = 0;
  if (system && *system) { msgs[n].role = "system"; msgs[n++].text = system; }
  msgs[n].role = "user"; msgs[n++].text = user;
  preq_t rq = {model, msgs, n, -1.0, 0, json_mode, cancel, NULL, NULL}; presp_t rs;
  if (provider_generate(provider, &rq, &rs) != 0) { snprintf(err, en, "%s", rs.error); presp_free(&rs); return -1; }
  *text_out = rs.text; return 0;
}
