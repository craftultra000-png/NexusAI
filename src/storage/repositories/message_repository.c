#include "common/time_utils.h"
#include "storage/database.h"
#include "storage/repository.h"

int msg_add(const char *conv, const char *role, const char *author, const char *content, const char *task_id, const char *meta,
            char id_out[ID_LEN]) {
  id_new("msg", id_out);
  int rc = db_exec("INSERT INTO messages(id,conversation_id,role,author,content,task_id,meta,created_at) VALUES(?,?,?,?,?,?,?,?)", "sssssssi",
                   id_out, conv, role, author, content, task_id, meta, now_ms());
  if (rc == 0) conv_touch(conv);
  return rc;
}
cJSON *msg_list(const char *conv) {
  return db_query("SELECT id,role,author,content,task_id,meta,created_at FROM messages WHERE conversation_id=? ORDER BY created_at,rowid", "s", conv);
}
