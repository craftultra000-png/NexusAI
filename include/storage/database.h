#ifndef STORAGE_DATABASE_H
#define STORAGE_DATABASE_H
#include <cjson/cJSON.h>
#include <stdint.h>
/* One serialized connection. fmt chars: s=const char* (NULL->NULL), i=int64_t, d=double */
int db_open(const char *path);
void db_close(void);
int db_exec(const char *sql, const char *fmt, ...);
int db_exec_script(const char *sql);
cJSON *db_query(const char *sql, const char *fmt, ...);     /* array of objects, never NULL */
cJSON *db_query_one(const char *sql, const char *fmt, ...); /* object or NULL */
int64_t db_last_insert_id(void);
void db_lock(void);
void db_unlock(void);
const char *db_last_error(void);
#endif
