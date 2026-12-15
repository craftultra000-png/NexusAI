#include "common/string_utils.h"
#include <stdlib.h>
#include "common/time_utils.h"
#include "storage/database.h"
#include "storage/repository.h"

char *setting_get(const char *key, const char *def) {
  cJSON *r = db_query_one("SELECT value FROM settings WHERE key=?", "s", key);
  char *out = NULL;
  if (r) { cJSON *v = cJSON_GetObjectItemCaseSensitive(r, "value"); if (cJSON_IsString(v)) out = str_dup(v->valuestring); cJSON_Delete(r); }
  return out ? out : str_dup(def);
}
int setting_set(const char *key, const char *value) {
  return db_exec("INSERT INTO settings(key,value) VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value", "ss", key, value);
}
int provider_upsert(const char *name, const char *type, const char *base_url, const char *config) {
  return db_exec("INSERT INTO providers(name,type,base_url,enabled,config) VALUES(?,?,?,1,?) ON CONFLICT(name) DO UPDATE SET type=excluded.type,base_url=excluded.base_url,config=excluded.config",
                 "ssss", name, type, base_url, config);
}
int model_upsert(const char *provider, const char *model, const char *display, const char *caps) {
  char *id = str_fmt("%s/%s", provider, model);
  int rc = db_exec("INSERT INTO models(id,provider,model,display_name,enabled,capabilities,added_at) VALUES(?,?,?,?,1,?,?) "
                   "ON CONFLICT(id) DO UPDATE SET display_name=COALESCE(excluded.display_name,display_name), capabilities=COALESCE(excluded.capabilities,capabilities)",
                   "sssssi", id, provider, model, display, caps, now_ms());
  free(id); return rc;
}
cJSON *models_list(void) { return db_query("SELECT id,provider,model,display_name,enabled,capabilities FROM models ORDER BY provider,rowid", ""); }
cJSON *model_get(const char *provider, const char *model) {
  char *id = str_fmt("%s/%s", provider, model);
  cJSON *r = db_query_one("SELECT id,provider,model,display_name,enabled,capabilities FROM models WHERE id=?", "s", id);
  free(id); return r;
}
int model_set_enabled(const char *provider, const char *model, int enabled) {
  char *id = str_fmt("%s/%s", provider, model);
  int rc = db_exec("UPDATE models SET enabled=? WHERE id=?", "is", (int64_t)(enabled ? 1 : 0), id);
  free(id); return rc;
}
int model_delete(const char *provider, const char *model) {
  char *id = str_fmt("%s/%s", provider, model);
  int rc = db_exec("DELETE FROM models WHERE id=?", "s", id);
  free(id); return rc;
}
