#include "research/page_fetch.h"
#include "research/selenium_fetch.h"
#include "observability/metrics.h"
#include "providers/http_client.h"
#include "research/research.h"
#include "security/net_guard.h"
#include "common/time_utils.h"
#include "common/cancel.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define CACHE_ITEMS 24
#define CACHE_TTL_MS (5 * 60 * 1000LL)
#define CACHE_ITEM_MAX (512 * 1024)
#define CACHE_TOTAL_MAX (4 * 1024 * 1024)
#define URL_KEY_MAX 2048

typedef struct { char url[URL_KEY_MAX]; char *body; size_t len; long touched; int used_selenium; } cache_entry_t;
static cache_entry_t g_cache[CACHE_ITEMS];
static size_t g_cache_bytes;
static pthread_mutex_t g_cache_lock = PTHREAD_MUTEX_INITIALIZER;

const char *page_fetch_state_name(page_fetch_state_t state) {
  switch (state) {
    case PAGE_FETCH_OK: return "ok";
    case PAGE_FETCH_NETWORK: return "network error";
    case PAGE_FETCH_BLOCKED: return "blocked by site (HTTP 403)";
    case PAGE_FETCH_RATE_LIMITED: return "rate limited (HTTP 429)";
    case PAGE_FETCH_UNAVAILABLE: return "site unavailable (HTTP 503)";
    case PAGE_FETCH_HTTP_ERROR: return "HTTP error";
    case PAGE_FETCH_REDIRECT: return "redirect (3xx)";
    case PAGE_FETCH_CHALLENGE: return "anti-bot or JavaScript challenge page";
    case PAGE_FETCH_SHORT: return "page contains very little readable text";
    case PAGE_FETCH_TIMEOUT: return "request timed out";
    case PAGE_FETCH_CANCELLED: return "request cancelled";
    default: return "fetch failed";
  }
}

