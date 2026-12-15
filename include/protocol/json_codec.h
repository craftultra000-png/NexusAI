#ifndef PROTO_JSON_CODEC_H
#define PROTO_JSON_CODEC_H
#include <cjson/cJSON.h>
cJSON *json_parse(const char *s);
char *json_dump(const cJSON *j); /* unformatted, malloc'ed */
const char *json_str(const cJSON *o, const char *key, const char *def);
double json_num(const cJSON *o, const char *key, double def);
int json_int(const cJSON *o, const char *key, int def);
int json_bool(const cJSON *o, const char *key, int def);
cJSON *json_obj(const cJSON *o, const char *key);
/* last JSON object inside free text (fenced ```json block or balanced braces); NULL when none */
cJSON *json_extract_parse(const char *text);
/* text without the trailing fenced json block / trailing object (for display) */
char *json_strip_trailing(const char *text);
#endif
