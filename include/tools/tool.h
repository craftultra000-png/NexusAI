#ifndef TOOLS_TOOL_H
#define TOOLS_TOOL_H
/* Tool contract. Models normally use structured tools; optional full Bash is explicitly gated per task. */
#include "common/cancel.h"
#include <cjson/cJSON.h>
#include <stddef.h>
typedef struct {
  const char *task_id, *conv_id, *run_id, *requester;
  const char *path_root;
  const char *environment;
  int isolated, bash_enabled;
  cancel_t *cancel;
} tool_ctx_t;
typedef struct { int ok; char *output; char error[300]; } tool_result_t;
typedef struct {
  const char *name, *description, *params;
  int read_only;
  int (*execute)(const tool_ctx_t *ctx, const cJSON *args, const void *op /* const op_info_t* */, tool_result_t *res);
} tool_def_t;
int tool_registry_init(void);
const tool_def_t *tool_find(const char *name);
/* documentation block placed in prompts; read_only_only hides mutating tools */
char *tools_prompt_text(int read_only_only, int allow_process, int allow_bash, int isolated);
/* validates, classifies, applies policy + approval, executes and audits. never throws */
void tool_dispatch(const tool_ctx_t *ctx, const char *name, const cJSON *args, tool_result_t *res);
/* finds a ```tool {json} ``` request in model output. 1 found, 0 none, -1 malformed */
int tool_extract_request(const char *text, char *name, size_t nn, cJSON **args);
void tool_result_free(tool_result_t *r);
cJSON *tools_list_json(void); /* name, description, params, read_only */
#endif