static void cache_evict(cache_entry_t *e) {
  if (e->body) { g_cache_bytes -= e->len; free(e->body); }
  memset(e, 0, sizeof *e);
}
static int cache_read(const char *url, page_fetch_result_t *r) {
  if (strlen(url) >= URL_KEY_MAX) return 0;
  int64_t now = mono_ms(); int found = 0;
  pthread_mutex_lock(&g_cache_lock);
  for (int i = 0; i < CACHE_ITEMS; i++) {
    cache_entry_t *e = &g_cache[i];
    if (e->body && now - e->touched > CACHE_TTL_MS) cache_evict(e);
    if (e->body && strcmp(e->url, url) == 0) {
      char *copy = malloc(e->len + 1);
      if (copy) { memcpy(copy, e->body, e->len + 1); r->body = copy; r->len = e->len; r->status = 200; r->from_cache = 1; r->used_selenium = e->used_selenium; e->touched = now; found = 1; }
      break;
    }
  }
  pthread_mutex_unlock(&g_cache_lock);
  return found;
}
static void cache_write(const char *url, const char *body, size_t len, int used_selenium) {
  if (!url || strlen(url) >= URL_KEY_MAX || !body || len == 0 || len > CACHE_ITEM_MAX) return;
  char *copy = malloc(len + 1); if (!copy) return;
  memcpy(copy, body, len); copy[len] = 0;
  pthread_mutex_lock(&g_cache_lock);
  int slot = -1; int64_t oldest = INT64_MAX; int oldest_i = 0;
  for (int i = 0; i < CACHE_ITEMS; i++) {
    if (g_cache[i].body && strcmp(g_cache[i].url, url) == 0) { slot = i; break; }
    if (!g_cache[i].body && slot < 0) slot = i;
    if (g_cache[i].body && g_cache[i].touched < oldest) { oldest = g_cache[i].touched; oldest_i = i; }
  }
  if (slot < 0) slot = oldest_i;
  if (g_cache_bytes + len > CACHE_TOTAL_MAX) {
    for (int i = 0; i < CACHE_ITEMS && g_cache_bytes + len > CACHE_TOTAL_MAX; i++) {
      if (i != slot && g_cache[i].body) cache_evict(&g_cache[i]);
    }
  }
  cache_entry_t *e = &g_cache[slot]; cache_evict(e);
  if (len <= CACHE_TOTAL_MAX && g_cache_bytes + len <= CACHE_TOTAL_MAX) {
    snprintf(e->url, sizeof e->url, "%s", url); e->body = copy; e->len = len; e->touched = mono_ms(); e->used_selenium = used_selenium; g_cache_bytes += len; copy = NULL;
  }
  pthread_mutex_unlock(&g_cache_lock); free(copy);
}
static int looks_html(const char *body) {
  return body && (strcasestr(body, "<html") || strcasestr(body, "<!doctype html"));
}
static int challenge_page(const char *body) {
  if (!body) return 0;
  size_t len = strlen(body);
  static const char *const markers[] = {"verify you are human", "verify that you are human", "just a moment", "checking your browser", "unusual traffic", "cf-chl-"};
  for (size_t i = 0; i < sizeof markers / sizeof markers[0]; i++)
    if (strcasestr(body, markers[i]) && len < 16000) return 1;
  if (len < 5000 && looks_html(body) && strcasestr(body, "captcha") &&
      (strcasestr(body, "iframe") || strcasestr(body, "challenge") || strcasestr(body, "g-recaptcha") || strcasestr(body, "h-captcha"))) return 1;
  return 0;
}
static int very_short_html(const char *body) {
  if (!looks_html(body)) return 0;
  char *text = html_to_text(body, 2048);
  int short_page = !text || strlen(text) < 300;
  free(text); return short_page;
}
page_fetch_state_t page_fetch_classify_response(long status, const char *body) {
  if (status >= 300 && status < 400) return PAGE_FETCH_REDIRECT;
  if (status == 403) return PAGE_FETCH_BLOCKED;
  if (status == 429) return PAGE_FETCH_RATE_LIMITED;
  if (status == 503) return PAGE_FETCH_UNAVAILABLE;
  if (status != 200) return PAGE_FETCH_HTTP_ERROR;
  if (!body || !*body) return PAGE_FETCH_SHORT;
  if (challenge_page(body)) return PAGE_FETCH_CHALLENGE;
  if (very_short_html(body)) return PAGE_FETCH_SHORT;
  return PAGE_FETCH_OK;
}
static void count_failure(page_fetch_state_t state) {
  metric_add(M_PAGE_FETCH_FAIL, 1);
  if (state == PAGE_FETCH_CHALLENGE) metric_add(M_PAGE_CHALLENGE, 1);
  else if (state == PAGE_FETCH_REDIRECT) metric_add(M_PAGE_REDIRECT, 1);
  else if (state == PAGE_FETCH_HTTP_ERROR || state == PAGE_FETCH_BLOCKED || state == PAGE_FETCH_RATE_LIMITED || state == PAGE_FETCH_UNAVAILABLE) metric_add(M_PAGE_HTTP_ERROR, 1);
  else if (state == PAGE_FETCH_TIMEOUT) metric_add(M_PAGE_TIMEOUT, 1);
  else if (state == PAGE_FETCH_SHORT) metric_add(M_PAGE_SHORT, 1);
}
static int selenium_fallback_enabled(void) {
  const char *value = getenv("AIP_SELENIUM_FALLBACK");
  return value && strcmp(value, "1") == 0;
}
int page_fetch_url(const char *url, size_t max_bytes, int timeout_s, cancel_t *cancel, page_fetch_result_t *r) {
  memset(r, 0, sizeof *r); char err[200] = "";
  if (cancel_is(cancel)) { r->state = PAGE_FETCH_CANCELLED; snprintf(r->detail, sizeof r->detail, "request cancelled"); count_failure(r->state); return -1; }
  if (net_guard_check_url(url, err, sizeof err) != 0) {
    r->state = PAGE_FETCH_NETWORK; snprintf(r->detail, sizeof r->detail, "%s", err); count_failure(r->state); return -1;
  }
  if (cache_read(url, r)) { r->state = PAGE_FETCH_OK; r->detail[0] = 0; metric_add(M_PAGE_CACHE_HIT, 1); return 0; }
  const char *hdr[] = {"Accept: text/html,text/plain,application/json"};
  http_req_t rq = {"GET", url, hdr, 1, NULL, 0, timeout_s > 0 ? timeout_s : 25, 10, 0, max_bytes ? max_bytes : (2u << 20), cancel, 1};
  http_resp_t h;
  if (http_perform(&rq, &h) != 0) {
    r->status = h.status; r->state = h.err == E_TIMEOUT ? PAGE_FETCH_TIMEOUT : h.err == E_CANCELLED ? PAGE_FETCH_CANCELLED : PAGE_FETCH_NETWORK;
    snprintf(r->detail, sizeof r->detail, "%s", h.curl_err[0] ? h.curl_err : page_fetch_state_name(r->state));
    http_resp_free(&h); count_failure(r->state); return -1;
  }
  r->status = h.status;
  r->state = page_fetch_classify_response(h.status, h.body);
  if (cancel_is(cancel)) {
    r->state = PAGE_FETCH_CANCELLED; snprintf(r->detail, sizeof r->detail, "request cancelled");
    http_resp_free(&h); count_failure(r->state); return -1;
  }
  if (r->state != PAGE_FETCH_OK) {
    page_fetch_state_t original_state = r->state;
    if (original_state == PAGE_FETCH_SHORT && h.status == 200 && selenium_fallback_enabled() && !cancel_is(cancel)) {
      char selenium_detail[200] = ""; char *rendered = NULL; size_t rendered_len = 0;
      metric_add(M_PAGE_BROWSER_ATTEMPT, 1);
      http_resp_free(&h);
      if (selenium_fetch_url(url, max_bytes ? max_bytes : (2u << 20), timeout_s > 0 ? timeout_s : 25,
                             cancel, &rendered, &rendered_len, selenium_detail, sizeof selenium_detail) == 0) {
        page_fetch_state_t rendered_state = page_fetch_classify_response(200, rendered);
        if (rendered_state == PAGE_FETCH_OK) {
          r->state = PAGE_FETCH_OK; r->status = 200; r->body = rendered; r->len = rendered_len; r->used_selenium = 1;
          snprintf(r->detail, sizeof r->detail, "rendered with Selenium");
          cache_write(url, r->body, r->len, 1); metric_add(M_PAGE_BROWSER_OK, 1); metric_add(M_PAGE_FETCH_OK, 1); return 0;
        }
        free(rendered); r->state = rendered_state;
        snprintf(r->detail, sizeof r->detail, "Selenium result: %s", page_fetch_state_name(rendered_state));
      } else {
        snprintf(r->detail, sizeof r->detail, "short page; Selenium fallback failed: %.130s", selenium_detail);
        r->state = original_state;
      }
      metric_add(M_PAGE_BROWSER_FAIL, 1); count_failure(r->state); return -1;
    }
    snprintf(r->detail, sizeof r->detail, "%s", page_fetch_state_name(original_state));
    http_resp_free(&h); count_failure(original_state); return -1;
  }
  r->body = h.body; r->len = h.len; h.body = NULL;
  cache_write(url, r->body, r->len, 0); http_resp_free(&h); metric_add(M_PAGE_FETCH_OK, 1); return 0;
}
void page_fetch_result_free(page_fetch_result_t *r) { if (!r) return; free(r->body); memset(r, 0, sizeof *r); }
