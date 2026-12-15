#include "observability/metrics.h"
static long long g_m[M_N];
static const char *NAMES[M_N] = {"tasks_started", "tasks_completed", "tasks_failed", "model_calls", "model_errors",
                                 "tokens_in", "tokens_out", "tool_calls", "approvals", "http_requests", "page_fetch_ok", "page_fetch_fail",
                                 "page_cache_hit", "page_challenge", "page_redirect", "page_http_error", "page_timeout", "page_short",
                                 "page_browser_attempt", "page_browser_ok", "page_browser_fail"};
void metric_add(metric_t m, long long v) { if (m >= 0 && m < M_N) __atomic_fetch_add(&g_m[m], v, __ATOMIC_RELAXED); }
cJSON *metrics_json(void) {
  cJSON *o = cJSON_CreateObject();
  for (int i = 0; i < M_N; i++) cJSON_AddNumberToObject(o, NAMES[i], (double)__atomic_load_n(&g_m[i], __ATOMIC_RELAXED));
  return o;
}
