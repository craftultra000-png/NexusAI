#include "server/http_types.h"
#include <string.h>

static const struct { const char *method, *pattern; api_handler_fn fn; } R[] = {
  {"GET", "/api/session", h_session}, {"POST", "/api/session/rotate", h_session_rotate}, {"GET", "/api/health", h_health}, {"GET", "/api/events", h_events},
  {"GET", "/api/settings", h_settings_get}, {"PUT", "/api/settings", h_settings_put}, {"POST", "/api/shutdown", h_shutdown},
  {"GET", "/api/tools", h_tools}, {"GET", "/api/workspace", h_workspace},
  {"GET", "/api/conversations", h_conv_list}, {"POST", "/api/conversations", h_conv_create}, {"GET", "/api/conversations/:id", h_conv_get},
  {"GET", "/api/conversations/:id/export", h_conv_export},
  {"PATCH", "/api/conversations/:id", h_conv_rename}, {"DELETE", "/api/conversations/:id", h_conv_delete},
  {"POST", "/api/conversations/:id/messages", h_send_message_conv}, {"POST", "/api/messages", h_send_message},
  {"GET", "/api/tasks/:id", h_task_get}, {"POST", "/api/tasks/:id/stop", h_task_stop}, {"POST", "/api/tasks/:id/continue", h_task_continue},
  {"POST", "/api/tasks/:id/resume", h_task_resume}, {"POST", "/api/tasks/:id/outcome", h_task_outcome}, {"GET", "/api/tasks/:id/events", h_task_events},
  {"GET", "/api/tasks/:id/comparison", h_task_comparison},
  {"GET", "/api/tool_calls/:id", h_tool_call_get},
  {"GET", "/api/providers", h_providers}, {"PUT", "/api/providers/:name/key", h_provider_key_put}, {"DELETE", "/api/providers/:name/key", h_provider_key_delete},
  {"POST", "/api/providers/:name/discover", h_provider_discover}, {"POST", "/api/models", h_model_add}, {"POST", "/api/models/update", h_model_update},
  {"POST", "/api/models/delete", h_model_delete}, {"POST", "/api/models/test", h_model_test},
  {"GET", "/api/approvals", h_approvals}, {"POST", "/api/approvals/:id", h_approval_decide},
};
static int match(const char *pat, const char *path, char params[][96]) {
  int np = 0;
  while (*pat && *path) {
    if (*pat == '/') { if (*path != '/') return 0; pat++; path++; continue; }
    if (*pat == ':') {
      pat++; while (*pat && *pat != '/') pat++;
      size_t l = strcspn(path, "/"); if (l == 0 || l >= 96 || np >= 4) return 0; memcpy(params[np], path, l); params[np][l] = 0; np++; path += l; continue;
    }
    size_t l = strcspn(pat, "/"), pl = strcspn(path, "/"); if (l != pl || strncmp(pat, path, l)) return 0; pat += l; path += l;
  }
  return *pat == 0 && *path == 0;
}
int api_route(const http_request_t *rq, http_response_t *rs) {
  char params[4][96]; int path_known = 0;
  for (size_t i = 0; i < sizeof R / sizeof R[0]; i++) {
    if (!match(R[i].pattern, rq->path, params)) continue;
    path_known = 1; if (strcmp(R[i].method, rq->method)) continue;
    return R[i].fn(rq, params, rs) , 1;
  }
  if (path_known) { resp_error(rs, 405, "method_not_allowed", "method not allowed for this route"); return 1; }
  return 0;
}
