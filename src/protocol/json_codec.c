#include "protocol/json_codec.h"
#include "common/string_utils.h"
#include <stdlib.h>
#include <string.h>

cJSON *json_parse(const char *s) { return s ? cJSON_Parse(s) : NULL; }
char *json_dump(const cJSON *j) { char *p = cJSON_PrintUnformatted(j); char *r = str_dup(p ? p : "null"); if (p) cJSON_free(p); return r; }
const char *json_str(const cJSON *o, const char *k, const char *def) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : def; }
double json_num(const cJSON *o, const char *k, double def) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? v->valuedouble : def; }
int json_int(const cJSON *o, const char *k, int def) { return (int)json_num(o, k, def); }
int json_bool(const cJSON *o, const char *k, int def) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsBool(v) ? cJSON_IsTrue(v) : def; }
cJSON *json_obj(const cJSON *o, const char *k) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsObject(v) ? v : NULL; }

/* index of the matching '}' for the '{' at start, or -1 */
static long match_brace(const char *t, size_t start) {
  int depth = 0, in_str = 0;
  for (size_t i = start; t[i]; i++) {
    char c = t[i];
    if (in_str) { if (c == '\\' && t[i + 1]) i++; else if (c == '"') in_str = 0; continue; }
    if (c == '"') in_str = 1; else if (c == '{') depth++; else if (c == '}') { if (--depth == 0) return (long)i; }
  }
  return -1;
}
typedef struct { size_t s, e; } span_t;
static int find_objects(const char *t, span_t *out, int max) {
  int n = 0; size_t i = 0;
  while (t[i] && n < max) {
    if (t[i] == '{') { long e = match_brace(t, i); if (e >= 0) { out[n].s = i; out[n].e = (size_t)e; n++; i = (size_t)e + 1; continue; } }
    i++;
  }
  return n;
}
cJSON *json_extract_parse(const char *text) {
  if (!text) return NULL;
  span_t sp[64]; int n = find_objects(text, sp, 64);
  for (int k = n - 1; k >= 0; k--) {
    cJSON *j = cJSON_ParseWithLength(text + sp[k].s, sp[k].e - sp[k].s + 1);
    if (j && cJSON_IsObject(j)) return j;
    cJSON_Delete(j);
  }
  return NULL;
}
char *json_strip_trailing(const char *text) {
  if (!text) return str_dup("");
  span_t sp[64]; int n = find_objects(text, sp, 64);
  if (n == 0) return str_dup(text);
  size_t cut = sp[n - 1].s;
  /* only strip when the object is at the very end of the text (ignoring fences/space) */
  const char *tail = text + sp[n - 1].e + 1; while (*tail && (*tail == '`' || *tail == '\n' || *tail == ' ' || *tail == '\r')) tail++;
  if (*tail) return str_dup(text);
  while (cut > 0 && (text[cut - 1] == '\n' || text[cut - 1] == ' ' || text[cut - 1] == '\r')) cut--;
  if (cut >= 7 && strncmp(text + cut - 7, "```json", 7) == 0) cut -= 7;
  else if (cut >= 3 && strncmp(text + cut - 3, "```", 3) == 0) cut -= 3;
  char *r; { sb_t b; sb_init(&b); sb_appendn(&b, text, cut); r = sb_take(&b); };
  return r;
}
