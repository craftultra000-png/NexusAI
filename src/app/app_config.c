#include "app/app_config.h"
#include "common/string_utils.h"
#include <cjson/cJSON.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static app_config_t g_cfg;
const app_config_t *app_config(void) { return &g_cfg; }

char *app_config_read_file(const char *name) {
  char p[900]; snprintf(p, sizeof p, "%s/%s.json", g_cfg.config_dir, name);
  char *t = file_read_all(p, NULL, 1 << 20); if (t) return t;
  snprintf(p, sizeof p, "%s/%s.example.json", g_cfg.config_dir, name);
  return file_read_all(p, NULL, 1 << 20);
}
static int geti(cJSON *o, const char *k, int d) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(v) ? (int)v->valuedouble : d; }
static void gets_(cJSON *o, const char *k, char *dst, size_t n) { cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); if (cJSON_IsString(v)) str_copy(dst, n, v->valuestring); }

int app_config_load(app_config_t *c, const char *root) {
  memset(c, 0, sizeof *c);
  char real[PATH_MAX]; str_copy(c->root, sizeof c->root, realpath(root, real) ? real : root);
  snprintf(c->config_dir, sizeof c->config_dir, "%s/config", c->root);
  snprintf(c->data_dir, sizeof c->data_dir, "%s/data", c->root);
  snprintf(c->logs_dir, sizeof c->logs_dir, "%s/logs", c->root);
  snprintf(c->web_dir, sizeof c->web_dir, "%s/web", c->root);
  snprintf(c->migrations_dir, sizeof c->migrations_dir, "%s/migrations", c->root);
  str_copy(c->bind_addr, sizeof c->bind_addr, "127.0.0.1");
  c->port = 8765; c->soft_round_limit = 3; c->hard_round_ceiling = 0; c->max_models = 8; c->approval_timeout_s = 600;
  c->max_tool_steps = 8; c->context_max_chars = 60000; c->max_body_bytes = 8 * 1024 * 1024; c->max_conns = 64; c->log_level = 1; c->log_stderr = 1;
  g_cfg = *c;
  char *txt = app_config_read_file("app");
  if (txt) {
    cJSON *j = cJSON_Parse(txt); free(txt);
    if (j) {
      c->port = geti(j, "port", c->port); c->soft_round_limit = geti(j, "soft_round_limit", c->soft_round_limit);
      c->hard_round_ceiling = geti(j, "hard_round_ceiling", c->hard_round_ceiling); c->max_models = geti(j, "max_models", c->max_models);
      c->approval_timeout_s = geti(j, "approval_timeout_s", c->approval_timeout_s); c->max_tool_steps = geti(j, "max_tool_steps", c->max_tool_steps);
      c->context_max_chars = geti(j, "context_max_chars", c->context_max_chars); c->max_conns = geti(j, "max_connections", c->max_conns);
      c->log_level = geti(j, "log_level", c->log_level); c->log_stderr = geti(j, "log_stderr", c->log_stderr);
      gets_(j, "data_dir", c->data_dir, sizeof c->data_dir);
      cJSON_Delete(j);
    }
  }
  const char *e;
  if ((e = getenv("AIP_PORT")) && atoi(e) > 0) c->port = atoi(e);
  if ((e = getenv("AIP_DATA_DIR")) && *e) str_copy(c->data_dir, sizeof c->data_dir, e);
  if (c->data_dir[0] != '/') { char t[700]; snprintf(t, sizeof t, "%s/%s", c->root, c->data_dir); str_copy(c->data_dir, sizeof c->data_dir, t); }
  e = getenv("HOME");
  if (e && *e && realpath(e, real)) str_copy(c->home_dir, sizeof c->home_dir, real);
  else str_copy(c->home_dir, sizeof c->home_dir, c->root);
  snprintf(c->db_path, sizeof c->db_path, "%s/database/app.sqlite", c->data_dir);
  snprintf(c->workspace, sizeof c->workspace, "%s/workspace", c->data_dir);
  snprintf(c->secrets_dir, sizeof c->secrets_dir, "%s/secrets", c->data_dir);
  g_cfg = *c;
  return 0;
}
