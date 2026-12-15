#include "server/http_types.h"
#include "common/string_utils.h"
#include "protocol/json_codec.h"
#include "protocol/protocol_message.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

void resp_json(http_response_t *rs, int status, cJSON *j) {
  rs->status = status; str_copy(rs->ctype, sizeof rs->ctype, "application/json; charset=utf-8");
  rs->body = json_dump(j); rs->len = strlen(rs->body); cJSON_Delete(j);
}
void resp_error(http_response_t *rs, int status, const char *code, const char *msg) { resp_json(rs, status, proto_error(code, msg)); }
void resp_ok(http_response_t *rs) { cJSON *o = cJSON_CreateObject(); cJSON_AddBoolToObject(o, "ok", 1); resp_json(rs, 200, o); }
static void url_decode(char *s) {
  char *w = s;
  for (char *r = s; *r; r++) {
    if (*r == '%' && isxdigit((unsigned char)r[1]) && isxdigit((unsigned char)r[2])) { char h[3] = {r[1], r[2], 0}; *w++ = (char)strtol(h, NULL, 16); r += 2; }
    else if (*r == '+') *w++ = ' '; else *w++ = *r;
  }
  *w = 0;
}
int query_param(const http_request_t *rq, const char *key, char *out, size_t n) {
  size_t kl = strlen(key); const char *p = rq->query;
  while (*p) {
    if (strncmp(p, key, kl) == 0 && p[kl] == '=') {
      const char *v = p + kl + 1; size_t l = strcspn(v, "&"); if (l >= n) l = n - 1; memcpy(out, v, l); out[l] = 0; url_decode(out); return 1;
    }
    p += strcspn(p, "&"); if (*p == '&') p++;
  }
  return 0;
}
cJSON *body_json(const http_request_t *rq) {
  if (!rq->body || !rq->body_len) return NULL;
  cJSON *j = cJSON_ParseWithLength(rq->body, rq->body_len);
  if (j && !cJSON_IsObject(j)) { cJSON_Delete(j); return NULL; }
  return j;
}
