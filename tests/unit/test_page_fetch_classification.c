#include "test_harness.h"
#include "research/page_fetch.h"
#include <string.h>

int main(void) {
  CHECK(page_fetch_classify_response(403, "denied") == PAGE_FETCH_BLOCKED);
  CHECK(page_fetch_classify_response(429, "slow down") == PAGE_FETCH_RATE_LIMITED);
  CHECK(page_fetch_classify_response(503, "busy") == PAGE_FETCH_UNAVAILABLE);
  CHECK(page_fetch_classify_response(302, "") == PAGE_FETCH_REDIRECT);
  CHECK(page_fetch_classify_response(404, "not found") == PAGE_FETCH_HTTP_ERROR);
  CHECK(page_fetch_classify_response(200, "<html><body>Just a moment... checking your browser</body></html>") == PAGE_FETCH_CHALLENGE);
  CHECK(page_fetch_classify_response(200, "<html><body>enable JavaScript</body></html>") == PAGE_FETCH_SHORT);
  CHECK(page_fetch_classify_response(200, "<html><body>captcha challenge</body><iframe src='h-captcha'></iframe></html>") == PAGE_FETCH_CHALLENGE);
  CHECK(page_fetch_classify_response(200, "<html><body>Short page</body></html>") == PAGE_FETCH_SHORT);
  CHECK(page_fetch_classify_response(200, "") == PAGE_FETCH_SHORT);
  char long_html[400]; const char *start = "<html><body>"; const char *end = "</body></html>"; size_t prefix = strlen(start), suffix = strlen(end);
  memcpy(long_html, start, prefix); memset(long_html + prefix, 'a', 310); memcpy(long_html + prefix + 310, end, suffix + 1);
  CHECK(page_fetch_classify_response(200, long_html) == PAGE_FETCH_OK);
  CHECK(page_fetch_classify_response(200, "plain short text is a valid non-HTML response") == PAGE_FETCH_OK);
  DONE();
}
