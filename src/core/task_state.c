#include "core/task_state.h"
#include <string.h>
int task_state_is_terminal(const char *s) { return !strcmp(s, "completed") || !strcmp(s, "failed") || !strcmp(s, "cancelled"); }
int task_state_is_active(const char *s) { return !strcmp(s, "queued") || !strcmp(s, "running") || !strcmp(s, "waiting_for_approval") || !strcmp(s, "waiting_for_user"); }
int task_state_can_resume(const char *s) { return !strcmp(s, "interrupted") || !strcmp(s, "failed"); }
int task_state_can_stop(const char *s) { return task_state_is_active(s); }
