#include "conversation/conversation_service.h"
#include "app/app_config.h"
#include "common/string_utils.h"
#include "protocol/json_codec.h"
#include "protocol/request_validator.h"
#include "providers/provider.h"
#include "storage/repository.h"
#include <stdlib.h>
#include <string.h>

int conversation_submit(const cJSON *body, cJSON **result, char *err, size_t en) {
  if (validate_send_message(body, app_config()->max_models, err, en) != 0) return -1;
  const cJSON *models = cJSON_GetObjectItemCaseSensitive(body, "models"), *m; int n = cJSON_GetArraySize(models);
  cJSON_ArrayForEach(m, models) {
    const char *p = json_str(m, "provider", ""), *mo = json_str(m, "model", "");
    if (!provider_find(p)) { snprintf(err, en, "unknown provider: %s", p); return -1; }
    cJSON *row = model_get(p, mo); if (!row) { snprintf(err, en, "unknown model: %s/%s (add it first)", p, mo); return -1; }
    int enabled = json_int(row, "enabled", 1); cJSON_Delete(row);
    if (!enabled) { snprintf(err, en, "model is disabled: %s/%s", p, mo); return -1; }
    if (!provider_has_key(p)) { snprintf(err, en, "no API key configured for provider %s", p); return -1; }
  }
  const char *content = json_str(body, "content", ""), *mode = json_str(body, "mode", "auto"); char conv[ID_LEN] = "";
  const char *cid = json_str(body, "conversation_id", NULL);
  if (cid && *cid) { cJSON *c = conv_get(cid); if (!c) { snprintf(err, en, "conversation not found"); return -1; } cJSON_Delete(c); str_copy(conv, sizeof conv, cid); }
  else { char *title = str_truncate_dup(content, 48); char *nl = strchr(title, '\n'); if (nl) *nl = 0; char *cut = strstr(title, "\n..."); if (cut) *cut = 0; conv_create(title, NULL, conv); free(title); }
  char mid[ID_LEN]; msg_add(conv, "user", NULL, content, NULL, NULL, mid);
  const char *type = n == 1 ? "chat" : (!strcmp(mode, "coding") ? "coding_split" : "collaborative");
  cJSON *cfg = cJSON_CreateObject(); cJSON_AddItemToObject(cfg, "models", cJSON_Duplicate(models, 1)); cJSON_AddStringToObject(cfg, "mode", mode);
  cJSON *opt = json_obj(body, "options"); cJSON *o = opt ? cJSON_Duplicate(opt, 1) : cJSON_CreateObject();
  if (!strcmp(mode, "coding") && !cJSON_GetObjectItemCaseSensitive(o, "tools")) cJSON_AddBoolToObject(o, "tools", 1);
  cJSON_AddItemToObject(cfg, "options", o); cJSON_AddStringToObject(cfg, "user_message_id", mid);
  char *cj = json_dump(cfg); cJSON_Delete(cfg); char tid[ID_LEN];
  if (task_create(conv, type, content, cj, tid) != 0) { free(cj); snprintf(err, en, "could not create the task"); return -1; }
  free(cj);
  cJSON *r = cJSON_CreateObject(); cJSON_AddStringToObject(r, "conversation_id", conv); cJSON_AddStringToObject(r, "message_id", mid);
  cJSON_AddStringToObject(r, "task_id", tid); cJSON_AddStringToObject(r, "type", type); *result = r; return 0;
}
