#include "security/secret_store.h"
#include "common/string_utils.h"
#include "security/redaction.h"
#include <ctype.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char g_dir[512];

static int name_ok(const char *n) {
  if (!n || !*n || strlen(n) > 48) return 0;
  for (; *n; n++) if (!(islower((unsigned char)*n) || isdigit((unsigned char)*n) || *n == '_' || *n == '-')) return 0;
  return 1;
}
static void path_for(const char *name, char *out, size_t n) { snprintf(out, n, "%s/%s.key", g_dir, name); }

int secret_store_init(const char *dir) {
  str_copy(g_dir, sizeof g_dir, dir);
  if (mkdir_p(dir, 0700) != 0) return -1;
  chmod(dir, 0700);
  DIR *d = opendir(dir); if (!d) return 0;
  struct dirent *e;
  while ((e = readdir(d)) != NULL) {
    if (!str_ends(e->d_name, ".key")) continue;
    char p[800]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    char *v = file_read_all(p, NULL, 4096);
    if (v) { redaction_register(str_trim(v)); free(v); }
  }
  closedir(d); return 0;
}
int secret_resolve(const char *name, const char *key_env, char *out, size_t n) {
  if (key_env && *key_env) {
    const char *e = getenv(key_env);
    if (e && *e) { str_copy(out, n, e); redaction_register(out); return 1; }
  }
  if (!name_ok(name)) return 0;
  char p[800]; path_for(name, p, sizeof p);
  char *v = file_read_all(p, NULL, 4096); if (!v) return 0;
  char *t = str_trim(v);
  if (!*t) { free(v); return 0; }
  str_copy(out, n, t); free(v); redaction_register(out); return 1;
}
int secret_present(const char *name, const char *key_env) { char tmp[600]; return secret_resolve(name, key_env, tmp, sizeof tmp); }
int secret_set(const char *name, const char *value) {
  if (!name_ok(name) || !value) return -1;
  size_t l = strlen(value); if (l < 8 || l > 512) return -1;
  for (size_t i = 0; i < l; i++) if (isspace((unsigned char)value[i]) || iscntrl((unsigned char)value[i])) return -1;
  char p[800]; path_for(name, p, sizeof p);
  if (file_write_all(p, value, l, 0600) != 0) return -1;
  chmod(p, 0600); redaction_register(value); return 0;
}
int secret_delete(const char *name) {
  if (!name_ok(name)) return -1;
  char p[800]; path_for(name, p, sizeof p); return unlink(p);
}
