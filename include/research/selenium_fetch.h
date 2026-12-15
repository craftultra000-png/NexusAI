#ifndef RESEARCH_SELENIUM_FETCH_H
#define RESEARCH_SELENIUM_FETCH_H
#include "common/cancel.h"
#include <cjson/cJSON.h>
#include <stddef.h>
int selenium_fetch_url(const char *url, size_t max_bytes, int timeout_s, cancel_t *cancel, char **html, size_t *length, char *detail, size_t detail_size);
int selenium_browser_action(const char *session_id, const cJSON *args, size_t max_bytes, int timeout_s, cancel_t *cancel, char **html, size_t *length, char *detail, size_t detail_size);
#endif
