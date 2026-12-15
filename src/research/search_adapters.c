#include "research/research.h"
#include "common/string_utils.h"
#include "protocol/json_codec.h"
#include "providers/http_client.h"
#include "security/secret_store.h"
#include "common/time_utils.h"
#include <ctype.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

static char *xstrndup_(const char *s, size_t n) { sb_t b; sb_init(&b); sb_appendn(&b, s, n); return sb_take(&b); }
static int fetch(const char *url, const char **hdr, int nh, cancel_t *c, int public_only, http_resp_t *h, char *err, size_t en) {
  http_req_t rq = {"GET", url, hdr, nh, NULL, 0, 25, 10, 0, 2 << 20, c, public_only};
  if (http_perform(&rq, h) != 0) { snprintf(err, en, "%s", h->curl_err); return -1; }
  if (h->status != 200) { snprintf(err, en, "search HTTP %ld", h->status); http_resp_free(h); return -1; }
  return 0;
}
int search_searxng(const search_cfg_t *cfg, const char *q, search_hit_t *out, int max, cancel_t *c, char *err, size_t en) {
  if (!cfg || !cfg->url[0]) { snprintf(err, en, "SearXNG URL is empty; set AIP_SEARXNG_URL or enable its adapter in research-policy.json"); return -1; }
  char base[256]; str_copy(base, sizeof base, cfg->url); size_t bl = strlen(base);
  while (bl > 0 && base[bl - 1] == '/') base[--bl] = 0;
  char *eq = url_encode(q), *url = str_fmt("%s/search?q=%s&format=json", base, eq); free(eq);
  http_resp_t h; const char *hdr[] = {"Accept: application/json"};
  if (fetch(url, hdr, 1, c, 0, &h, err, en) != 0) {
    if (strstr(err, "HTTP 403")) snprintf(err, en, "SearXNG HTTP 403 (request denied); enable JSON output in settings.yml with search.formats including json and check access rules, rate limits, and server logs");
    else if (strstr(err, "HTTP 404")) snprintf(err, en, "SearXNG HTTP 404 at /search; AIP_SEARXNG_URL must be the instance base URL, not /search");
    free(url); return -1;
  }
  free(url); cJSON *j = cJSON_Parse(h.body); http_resp_free(&h);
  if (!cJSON_IsObject(j)) { cJSON_Delete(j); snprintf(err, en, "SearXNG returned non-JSON; enable search.formats: [html, json] and check /search?format=json"); return -1; }
  cJSON *results = cJSON_GetObjectItemCaseSensitive(j, "results");
  if (!cJSON_IsArray(results)) { cJSON_Delete(j); snprintf(err, en, "SearXNG JSON has no results array; verify that this is the instance base URL and JSON format is enabled"); return -1; }
  int n = 0; cJSON *r;
  cJSON_ArrayForEach(r, results) {
    if (n >= max) break; const char *u = json_str(r, "url", NULL); if (!u) continue;
    search_hit_t *o = &out[n++]; memset(o, 0, sizeof *o);
    str_copy(o->url, sizeof o->url, u); str_copy(o->title, sizeof o->title, json_str(r, "title", u)); str_copy(o->snippet, sizeof o->snippet, json_str(r, "content", ""));
    str_copy(o->publisher, sizeof o->publisher, json_str(r, "engine", "")); str_copy(o->published, sizeof o->published, json_str(r, "publishedDate", ""));
  }
  cJSON_Delete(j); if (!n) snprintf(err, en, "SearXNG returned valid JSON but no usable results"); return n;
}
/* RustXNG intentionally exposes the SearXNG-compatible /search JSON contract. */
int search_rustxng(const search_cfg_t *cfg, const char *q, search_hit_t *out, int max, cancel_t *c, char *err, size_t en) {
  return search_searxng(cfg, q, out, max, c, err, en);
}
int search_brave(const search_cfg_t *cfg, const char *q, search_hit_t *out, int max, cancel_t *c, char *err, size_t en) {
  char key[300]; if (!secret_resolve("brave", cfg->key_env, key, sizeof key)) { snprintf(err, en, "no Brave API key"); return -1; }
  char *eq = url_encode(q), *url = str_fmt("https://api.search.brave.com/res/v1/web/search?q=%s&count=%d", eq, max); free(eq);
  char kh[400]; snprintf(kh, sizeof kh, "X-Subscription-Token: %s", key);
  const char *hdr[] = {"Accept: application/json", kh}; http_resp_t h;
  if (fetch(url, hdr, 2, c, 1, &h, err, en) != 0) { free(url); return -1; }
  free(url); cJSON *j = cJSON_Parse(h.body); http_resp_free(&h);
  int n = 0; cJSON *r;
  cJSON_ArrayForEach(r, cJSON_GetObjectItemCaseSensitive(json_obj(j, "web"), "results")) {
    if (n >= max) break; const char *u = json_str(r, "url", NULL); if (!u) continue;
    search_hit_t *o = &out[n++]; memset(o, 0, sizeof *o);
    str_copy(o->url, sizeof o->url, u); str_copy(o->title, sizeof o->title, json_str(r, "title", u)); str_copy(o->snippet, sizeof o->snippet, json_str(r, "description", ""));
    str_copy(o->publisher, sizeof o->publisher, json_str(json_obj(r, "profile"), "name", "")); str_copy(o->published, sizeof o->published, json_str(r, "age", ""));
  }
  cJSON_Delete(j); return n;
}
static void url_decode_inplace(char *s) {
  char *w = s;
  for (char *r = s; *r; r++) {
    if (*r == '%' && isxdigit((unsigned char)r[1]) && isxdigit((unsigned char)r[2])) { char h[3] = {r[1], r[2], 0}; *w++ = (char)strtol(h, NULL, 16); r += 2; }
    else if (*r == '+') *w++ = ' '; else *w++ = *r;
  }
  *w = 0;
}
int search_ddg_html(const search_cfg_t *cfg, const char *q, search_hit_t *out, int max, cancel_t *c, char *err, size_t en) {
  (void)cfg; char *eq = url_encode(q), *url = str_fmt("https://html.duckduckgo.com/html/?q=%s", eq); free(eq);
  http_resp_t h;
  const char *hdr[] = {"Accept: text/html,application/xhtml+xml", "Accept-Language: en-US,en;q=0.9,ar;q=0.8",
                       "User-Agent: Mozilla/5.0 (Linux; Android 14; Mobile) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0 Mobile Safari/537.36"};
  /* DuckDuckGo answers automated bursts with HTTP 202 (a challenge page): space calls out and retry a couple of times */
  static pthread_mutex_t gap = PTHREAD_MUTEX_INITIALIZER; static int64_t last_ms = 0; int ok = -1;
  for (int attempt = 0; attempt < 3 && ok != 0; attempt++) {
    pthread_mutex_lock(&gap); int64_t now = mono_ms(); if (last_ms && now - last_ms < 1800) sleep_ms((int)(1800 - (now - last_ms)));
    ok = fetch(url, hdr, 3, c, 1, &h, err, en); last_ms = mono_ms(); pthread_mutex_unlock(&gap);
    if (ok != 0 && strstr(err, "HTTP 202") && !cancel_is(c)) sleep_ms(2500 * (attempt + 1)); else break;
  }
  free(url);
  if (ok != 0) { if (strstr(err, "HTTP 202")) snprintf(err, en, "DuckDuckGo refused the automated request (HTTP 202); use a Brave API key or a SearXNG instance"); return -1; }
  int n = 0; const char *p = h.body;
  while (p && n < max && (p = strstr(p, "result__a")) != NULL) {
    const char *href = strstr(p, "href=\""); if (!href) break; href += 6;
    const char *hend = strchr(href, '"'); if (!hend) break;
    char link[1024]; size_t hl = (size_t)(hend - href); if (hl >= sizeof link) { p = hend; continue; } memcpy(link, href, hl); link[hl] = 0;
    char *u = strstr(link, "uddg="); char real[1024];
    if (u) { u += 5; char *amp = strchr(u, '&'); if (amp) *amp = 0; str_copy(real, sizeof real, u); url_decode_inplace(real); }
    else if (str_starts(link, "//")) snprintf(real, sizeof real, "https:%s", link); else str_copy(real, sizeof real, link);
    const char *gt = strchr(hend, '>'); const char *te = gt ? strstr(gt, "</a>") : NULL;
    search_hit_t *o = &out[n]; memset(o, 0, sizeof *o);
    if (gt && te) { char *raw = xstrndup_(gt + 1, (size_t)(te - gt - 1)); char *t = html_to_text(raw, 250); str_copy(o->title, sizeof o->title, t); free(t); free(raw); }
    str_copy(o->url, sizeof o->url, real);
    const char *sn = strstr(hend, "result__snippet"); const char *next = strstr(hend, "result__a");
    if (sn && (!next || sn < next)) {
      const char *sg = strchr(sn, '>'), *se = sg ? strstr(sg, "</a>") : NULL;
      if (sg && se) { char *raw = xstrndup_(sg + 1, (size_t)(se - sg - 1)); char *t = html_to_text(raw, 600); str_copy(o->snippet, sizeof o->snippet, t); free(t); free(raw); }
    }
    if (o->url[0] && str_starts(o->url, "http")) n++;
    p = hend;
  }
  http_resp_free(&h); if (n == 0) { snprintf(err, en, "no results parsed"); return -1; }
  return n;
}
