#ifndef CORE_TASK_MANAGER_H
#define CORE_TASK_MANAGER_H
#include "core/task_ctx.h"
int task_manager_init(void);
/* loads the task row, builds the context and runs it in a worker thread. 0 ok */
int task_manager_start(const char *task_id, char *err, size_t en);
int task_manager_stop(const char *task_id);
/* ref == NULL stops every model; otherwise stops that active task model. Returns -1 not running, -2 not a member, -3 not active. */
int task_manager_stop_scoped(const char *task_id, const char *ref, cJSON **result);
/* decision: 1 continue, 2 finish. 0 ok, -1 task is not waiting */
int task_manager_decide(const char *task_id, int decision);
int task_manager_active(void);
int task_manager_is_active(const char *task_id);
/* tasks left running/queued by a previous process become 'interrupted' */
int task_manager_recover(void);
/* cancels everything and waits up to wait_ms; remaining tasks are marked interrupted */
void task_manager_shutdown(int wait_ms);
#endif
