#include "server/http_types.h"
#include "common/ids.h"
#include "protocol/json_codec.h"
#include "security/redaction.h"
#include "storage/repository.h"
#include <stdlib.h>
#include <string.h>

#define TOOL_CALL_RESULT_LIMIT_BYTES (16 * 1024)

static void parse_field(cJSON *row, const char *key) {
  const char *s = json_str(row, key, NULL);
  if (!s) return;
  cJSON *j = json_parse(s);
  if (j) cJSON_ReplaceItemInObjectCaseSensitive(row, key, j);
}

/* Back up to the start of any multi-byte character intersecting the limit. */
static size_t utf8_prefix_len(const char *s, size_t limit) {
  size_t n = limit;
  while (n > 0 && (((unsigned char)s[n] & 0xc0) == 0x80)) n--;
  return n;
}

H(h_tool_call_get) {
  (void)rq;
  if (!id_valid(params[0])) {
    resp_error(rs, 400, "invalid", "bad id");
    return 0;
  }

  cJSON *call = toolcall_get(params[0]);
  if (!call) {
    resp_error(rs, 404, "not_found", "tool call not found");
    return 0;
  }

  parse_field(call, "params");
  cJSON *stored_result = cJSON_GetObjectItemCaseSensitive(call, "result");
  int truncated = 0;
  if (cJSON_IsString(stored_result)) {
    char *safe_result = redact_dup(stored_result->valuestring);
    size_t result_len = strlen(safe_result);
    if (result_len > TOOL_CALL_RESULT_LIMIT_BYTES) {
      result_len = utf8_prefix_len(safe_result, TOOL_CALL_RESULT_LIMIT_BYTES);
      safe_result[result_len] = '\0';
      truncated = 1;
    }

    cJSON *result_value = truncated ? NULL : json_parse(safe_result);
    if (!result_value) result_value = cJSON_CreateString(safe_result);
    cJSON_DeleteItemFromObjectCaseSensitive(call, "result");
    cJSON_AddItemToObject(call, "result", result_value);
    free(safe_result);
  }

  cJSON *response = cJSON_CreateObject();
  cJSON_AddItemToObject(response, "tool_call", call);
  cJSON_AddBoolToObject(response, "truncated", truncated);
  cJSON_AddNumberToObject(response, "limit_bytes", TOOL_CALL_RESULT_LIMIT_BYTES);
  resp_json(rs, 200, response);
  return 0;
}
