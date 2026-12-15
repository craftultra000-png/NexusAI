#include "storage/migrations.h"
#include "common/string_utils.h"
#include "common/time_utils.h"
#include "observability/logger.h"
#include "storage/database.h"
#include <dirent.h>
#include <stdlib.h>
#include <string.h>

static int cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
int migrations_apply(const char *dir) {
  if (db_exec_script("CREATE TABLE IF NOT EXISTS schema_migrations(version TEXT PRIMARY KEY, applied_at INTEGER NOT NULL);") != 0) return -1;
  DIR *d = opendir(dir); if (!d) { LOGE(LOG_ENGINE, "migrations dir missing: %s", dir); return -1; }
  char *names[128]; int n = 0; struct dirent *e;
  while ((e = readdir(d)) != NULL && n < 128) if (str_ends(e->d_name, ".sql")) names[n++] = str_dup(e->d_name);
  closedir(d); qsort(names, (size_t)n, sizeof *names, cmp);
  int rc = 0;
  for (int i = 0; i < n; i++) {
    cJSON *row = db_query_one("SELECT version FROM schema_migrations WHERE version=?", "s", names[i]);
    if (row) { cJSON_Delete(row); continue; }
    char p[1100]; snprintf(p, sizeof p, "%s/%s", dir, names[i]);
    char *sql = file_read_all(p, NULL, 1 << 20);
    if (!sql) { LOGE(LOG_ENGINE, "cannot read migration %s", p); rc = -1; break; }
    db_lock();
    int ok = db_exec_script("BEGIN;") == 0 && db_exec_script(sql) == 0 &&
             db_exec("INSERT INTO schema_migrations(version,applied_at) VALUES(?,?)", "si", names[i], (int64_t)now_ms()) == 0;
    if (ok) db_exec_script("COMMIT;"); else { db_exec_script("ROLLBACK;"); rc = -1; }
    db_unlock(); free(sql);
    if (!ok) { LOGE(LOG_ENGINE, "migration failed: %s", names[i]); break; }
    LOGI(LOG_ENGINE, "applied migration %s", names[i]);
  }
  for (int i = 0; i < n; i++) free(names[i]);
  return rc;
}
