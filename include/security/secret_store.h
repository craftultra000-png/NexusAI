#ifndef SEC_SECRET_STORE_H
#define SEC_SECRET_STORE_H
#include <stddef.h>
int secret_store_init(const char *dir);
/* env var (key_env) wins, then secrets/<name>.key. returns 1 when found */
int secret_resolve(const char *name, const char *key_env, char *out, size_t n);
int secret_present(const char *name, const char *key_env);
int secret_set(const char *name, const char *value);
int secret_delete(const char *name);
#endif
