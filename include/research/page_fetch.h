#ifndef RESEARCH_PAGE_FETCH_H
#define RESEARCH_PAGE_FETCH_H
#include "common/cancel.h"
#include <stddef.h>
typedef enum {
  PAGE_FETCH_OK, PAGE_FETCH_NETWORK, PAGE_FETCH_BLOCKED, PAGE_FETCH_RATE_LIMITED,
  PAGE_FETCH_UNAVAILABLE, PAGE_FETCH_HTTP_ERROR, PAGE_FETCH_REDIRECT,
  PAGE_FETCH_CHALLENGE, PAGE_FETCH_SHORT, PAGE_FETCH_TIMEOUT, PAGE_FETCH_CANCELLED
} page_fetch_state_t;
typedef struct {
  page_fetch_state_t state;
  long status;
  char *body;
  size_t len;
  int from_cache;
  int used_selenium;
  char detail[200];
} page_fetch_result_t;
/* Returns 0 only for a readable HTTP 200 page; caches clean public pages briefly. */
int page_fetch_url(const char *url, size_t max_bytes, int timeout_s, cancel_t *cancel, page_fetch_result_t *result);
void page_fetch_result_free(page_fetch_result_t *result);
const char *page_fetch_state_name(page_fetch_state_t state);
page_fetch_state_t page_fetch_classify_response(long status, const char *body);
#endif
