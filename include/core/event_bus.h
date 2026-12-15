#ifndef CORE_EVENT_BUS_H
#define CORE_EVENT_BUS_H
#include <cjson/cJSON.h>
#include <stdint.h>
typedef void (*event_sub_fn)(const char *envelope_json, void *ctx);
void event_bus_init(void);
void event_subscribe(event_sub_fn fn, void *ctx);
/* persists the event (task_events), then pushes the envelope to subscribers. takes ownership of payload. returns seq */
int64_t event_publish(const char *task_id, const char *conv_id, const char *type, cJSON *payload);
#endif
