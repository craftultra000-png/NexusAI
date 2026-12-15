#ifndef TOOLS_IMPL_H
#define TOOLS_IMPL_H
#include "common/process_runner.h"
#include "permissions/operation_classifier.h"
#include "tools/tool.h"
int tool_fail(tool_result_t *r, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void tool_ok(tool_result_t *r, char *output); /* takes ownership */
#define TOOL_FN(n) int n(const tool_ctx_t *ctx, const cJSON *args, const void *op, tool_result_t *res)
TOOL_FN(tool_list_directory); TOOL_FN(tool_read_file); TOOL_FN(tool_write_file); TOOL_FN(tool_replace_in_file);
TOOL_FN(tool_move_file); TOOL_FN(tool_delete_file); TOOL_FN(tool_search_files);
TOOL_FN(tool_run_process); TOOL_FN(tool_run_bash); TOOL_FN(tool_run_named); TOOL_FN(tool_process_data);
TOOL_FN(tool_web_search); TOOL_FN(tool_fetch_url); TOOL_FN(tool_browser_open); TOOL_FN(tool_send_file);
/* serialises concurrent writers on the same path */
void path_lock_acquire(const char *path, cancel_t *c);
void path_lock_release(const char *path);
#endif
