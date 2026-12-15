#include "collaboration/collab.h"
#include "common/string_utils.h"
#include "core/event_bus.h"
#include "observability/logger.h"

int collab_run(task_ctx_t *t) {
  if (stage_preflight(t) == 1) return 0;
  if (cancel_is(&t->cancel)) return -1;
  stage_research(t);
  if (cancel_is(&t->cancel)) return -1;
  if (stage_independent(t) != 0) return -1;
  int rounds = 0;
  if (active_models(t) >= 2) { if (stage_discussion(t, &rounds) != 0) return -1; }
  else event_publish(t->task_id, t->conv_id, "note", cJSON_Parse("{\"message\":\"only one model remained; the discussion was skipped\"}"));
  if (cancel_is(&t->cancel)) return -1;
  stage_revision(t);
  if (cancel_is(&t->cancel)) return -1;
  return stage_final_report(t, rounds);
}
