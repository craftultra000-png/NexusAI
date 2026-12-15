#include "protocol/protocol_message.h"
#include "protocol/json_codec.h"

cJSON *proto_event(int64_t seq, const char *type, const char *task_id, const char *conv_id, int64_t ts, cJSON *data) {
  cJSON *e = cJSON_CreateObject();
  cJSON_AddNumberToObject(e, "v", PROTO_VERSION); cJSON_AddNumberToObject(e, "seq", (double)seq);
  cJSON_AddStringToObject(e, "type", type);
  if (task_id) cJSON_AddStringToObject(e, "task_id", task_id); else cJSON_AddNullToObject(e, "task_id");
  if (conv_id) cJSON_AddStringToObject(e, "conversation_id", conv_id); else cJSON_AddNullToObject(e, "conversation_id");
  cJSON_AddNumberToObject(e, "ts", (double)ts);
  cJSON_AddItemToObject(e, "data", data ? data : cJSON_CreateObject());
  return e;
}
cJSON *proto_event_from_row(const cJSON *r) {
  cJSON *data = json_parse(json_str(r, "payload", "{}")); if (!data) data = cJSON_CreateObject();
  const char *t = json_str(r, "task_id", NULL), *c = json_str(r, "conversation_id", NULL);
  return proto_event((int64_t)json_num(r, "seq", 0), json_str(r, "type", "unknown"), t, c, (int64_t)json_num(r, "created_at", 0), data);
}
cJSON *proto_error(const char *code, const char *message) {
  cJSON *e = cJSON_CreateObject(); cJSON *o = cJSON_AddObjectToObject(e, "error");
  cJSON_AddStringToObject(o, "code", code); cJSON_AddStringToObject(o, "message", message); return e;
}
