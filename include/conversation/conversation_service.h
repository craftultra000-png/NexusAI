#ifndef CONV_SERVICE_H
#define CONV_SERVICE_H
#include <cjson/cJSON.h>
#include <stddef.h>
/* validates a send-message request, stores the user message and creates the task row.
   result: {conversation_id, message_id, task_id, type}. 0 ok, -1 invalid (err set) */
int conversation_submit(const cJSON *body, cJSON **result, char *err, size_t en);
#endif
