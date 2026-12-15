#ifndef COMMON_PROCESS_RUNNER_H
#define COMMON_PROCESS_RUNNER_H
#include "common/cancel.h"
#include <stddef.h>
int process_run(char *const argv[], const char *cwd, int timeout_s, size_t max_out, cancel_t *cancel, char **out, int *exit_code, int *timed_out);
#endif
