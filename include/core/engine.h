#ifndef CORE_ENGINE_H
#define CORE_ENGINE_H
/* Engine facade used by the HTTP layer. */
#include <cjson/cJSON.h>
#include <stddef.h>
int engine_init(void);
int engine_send_message(const cJSON *body, cJSON **result, char *err, size_t en);
int engine_stop_task(const char *id);
int engine_stop_task_scoped(const char *id, const char *model_ref, cJSON **result);
int engine_decide(const char *id, int decision);            /* 1 continue, 2 finish */
int engine_resume_task(const char *id, char *err, size_t en);
void engine_shutdown(void);
#endif
