#ifndef STORAGE_REPOSITORY_H
#define STORAGE_REPOSITORY_H
/* Repository contract: the only way the rest of the engine touches persistent data.
   List/get functions return cJSON (caller frees) so SQL never leaks out of src/storage. */
#include "common/ids.h"
#include <cjson/cJSON.h>
#include <stdint.h>

/* conversations */
int conv_create(const char *title, const char *settings_json, char id_out[ID_LEN]);
cJSON *conv_list(void);
cJSON *conv_get(const char *id);
int conv_rename(const char *id, const char *title);
int conv_set_settings(const char *id, const char *json);
int conv_delete(const char *id);
void conv_touch(const char *id);

/* messages */
int msg_add(const char *conv_id, const char *role, const char *author, const char *content, const char *task_id,
            const char *meta_json, char id_out[ID_LEN]);
cJSON *msg_list(const char *conv_id);

/* tasks + events */
int task_create(const char *conv_id, const char *type, const char *prompt, const char *config_json, char id_out[ID_LEN]);
cJSON *task_get(const char *id);
cJSON *task_list_by_conv(const char *conv_id);
cJSON *task_list_by_status(const char *status);
int task_update_status(const char *id, const char *status, const char *stage, const char *error);
int task_set_plan(const char *id, const char *json);
int task_set_report(const char *id, const char *text);
int task_set_outcome(const char *id, const char *json);
int64_t event_add(const char *task_id, const char *conv_id, const char *type, const char *payload_json);
cJSON *event_list(const char *task_id, int64_t after, int limit);
int64_t event_last_seq(void);

/* model runs, rounds, revisions */
int run_create(const char *task_id, const char *model_ref, const char *provider, const char *model, const char *stage, int round,
               const char *request_json, char id_out[ID_LEN]);
int run_finish(const char *id, const char *status, const char *response, const char *error, int64_t ptok, int64_t ctok,
               const char *meta_json);
cJSON *run_get(const char *id);
cJSON *run_list(const char *task_id, const char *stage);
cJSON *run_find_completed(const char *task_id, const char *model_ref, const char *stage, int round);
cJSON *run_usage_totals(const char *task_id);
int round_upsert(const char *task_id, int round_no, const char *status, const char *summary_json);
cJSON *rounds_list(const char *task_id);
int revision_upsert(const char *task_id, const char *model_ref, const char *initial_run, const char *revised_run, int changed,
                    const char *reason, const char *changes_json, const char *objections_json, double confidence,
                    const char *initial_label, const char *revised_label);
cJSON *revisions_list(const char *task_id);

/* tool calls + approvals */
int toolcall_create(const char *task_id, const char *run_id, const char *requester, const char *tool, const char *params_json,
                    const char *op_class, char id_out[ID_LEN]);
int toolcall_finish(const char *id, const char *status, const char *result, const char *error, const char *approval_id);
cJSON *toolcall_list(const char *task_id);
cJSON *toolcall_get(const char *id);
int approval_create(const char *task_id, const char *toolcall_id, const char *summary_json, char id_out[ID_LEN]);
cJSON *approval_get(const char *id);
cJSON *approval_list(const char *status);
int approval_decide(const char *id, const char *status);

/* sources */
int source_add(const char *task_id, const char *url, const char *title, const char *publisher, const char *published,
               const char *snippet, const char *query, char id_out[ID_LEN]);
cJSON *sources_list(const char *task_id);
int run_source_link(const char *run_id, const char *source_id);

/* settings, providers, models */
char *setting_get(const char *key, const char *def);
int setting_set(const char *key, const char *value);
int provider_upsert(const char *name, const char *type, const char *base_url, const char *config_json);
int model_upsert(const char *provider, const char *model, const char *display, const char *caps_json);
cJSON *models_list(void);
cJSON *model_get(const char *provider, const char *model);
int model_set_enabled(const char *provider, const char *model, int enabled);
int model_delete(const char *provider, const char *model);
#endif
