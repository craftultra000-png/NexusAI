#ifndef EVALUATION_H
#define EVALUATION_H
#include <cjson/cJSON.h>
/* Before/after-discussion comparison for a collaborative task, plus accuracy when the real outcome is recorded. */
cJSON *evaluation_comparison(const char *task_id);
int evaluation_set_outcome(const char *task_id, const char *label, const char *note);
#endif
