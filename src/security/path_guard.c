#include "security/path_guard.h"
#include "common/string_utils.h"
#include <errno.h>
#include <fnmatch.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static char g_ws[PATH_MAX];
static _Thread_local char g_scope[PATH_MAX];
static char *g_denied[32];
static int g_nden = 0;

int path_guard_init(const char *workspace) {
  if (mkdir_p(workspace, 0700) != 0) return -1;
  return realpath(workspace, g_ws) ? 0 : -1;
}
void path_guard_set_denied(const char **p, int n) {
  for (int i = 0; i < g_nden; i++) free(g_denied[i]);
  g_nden = 0;
  for (int i = 0; i < n && i < 32; i++) g_denied[g_nden++] = str_dup(p[i]);
}
const char *path_guard_workspace(void) { return g_scope[0] ? g_scope : g_ws; }
int path_guard_scope_enter(const char *root, char *err, size_t errn) {
  char real[PATH_MAX]; struct stat st;
  if (!root || !*root || !realpath(root, real) || stat(real, &st) != 0 || !S_ISDIR(st.st_mode)) {
    snprintf(err, errn, "environment root is unavailable"); return -1;
  }
  str_copy(g_scope, sizeof g_scope, real); return 0;
}
void path_guard_scope_leave(void) { g_scope[0] = 0; }

static int inside(const char *real) {
  const char *root = path_guard_workspace(); size_t l = strlen(root);
  return strncmp(real, root, l) == 0 && (real[l] == '/' || real[l] == 0);
}
static int denied_component(const char *real) {
  const char *rel = real + strlen(path_guard_workspace());
  char tmp[PATH_MAX]; str_copy(tmp, sizeof tmp, rel);
  char *sv = NULL; for (char *tok = strtok_r(tmp, "/", &sv); tok; tok = strtok_r(NULL, "/", &sv))
    for (int i = 0; i < g_nden; i++) if (fnmatch(g_denied[i], tok, 0) == 0) return 1;
  return 0;
}
int path_guard_resolve(const char *up, int must_exist, char out[PATH_MAX], char *err, size_t en) {
  const char *root = path_guard_workspace();
  if (!root[0]) { snprintf(err, en, "workspace not initialised"); return -1; }
  if (!up || !*up || strlen(up) > 1000) { snprintf(err, en, "invalid path"); return -1; }
  for (const char *c = up; *c; c++) if ((unsigned char)*c < 32) { snprintf(err, en, "invalid characters in path"); return -1; }
  char cand[PATH_MAX * 2];
  if (up[0] == '/') str_copy(cand, sizeof cand, up); else snprintf(cand, sizeof cand, "%s/%s", root, up);
  if (strstr(cand, "/../") || str_ends(cand, "/..")) { snprintf(err, en, "path traversal is not allowed"); return -1; }
  if (up[0] == '/') {   /* absolute path outside the workspace: refuse uniformly, never reveal whether it exists */
    size_t wl = strlen(root); char rp[PATH_MAX];
    if (!(strncmp(cand, root, wl) == 0 && (cand[wl] == '/' || cand[wl] == 0)) && !(realpath(cand, rp) && inside(rp))) { snprintf(err, en, "path is outside the workspace"); return -1; }
  }
  char real[PATH_MAX];
  if (realpath(cand, real)) {
    if (!inside(real)) { snprintf(err, en, "path is outside the workspace"); return -1; }
    if (denied_component(real)) { snprintf(err, en, "path is protected by policy"); return -1; }
    str_copy(out, PATH_MAX, real); return 0;
  }
  if (must_exist) { snprintf(err, en, "path does not exist"); return -1; }
  /* find deepest existing ancestor */
  char work[PATH_MAX * 2]; str_copy(work, sizeof work, cand);
  char rest[PATH_MAX] = "";
  for (;;) {
    char *slash = strrchr(work, '/'); if (!slash || slash == work) { snprintf(err, en, "path is outside the workspace"); return -1; }
    char piece[PATH_MAX]; snprintf(piece, sizeof piece, "/%s%s", slash + 1, rest); str_copy(rest, sizeof rest, piece);
    *slash = 0;
    if (realpath(work, real)) break;
  }
  if (!inside(real)) { snprintf(err, en, "path is outside the workspace"); return -1; }
  char full[PATH_MAX * 2]; snprintf(full, sizeof full, "%s%s", real, rest);
  if (strlen(full) >= PATH_MAX) { snprintf(err, en, "path too long"); return -1; }
  if (denied_component(full)) { snprintf(err, en, "path is protected by policy"); return -1; }
  str_copy(out, PATH_MAX, full); return 0;
}
