#include "common/time_utils.h"
#include "storage/database.h"
#include "storage/repository.h"

int run_create(const char *task, const char *ref, const char *provider, const char *model, const char *stage, int round,
               const char *request, char id_out[ID_LEN]) {
  id_new("run", id_out);
  return db_exec("INSERT INTO model_runs(id,task_id,model_ref,provider,model,stage,round,status,request,started_at) VALUES(?,?,?,?,?,?,?,'running',?,?)",
                 "ssssssisi", id_out, task, ref, provider, model, stage, (int64_t)round, request, now_ms());
}
int run_finish(const char *id, const char *status, const char *response, const char *error, int64_t p, int64_t c, const char *meta) {
  return db_exec("UPDATE model_runs SET status=?,response=?,error=?,prompt_tokens=?,completion_tokens=?,meta=?,finished_at=? WHERE id=?",
                 "sssiisis", status, response, error, p, c, meta, now_ms(), id);
}
cJSON *run_get(const char *id) { return db_query_one("SELECT * FROM model_runs WHERE id=?", "s", id); }
cJSON *run_list(const char *task, const char *stage) {
  return db_query("SELECT id,model_ref,provider,model,stage,round,status,response,error,prompt_tokens,completion_tokens,meta,started_at,finished_at "
                  "FROM model_runs WHERE task_id=? AND (? IS NULL OR stage=?) ORDER BY started_at,rowid", "sss", task, stage, stage);
}
cJSON *run_find_completed(const char *task, const char *ref, const char *stage, int round) {
  return db_query_one("SELECT * FROM model_runs WHERE task_id=? AND model_ref=? AND stage=? AND round=? AND status='completed' ORDER BY started_at DESC LIMIT 1",
                      "sssi", task, ref, stage, (int64_t)round);
}
cJSON *run_usage_totals(const char *task) {
  return db_query_one("SELECT COALESCE(SUM(prompt_tokens),0) AS prompt_tokens, COALESCE(SUM(completion_tokens),0) AS completion_tokens, COUNT(*) AS runs "
                      "FROM model_runs WHERE task_id=?", "s", task);
}
int round_upsert(const char *task, int no, const char *status, const char *summary) {
  char id[ID_LEN]; id_new("round", id); int64_t t = now_ms();
  return db_exec("INSERT INTO discussion_rounds(id,task_id,round_no,status,summary,started_at,finished_at) VALUES(?,?,?,?,?,?,CASE WHEN ?='completed' THEN ? ELSE NULL END) "
                 "ON CONFLICT(task_id,round_no) DO UPDATE SET status=excluded.status, summary=COALESCE(excluded.summary,summary), finished_at=excluded.finished_at",
                 "ssissisi", id, task, (int64_t)no, status, summary, t, status, t) ;
}
cJSON *rounds_list(const char *task) { return db_query("SELECT round_no,status,summary,started_at,finished_at FROM discussion_rounds WHERE task_id=? ORDER BY round_no", "s", task); }
int revision_upsert(const char *task, const char *ref, const char *irun, const char *rrun, int changed, const char *reason, const char *changes,
                    const char *objections, double conf, const char *ilabel, const char *rlabel) {
  char id[ID_LEN]; id_new("rev", id);
  return db_exec("INSERT INTO position_revisions(id,task_id,model_ref,initial_run_id,revised_run_id,changed,reason,changes,remaining_objections,confidence,initial_label,revised_label,created_at) "
                 "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(task_id,model_ref) DO UPDATE SET revised_run_id=excluded.revised_run_id,changed=excluded.changed,"
                 "reason=excluded.reason,changes=excluded.changes,remaining_objections=excluded.remaining_objections,confidence=excluded.confidence,"
                 "initial_label=excluded.initial_label,revised_label=excluded.revised_label",
                 "sssssisssdssi", id, task, ref, irun, rrun, (int64_t)changed, reason, changes, objections, conf, ilabel, rlabel, now_ms());
}
cJSON *revisions_list(const char *task) {
  return db_query("SELECT model_ref,initial_run_id,revised_run_id,changed,reason,changes,remaining_objections,confidence,initial_label,revised_label FROM position_revisions WHERE task_id=? ORDER BY created_at", "s", task);
}
