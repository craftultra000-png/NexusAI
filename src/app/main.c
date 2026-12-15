#include "app/app_config.h"
#include "common/cancel.h"
#include "common/string_utils.h"
#include "core/engine.h"
#include "core/event_bus.h"
#include "core/shutdown.h"
#include "observability/logger.h"
#include "protocol/json_codec.h"
#include "providers/http_client.h"
#include "security/local_access_control.h"
#include "security/path_guard.h"
#include "security/secret_store.h"
#include "server/http_server.h"
#include "storage/database.h"
#include "storage/migrations.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define VERSION "0.1.0-beta"
static void ws_cb(const char *line, void *ctx) { (void)ctx; ws_broadcast(line); }

int main(int argc, char **argv) {
  const char *root = "."; int port_override = 0, new_token = 0;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--root") && i + 1 < argc) root = argv[++i];
    else if (!strcmp(argv[i], "--port") && i + 1 < argc) port_override = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--new-token")) new_token = 1;
    else if (!strcmp(argv[i], "--version")) { printf("ai-collab-engine %s\n", VERSION); return 0; }
    else { printf("usage: %s [--root DIR] [--port N] [--new-token] [--version]\n", argv[0]); return !strcmp(argv[i], "--help") ? 0 : 2; }
  }
  app_config_t cfg; app_config_load(&cfg, root); if (port_override > 0) cfg.port = port_override;
  const char *dirs[] = {"database", "workspace", "workspace/tasks", "workspace/user_files", "secrets", "backups"};
  for (size_t i = 0; i < sizeof dirs / sizeof dirs[0]; i++) { char p[900]; snprintf(p, sizeof p, "%s/%s", cfg.data_dir, dirs[i]); mkdir_p(p, 0700); }
  if (log_init(cfg.logs_dir, (log_lvl_t)cfg.log_level, cfg.log_stderr) != 0) { fprintf(stderr, "cannot open the log directory %s\n", cfg.logs_dir); return 1; }
  LOGI(LOG_ENGINE, "starting ai-collab-engine %s (root=%s)", VERSION, cfg.root);
  if (new_token) { char tp[900]; snprintf(tp, sizeof tp, "%s/session.token", cfg.secrets_dir); unlink(tp); }
  if (secret_store_init(cfg.secrets_dir) != 0 || lac_init(cfg.secrets_dir, cfg.port) != 0) { LOGE(LOG_ENGINE, "cannot initialise the secret store"); return 1; }
  if (path_guard_init(cfg.workspace) != 0) { LOGE(LOG_ENGINE, "cannot initialise the workspace"); return 1; }
  if (db_open(cfg.db_path) != 0) { LOGE(LOG_ENGINE, "cannot open the database %s", cfg.db_path); return 1; }
  if (migrations_apply(cfg.migrations_dir) != 0) { LOGE(LOG_ENGINE, "database migration failed"); return 1; }
  if (http_global_init() != 0) { LOGE(LOG_ENGINE, "libcurl initialisation failed"); return 1; }
  app_config_t *live = (app_config_t *)app_config(); *live = cfg;
  engine_init(); event_subscribe(ws_cb, NULL); shutdown_install_handlers();
  printf("AI Collaboration Platform %s\nOpen in Chrome:  http://%s:%d/?token=%s\nStop with Ctrl+C (running tasks are marked interrupted and can be resumed).\n", VERSION, cfg.bind_addr, cfg.port, lac_token());
  fflush(stdout);
  int rc = http_server_start(&cfg);
  LOGI(LOG_ENGINE, "shutting down");
  global_stop_set(); engine_shutdown(); db_close(); http_global_cleanup(); log_close();
  return rc == 0 ? 0 : 1;
}
