#include "providers/http_client.h"
#include "common/memory.h"
#include "common/string_utils.h"
#include "common/time_utils.h"
#include "security/net_guard.h"
#include <curl/curl.h>
#include <stdlib.h>
#include <string.h>

struct sink { char *d; size_t n, max; };
static cancel_t g_nocancel;

int http_global_init(void) { return curl_global_init(CURL_GLOBAL_DEFAULT) == 0 ? 0 : -1; }
void http_global_cleanup(void) { curl_global_cleanup(); }

static size_t wcb(char *p, size_t s, size_t n, void *ud) {
  struct sink *k = ud; size_t b = s * n;
  if (k->max && k->n + b > k->max) return 0;
  k->d = xrealloc(k->d, k->n + b + 1); memcpy(k->d + k->n, p, b); k->n += b; k->d[k->n] = 0; return b;
}
static int xfer(void *cp, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d) {
  (void)a; (void)b; (void)c; (void)d; return cancel_is((const cancel_t *)cp) ? 1 : 0;
}
void http_resp_free(http_resp_t *r) { free(r->body); r->body = NULL; r->len = 0; }

int http_perform(const http_req_t *rq, http_resp_t *rs) {
  memset(rs, 0, sizeof *rs); int64_t t0 = mono_ms();
  char resolve_entry[600] = "", guard_err[200] = ""; struct curl_slist *resolve = NULL;
  if (rq->public_only) {
    if (net_guard_resolve_url(rq->url, resolve_entry, sizeof resolve_entry, guard_err, sizeof guard_err) != 0) {
      str_copy(rs->curl_err, sizeof rs->curl_err, guard_err); rs->err = E_PROVIDER; return -1;
    }
    if (resolve_entry[0]) {
      resolve = curl_slist_append(NULL, resolve_entry);
      if (!resolve) { rs->err = E_INTERNAL; str_copy(rs->curl_err, sizeof rs->curl_err, "cannot allocate pinned DNS entry"); return -1; }
    }
  }
  CURL *c = curl_easy_init();
  if (!c) { curl_slist_free_all(resolve); rs->err = E_INTERNAL; str_copy(rs->curl_err, sizeof rs->curl_err, "curl init failed"); return -1; }
  struct sink k = {NULL, 0, rq->max_bytes ? rq->max_bytes : (size_t)8 << 20};
  struct curl_slist *h = NULL;
  for (int i = 0; i < rq->n_headers; i++) h = curl_slist_append(h, rq->headers[i]);
  curl_easy_setopt(c, CURLOPT_URL, rq->url);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_TIMEOUT, (long)(rq->timeout_s > 0 ? rq->timeout_s : 60));
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, (long)(rq->connect_timeout_s > 0 ? rq->connect_timeout_s : 15));
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, wcb); curl_easy_setopt(c, CURLOPT_WRITEDATA, &k);
  curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L); curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, xfer);
  curl_easy_setopt(c, CURLOPT_XFERINFODATA, rq->cancel ? rq->cancel : &g_nocancel);
  curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
  curl_easy_setopt(c, CURLOPT_USERAGENT, "ai-collab-platform/0.1");
  curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, (!rq->public_only && rq->follow_redirects) ? 1L : 0L);
  curl_easy_setopt(c, CURLOPT_MAXREDIRS, 3L);
  if (resolve) {
    CURLcode set_rc = curl_easy_setopt(c, CURLOPT_RESOLVE, resolve);
    if (set_rc != CURLE_OK) {
      curl_slist_free_all(resolve); curl_slist_free_all(h); curl_easy_cleanup(c);
      rs->err = E_PROVIDER; str_copy(rs->curl_err, sizeof rs->curl_err, "cannot pin validated DNS address"); return -1;
    }
  }
  if (rq->public_only) curl_easy_setopt(c, CURLOPT_PROXY, ""); /* a proxy resolves destinations remotely and bypasses CURLOPT_RESOLVE */
#if LIBCURL_VERSION_NUM >= 0x075500
  curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "http,https");
#endif
  if (h) curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
  const char *m = rq->method ? rq->method : "GET";
  if (strcmp(m, "POST") == 0) {
    curl_easy_setopt(c, CURLOPT_POST, 1L);
    curl_easy_setopt(c, CURLOPT_POSTFIELDS, rq->body ? rq->body : "");
    curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)rq->body_len);
  } else if (strcmp(m, "GET") != 0) {
    curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, m);
    if (rq->body) { curl_easy_setopt(c, CURLOPT_POSTFIELDS, rq->body); curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)rq->body_len); }
  }
  CURLcode rc = curl_easy_perform(c);
  rs->curl_code = (int)rc; rs->ms = mono_ms() - t0; rs->body = k.d; rs->len = k.n;
  int ret = 0;
  if (rc == CURLE_OK) { long st = 0; curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &st); rs->status = st; }
  else {
    str_copy(rs->curl_err, sizeof rs->curl_err, curl_easy_strerror(rc));
    rs->err = rc == CURLE_OPERATION_TIMEDOUT ? E_TIMEOUT : rc == CURLE_ABORTED_BY_CALLBACK ? E_CANCELLED : E_PROVIDER;
    ret = -1;
  }
  curl_slist_free_all(resolve); curl_slist_free_all(h); curl_easy_cleanup(c); return ret;
}
