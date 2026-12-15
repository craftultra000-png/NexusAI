#include "common/time_utils.h"
#include "storage/database.h"
#include "storage/repository.h"
#include <string.h>

int source_add(const char *task, const char *url, const char *title, const char *pub, const char *date, const char *snippet, const char *query, char id_out[ID_LEN]) {
  cJSON *ex = db_query_one("SELECT id FROM sources WHERE task_id=? AND url=?", "ss", task, url);
  if (ex) { cJSON *i = cJSON_GetObjectItemCaseSensitive(ex, "id"); if (cJSON_IsString(i)) { strncpy(id_out, i->valuestring, ID_LEN - 1); id_out[ID_LEN - 1] = 0; } cJSON_Delete(ex); return 0; }
  id_new("src", id_out);
  cJSON *c = db_query_one("SELECT COUNT(*) AS n FROM sources WHERE task_id=?", "s", task);
  int64_t ord = 0; if (c) { cJSON *n = cJSON_GetObjectItemCaseSensitive(c, "n"); if (cJSON_IsNumber(n)) ord = (int64_t)n->valuedouble + 1; cJSON_Delete(c); }
  return db_exec("INSERT INTO sources(id,task_id,ord,url,title,publisher,published_at,accessed_at,snippet,query) VALUES(?,?,?,?,?,?,?,?,?,?)", "ssissssiss",
                 id_out, task, ord, url, title, pub, date, now_ms(), snippet, query);
}
cJSON *sources_list(const char *task) { return db_query("SELECT id,ord,url,title,publisher,published_at,accessed_at,snippet,query FROM sources WHERE task_id=? ORDER BY ord", "s", task); }
int run_source_link(const char *run, const char *src) { return db_exec("INSERT OR IGNORE INTO run_sources(run_id,source_id) VALUES(?,?)", "ss", run, src); }
