#include "providers/http_client.h"
#include "common/string_utils.h"
#include <cjson/cJSON.h>
#include <stdlib.h>
#include <string.h>

err_code_t http_status_to_err(long s) {
  if (s >= 200 && s < 300) return E_OK;
  if (s == 400 || s == 422) return E_INVALID;
  if (s == 401 || s == 403) return E_AUTH;
  if (s == 404) return E_NOT_FOUND;
  if (s == 408) return E_TIMEOUT;
  if (s == 429) return E_RATE_LIMIT;
  if (s == 503 || s == 529) return E_OVERLOADED;
  return E_PROVIDER;
}
int http_status_retryable(long s) { return s == 429 || s == 500 || s == 502 || s == 503 || s == 504 || s == 529; }
void http_error_message(const char *body, char *out, size_t n) {
  out[0] = 0; if (!body) return;
  cJSON *j = cJSON_Parse(body);
  if (j) {
    cJSON *e = cJSON_GetObjectItemCaseSensitive(j, "error");
    cJSON *m = cJSON_IsObject(e) ? cJSON_GetObjectItemCaseSensitive(e, "message") : e;
    if (!cJSON_IsString(m)) m = cJSON_GetObjectItemCaseSensitive(j, "message");
    if (cJSON_IsString(m)) str_copy(out, n, m->valuestring);
    cJSON_Delete(j);
  }
  if (!out[0]) { char *t = str_truncate_dup(body, 200); str_copy(out, n, t); free(t); }
}
