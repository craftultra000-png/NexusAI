#ifndef PROTO_MESSAGE_H
#define PROTO_MESSAGE_H
/* Contract between the web UI and the engine. Version 1. */
#include <cjson/cJSON.h>
#include <stdint.h>
#define PROTO_VERSION 1
/* envelope: {"v":1,"seq":N,"type":"...","task_id":..,"conversation_id":..,"ts":ms,"data":{}} ; takes ownership of data */
cJSON *proto_event(int64_t seq, const char *type, const char *task_id, const char *conv_id, int64_t ts, cJSON *data);
/* converts a task_events row (payload stored as text) into an envelope */
cJSON *proto_event_from_row(const cJSON *row);
cJSON *proto_error(const char *code, const char *message);
#endif
