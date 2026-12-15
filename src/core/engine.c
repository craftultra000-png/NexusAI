#include "core/engine.h"
#include "conversation/conversation_service.h"
#include "core/event_bus.h"
#include "core/task_manager.h"
#include "core/task_state.h"
#include "observability/logger.h"
#include "permissions/policy_engine.h"
#include "protocol/json_codec.h"
#include "providers/provider.h"
#include "research/research.h"
#include "storage/repository.h"
#include "tools/tool.h"
#include <stdio.h>
#include <string.h>

int engine_init(void) {
  event_bus_init(); task_manager_init();
  if (provider_registry_load() != 0) LOGW(LOG_ENGINE, "no providers loaded");
  tool_registry_init(); policy_load(); research_config_load();
  task_manager_recover();
  return 0;
}
int engine_send_message(const cJSON *body, cJSON **result, char *err, size_t en) {
  if (conversation_submit(body, result, err, en) != 0) return -1;
  const char *tid = json_str(*result, "task_id", "");
  if (task_manager_start(tid, err, en) != 0) {
    task_update_status(tid, "failed", NULL, err);
    cJSON_Delete(*result); *result = NULL; return -1;
  }
  return 0;
}
int engine_stop_task(const char *id) { return task_manager_stop(id); }
int engine_stop_task_scoped(const char *id, const char *model_ref, cJSON **result) { return task_manager_stop_scoped(id, model_ref, result); }
int engine_decide(const char *id, int d) { return task_manager_decide(id, d); }
int engine_resume_task(const char *id, char *err, size_t en) {
  cJSON *t = task_get(id); if (!t) { snprintf(err, en, "task not found"); return -1; }
  int ok = task_state_can_resume(json_str(t, "status", "")); cJSON_Delete(t);
  if (!ok) { snprintf(err, en, "only interrupted or failed tasks can be resumed"); return -1; }
  task_update_status(id, "queued", "resuming", NULL);
  return task_manager_start(id, err, en);
}
void engine_shutdown(void) { task_manager_shutdown(8000); }
