#include "common/string_utils.h"
#include "common/time_utils.h"
#include "storage/database.h"
#include "storage/repository.h"

int conv_create(const char *title, const char *settings, char id_out[ID_LEN]) {
  id_new("conv", id_out); int64_t t = now_ms();
  return db_exec("INSERT INTO conversations(id,title,settings,created_at,updated_at) VALUES(?,?,?,?,?)", "sssii", id_out,
                 title && *title ? title : "محادثة جديدة", settings, t, t);
}
cJSON *conv_list(void) {
  return db_query("SELECT c.id,c.title,c.created_at,c.updated_at,(SELECT COUNT(*) FROM messages m WHERE m.conversation_id=c.id) AS message_count,"
                  "(SELECT COUNT(*) FROM tasks t WHERE t.conversation_id=c.id AND t.status IN ('queued','running','waiting_for_approval','waiting_for_user')) AS active_tasks "
                  "FROM conversations c ORDER BY c.updated_at DESC", "");
}
cJSON *conv_get(const char *id) { return db_query_one("SELECT id,title,settings,created_at,updated_at FROM conversations WHERE id=?", "s", id); }
int conv_rename(const char *id, const char *title) { return db_exec("UPDATE conversations SET title=?,updated_at=? WHERE id=?", "sis", title, now_ms(), id); }
int conv_set_settings(const char *id, const char *json) { return db_exec("UPDATE conversations SET settings=? WHERE id=?", "ss", json, id); }
int conv_delete(const char *id) { return db_exec("DELETE FROM conversations WHERE id=?", "s", id); }
void conv_touch(const char *id) { db_exec("UPDATE conversations SET updated_at=? WHERE id=?", "is", now_ms(), id); }
