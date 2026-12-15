#ifndef PROVIDERS_HTTP_CLIENT_H
#define PROVIDERS_HTTP_CLIENT_H
#include "common/cancel.h"
#include "common/result.h"
#include <stddef.h>
#include <stdint.h>
typedef struct {
  const char *method; /* GET, POST, PUT, DELETE */
  const char *url;
  const char *const *headers; int n_headers;
  const char *body; size_t body_len;
  int timeout_s, connect_timeout_s, follow_redirects;
  size_t max_bytes;
  cancel_t *cancel;
  int public_only; /* validate and pin the resolved destination; never follow redirects */
} http_req_t;
typedef struct { long status; char *body; size_t len; int curl_code; char curl_err[160]; int64_t ms; err_code_t err; } http_resp_t;
/* 0 when a response was received (any HTTP status), -1 on transport failure (resp->err set) */
int http_perform(const http_req_t *req, http_resp_t *resp);
void http_resp_free(http_resp_t *r);
err_code_t http_status_to_err(long status);
int http_status_retryable(long status);
/* extracts error.message / message from a JSON error body */
void http_error_message(const char *body, char *out, size_t n);
int http_global_init(void);
void http_global_cleanup(void);
#endif
