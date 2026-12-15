#ifndef CORE_TASK_STATE_H
#define CORE_TASK_STATE_H
int task_state_is_terminal(const char *status);
int task_state_is_active(const char *status);
int task_state_can_resume(const char *status);
int task_state_can_stop(const char *status);
#endif
