#include "observability/health_status.h"
#include "core/task_manager.h"
#include "observability/metrics.h"
#include "permissions/approval_manager.h"
#include "providers/provider.h"
#include "server/http_server.h"
#include "storage/database.h"
#include <time.h>

static time_t g_start;
static void init_start(void) __attribute__((constructor));
static void init_start(void) { g_start = time(NULL); }
cJSON *health_json(void) {
  cJSON *o = cJSON_CreateObject(), *db = db_query_one("SELECT 1 AS ok", "");
  cJSON_AddStringToObject(o, "status", db ? "ok" : "degraded"); cJSON_AddStringToObject(o, "version", "0.1.0-beta"); cJSON_AddNumberToObject(o, "protocol", 1);
  cJSON_AddNumberToObject(o, "uptime_s", (double)(time(NULL) - g_start)); cJSON_AddBoolToObject(o, "db_ok", db != NULL);
  cJSON_AddNumberToObject(o, "active_tasks", task_manager_active()); cJSON_AddNumberToObject(o, "pending_approvals", approval_pending_count());
  cJSON_AddNumberToObject(o, "ws_clients", ws_client_count()); cJSON_AddNumberToObject(o, "providers", provider_count());
  cJSON_AddItemToObject(o, "metrics", metrics_json()); cJSON_Delete(db); return o;
}
