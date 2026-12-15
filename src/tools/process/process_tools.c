#include "tools/tools_impl.h"
#include "common/string_utils.h"
#include "permissions/policy_engine.h"
#include "protocol/json_codec.h"
#include "security/path_guard.h"
#include <stdlib.h>
#include <string.h>

#define OPI(o) ((const op_info_t *)(o))
static int run_argv(const tool_ctx_t *ctx, const cJSON *args, char **av, tool_result_t *res) {
  char cwd[PATH_MAX], err[200]; const char *cw = json_str(args, "cwd", ".");
  if (path_guard_resolve(cw, 1, cwd, err, sizeof err) != 0) return tool_fail(res, "cwd: %s", err);
  int to = json_int(args, "timeout_s", 30), mx = policy_max_process_seconds(); if (to < 1) to = 1; if (to > mx) to = mx;
  char *out = NULL; int code = 0, timed = 0;
  if (process_run(av, cwd, to, (size_t)policy_max_output() * 2, ctx->cancel, &out, &code, &timed) != 0) return tool_fail(res, "could not start the process");
  char *t = str_truncate_dup(out, (size_t)policy_max_output()); free(out);
  tool_ok(res, str_fmt("exit code: %d%s\n%s", code, timed ? " (timed out)" : "", t)); free(t);
  return 0;
}
TOOL_FN(tool_run_process) {
  (void)op; const cJSON *argv = cJSON_GetObjectItemCaseSensitive(args, "argv"); int n = cJSON_GetArraySize(argv);
  char **av = calloc((size_t)n + 1, sizeof *av); int i = 0; const cJSON *x;
  cJSON_ArrayForEach(x, argv) av[i++] = x->valuestring;
  int rc = run_argv(ctx, args, av, res); free(av); return rc;
}
TOOL_FN(tool_run_bash) {
  (void)op;
  const char *command = json_str(args, "command", NULL);
  if (!command || !*command || strlen(command) > 12000) return tool_fail(res, "invalid Bash command");
  char *av[] = {"bash", "-c", (char *)command, NULL};
  return run_argv(ctx, args, av, res);
}
TOOL_FN(tool_run_named) {
  char **av = policy_named_command(OPI(op)->tool, json_str(args, "name", "")); if (!av) return tool_fail(res, "unknown named command");
  int rc = run_argv(ctx, args, av, res); policy_free_argv(av); return rc;
}
