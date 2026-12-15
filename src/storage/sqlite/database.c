#include "storage/database.h"
#include "common/string_utils.h"
#include "observability/logger.h"
#include <pthread.h>
#include <sqlite3.h>
#include <stdarg.h>
#include <string.h>

static sqlite3 *g_db;
static pthread_mutex_t g_mu;
static void init_mu(void) __attribute__((constructor));
static void init_mu(void) {
  pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(&g_mu, &a);
}
static int64_t g_last_id;

void db_lock(void) { pthread_mutex_lock(&g_mu); }
void db_unlock(void) { pthread_mutex_unlock(&g_mu); }
const char *db_last_error(void) { return g_db ? sqlite3_errmsg(g_db) : "db closed"; }

int db_open(const char *path) {
  char dir[1024]; str_copy(dir, sizeof dir, path);
  char *sl = strrchr(dir, '/'); if (sl) { *sl = 0; mkdir_p(dir, 0700); }
  if (sqlite3_open_v2(path, &g_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, NULL) != SQLITE_OK) return -1;
  sqlite3_busy_timeout(g_db, 5000);
  sqlite3_exec(g_db, "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON;", NULL, NULL, NULL);
  return 0;
}
void db_close(void) { db_lock(); if (g_db) { sqlite3_close(g_db); g_db = NULL; } db_unlock(); }

int db_exec_script(const char *sql) {
  db_lock(); char *err = NULL;
  int rc = sqlite3_exec(g_db, sql, NULL, NULL, &err);
  if (rc != SQLITE_OK) { LOGE(LOG_ENGINE, "sql script failed: %s", err ? err : "?"); sqlite3_free(err); }
  db_unlock(); return rc == SQLITE_OK ? 0 : -1;
}
static void bind_all(sqlite3_stmt *st, const char *fmt, va_list ap) {
  int idx = 1;
  for (const char *p = fmt; p && *p; p++, idx++) {
    if (*p == 's') { const char *s = va_arg(ap, const char *); if (s) sqlite3_bind_text(st, idx, s, -1, SQLITE_TRANSIENT); else sqlite3_bind_null(st, idx); }
    else if (*p == 'i') sqlite3_bind_int64(st, idx, va_arg(ap, int64_t));
    else if (*p == 'd') sqlite3_bind_double(st, idx, va_arg(ap, double));
  }
}
static int vexec(const char *sql, const char *fmt, va_list ap) {
  db_lock(); sqlite3_stmt *st = NULL; int rc = -1;
  if (sqlite3_prepare_v2(g_db, sql, -1, &st, NULL) == SQLITE_OK) {
    bind_all(st, fmt, ap);
    int s; while ((s = sqlite3_step(st)) == SQLITE_ROW) {}
    if (s == SQLITE_DONE) { rc = 0; g_last_id = sqlite3_last_insert_rowid(g_db); }
    else LOGE(LOG_ENGINE, "db exec failed: %s", sqlite3_errmsg(g_db));
    sqlite3_finalize(st);
  } else LOGE(LOG_ENGINE, "db prepare failed: %s | %.120s", sqlite3_errmsg(g_db), sql);
  db_unlock(); return rc;
}
int db_exec(const char *sql, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = vexec(sql, fmt, ap); va_end(ap); return r; }
int64_t db_last_insert_id(void) { return g_last_id; }

static cJSON *vquery(const char *sql, const char *fmt, va_list ap) {
  cJSON *arr = cJSON_CreateArray();
  db_lock(); sqlite3_stmt *st = NULL;
  if (sqlite3_prepare_v2(g_db, sql, -1, &st, NULL) == SQLITE_OK) {
    bind_all(st, fmt, ap);
    while (sqlite3_step(st) == SQLITE_ROW) {
      int n = sqlite3_column_count(st); cJSON *o = cJSON_CreateObject();
      for (int i = 0; i < n; i++) {
        const char *name = sqlite3_column_name(st, i);
        switch (sqlite3_column_type(st, i)) {
          case SQLITE_INTEGER: cJSON_AddNumberToObject(o, name, (double)sqlite3_column_int64(st, i)); break;
          case SQLITE_FLOAT: cJSON_AddNumberToObject(o, name, sqlite3_column_double(st, i)); break;
          case SQLITE_TEXT: cJSON_AddStringToObject(o, name, (const char *)sqlite3_column_text(st, i)); break;
          default: cJSON_AddNullToObject(o, name);
        }
      }
      cJSON_AddItemToArray(arr, o);
    }
    sqlite3_finalize(st);
  } else LOGE(LOG_ENGINE, "db query prepare failed: %s | %.120s", sqlite3_errmsg(g_db), sql);
  db_unlock(); return arr;
}
cJSON *db_query(const char *sql, const char *fmt, ...) { va_list ap; va_start(ap, fmt); cJSON *r = vquery(sql, fmt, ap); va_end(ap); return r; }
cJSON *db_query_one(const char *sql, const char *fmt, ...) {
  va_list ap; va_start(ap, fmt); cJSON *arr = vquery(sql, fmt, ap); va_end(ap);
  cJSON *first = cJSON_GetArrayItem(arr, 0), *out = NULL;
  if (first) { out = cJSON_Duplicate(first, 1); }
  cJSON_Delete(arr); return out;
}
