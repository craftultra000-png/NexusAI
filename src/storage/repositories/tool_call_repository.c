#include "common/time_utils.h"
#include "storage/database.h"
#include "storage/repository.h"

int toolcall_create(const char *task, const char *run, const char *req, const char *tool, const char *params, const char *op, char id_out[ID_LEN]) {
  id_new("tcall", id_out);
  return db_exec("INSERT INTO tool_calls(id,task_id,run_id,requester,tool,params,op_class,status,started_at) VALUES(?,?,?,?,?,?,?,'running',?)",
                 "sssssssi", id_out, task, run, req, tool, params, op, now_ms());
}
int toolcall_finish(const char *id, const char *status, const char *result, const char *error, const char *approval) {
  return db_exec("UPDATE tool_calls SET status=?,result=?,error=?,approval_id=COALESCE(?,approval_id),finished_at=? WHERE id=?", "ssssis", status, result, error, approval, now_ms(), id);
}
cJSON *toolcall_list(const char *task) {
  return db_query("SELECT id,requester,tool,params,op_class,approval_id,status,error,substr(result,1,600) AS result,started_at,finished_at FROM tool_calls WHERE task_id=? ORDER BY started_at,rowid", "s", task);
}
cJSON *toolcall_get(const char *id) {
  return db_query_one("SELECT id,tool,params,status,error,result,started_at,finished_at FROM tool_calls WHERE id=?", "s", id);
}
int approval_create(const char *task, const char *call, const char *summary, char id_out[ID_LEN]) {
  id_new("appr", id_out);
  return db_exec("INSERT INTO tool_approvals(id,task_id,tool_call_id,summary,status,created_at) VALUES(?,?,?,?,'pending',?)", "ssssi", id_out, task, call, summary, now_ms());
}
cJSON *approval_get(const char *id) { return db_query_one("SELECT * FROM tool_approvals WHERE id=?", "s", id); }
cJSON *approval_list(const char *status) {
  return db_query("SELECT id,task_id,tool_call_id,summary,status,created_at,decided_at FROM tool_approvals WHERE (? IS NULL OR status=?) ORDER BY created_at DESC LIMIT 200", "ss", status, status);
}
int approval_decide(const char *id, const char *status) {
  return db_exec("UPDATE tool_approvals SET status=?,decided_at=? WHERE id=? AND status='pending'", "sis", status, now_ms(), id);
}
