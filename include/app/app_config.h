#ifndef APP_CONFIG_H
#define APP_CONFIG_H
typedef struct {
  char root[512], config_dir[640], data_dir[640], db_path[700], workspace[700], home_dir[700], secrets_dir[700], logs_dir[640];
  char web_dir[640], migrations_dir[640], bind_addr[64];
  int port, soft_round_limit, hard_round_ceiling, max_models, approval_timeout_s, max_tool_steps;
  int context_max_chars, max_body_bytes, max_conns, log_level, log_stderr;
} app_config_t;
int app_config_load(app_config_t *c, const char *root);
const app_config_t *app_config(void);
/* loads config/<name>.json, falling back to config/<name>.example.json; caller frees */
char *app_config_read_file(const char *name);
#endif
