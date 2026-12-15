#include "common/time_utils.h"
#include "storage/database.h"
#include "storage/repository.h"

int task_create(const char *conv, const char *type, const char *prompt, const char *config, char id_out[ID_LEN]) {
  id_new("task", id_out);
  return db_exec("INSERT INTO tasks(id,conversation_id,type,status,prompt,config,created_at) VALUES(?,?,?,'queued',?,?,?)", "sssssi",
                 id_out, conv, type, prompt, config, now_ms());
}
cJSON *task_get(const char *id) { return db_query_one("SELECT * FROM tasks WHERE id=?", "s", id); }
cJSON *task_list_by_conv(const char *conv) {
  return db_query("SELECT id,type,status,stage,prompt,error,created_at,started_at,finished_at FROM tasks WHERE conversation_id=? ORDER BY created_at", "s", conv);
}
cJSON *task_list_by_status(const char *st) { return db_query("SELECT id,conversation_id,type,status,stage,prompt FROM tasks WHERE status=?", "s", st); }
int task_update_status(const char *id, const char *status, const char *stage, const char *error) {
  int64_t t = now_ms();
  return db_exec("UPDATE tasks SET status=?, stage=COALESCE(?,stage), error=COALESCE(?,error),"
                 " started_at=CASE WHEN ?='running' AND started_at IS NULL THEN ? ELSE started_at END,"
                 " finished_at=CASE WHEN ? IN ('completed','failed','cancelled','interrupted') THEN ? ELSE finished_at END WHERE id=?",
                 "ssssisis", status, stage, error, status, t, status, t, id);
}
int task_set_plan(const char *id, const char *json) { return db_exec("UPDATE tasks SET plan=? WHERE id=?", "ss", json, id); }
int task_set_report(const char *id, const char *text) { return db_exec("UPDATE tasks SET report=? WHERE id=?", "ss", text, id); }
int task_set_outcome(const char *id, const char *json) { return db_exec("UPDATE tasks SET outcome=? WHERE id=?", "ss", json, id); }

int64_t event_add(const char *task_id, const char *conv, const char *type, const char *payload) {
  if (db_exec("INSERT INTO task_events(task_id,conversation_id,type,payload,created_at) VALUES(?,?,?,?,?)", "ssssi", task_id, conv, type,
              payload ? payload : "{}", now_ms()) != 0) return -1;
  return db_last_insert_id();
}
cJSON *event_list(const char *task_id, int64_t after, int limit) {
  if (limit <= 0 || limit > 2000) limit = 500;
  return db_query("SELECT seq,task_id,conversation_id,type,payload,created_at FROM task_events WHERE seq>? AND (? IS NULL OR task_id=?) ORDER BY seq LIMIT ?",
                  "issi", after, task_id, task_id, (int64_t)limit);
}
int64_t event_last_seq(void) {
  cJSON *r = db_query_one("SELECT COALESCE(MAX(seq),0) AS m FROM task_events", "");
  int64_t v = 0; if (r) { cJSON *m = cJSON_GetObjectItemCaseSensitive(r, "m"); if (cJSON_IsNumber(m)) v = (int64_t)m->valuedouble; cJSON_Delete(r); }
  return v;
}
