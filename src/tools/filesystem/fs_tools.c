#include "tools/tools_impl.h"
#include "common/string_utils.h"
#include "permissions/policy_engine.h"
#include "protocol/json_codec.h"
#include "security/path_guard.h"
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define OPI(o) ((const op_info_t *)(o))
static int cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

TOOL_FN(tool_list_directory) {
  (void)ctx; (void)args; DIR *d = opendir(OPI(op)->target);
  if (!d) return tool_fail(res, "cannot open directory: %s", strerror(errno));
  char *names[600]; int n = 0; struct dirent *e;
  while ((e = readdir(d)) != NULL && n < 600) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    char full[PATH_MAX * 2], real[PATH_MAX], er[100]; snprintf(full, sizeof full, "%s/%s", OPI(op)->target, e->d_name);
    if (path_guard_resolve(full, 1, real, er, sizeof er) != 0) continue;
    struct stat st; if (stat(real, &st) != 0) continue;
    names[n++] = S_ISDIR(st.st_mode) ? str_fmt("%s/", e->d_name) : str_fmt("%s (%lld bytes)", e->d_name, (long long)st.st_size);
  }
  closedir(d); qsort(names, (size_t)n, sizeof *names, cmp);
  sb_t b; sb_init(&b); if (n == 0) sb_append(&b, "(empty directory)");
  for (int i = 0; i < n; i++) { sb_append(&b, names[i]); sb_append(&b, "\n"); free(names[i]); }
  tool_ok(res, sb_take(&b)); return 0;
}
TOOL_FN(tool_read_file) {
  (void)ctx; size_t len = 0; char *t = file_read_all(OPI(op)->target, &len, (size_t)policy_max_file());
  if (!t) return tool_fail(res, "cannot read file: %s", strerror(errno));
  for (size_t i = 0; i < len && i < 2048; i++) if (t[i] == 0) { free(t); return tool_fail(res, "binary file; use process_data or another tool"); }
  size_t off = (size_t)json_int(args, "offset", 0), maxb = (size_t)json_int(args, "max_bytes", policy_max_output());
  if (maxb > (size_t)policy_max_output()) maxb = (size_t)policy_max_output();
  if (off > len) off = len;
  char *out = str_truncate_dup(t + off, maxb); free(t); tool_ok(res, out); return 0;
}
TOOL_FN(tool_write_file) {
  (void)ctx; const char *content = json_str(args, "content", ""), *mode = json_str(args, "mode", "create");
  char dir[PATH_MAX]; str_copy(dir, sizeof dir, OPI(op)->target); char *sl = strrchr(dir, '/'); if (sl) { *sl = 0; mkdir_p(dir, 0700); }
  if (!strcmp(mode, "append")) {
    FILE *f = fopen(OPI(op)->target, "ab"); if (!f) return tool_fail(res, "cannot open file: %s", strerror(errno));
    fwrite(content, 1, strlen(content), f); fclose(f);
  } else if (file_write_all(OPI(op)->target, content, strlen(content), 0600) != 0) return tool_fail(res, "write failed: %s", strerror(errno));
  tool_ok(res, str_fmt("wrote %lld bytes to %s", (long long)OPI(op)->bytes, op_display_path(OPI(op)->target))); return 0;
}
TOOL_FN(tool_replace_in_file) {
  (void)ctx; size_t len; char *t = file_read_all(OPI(op)->target, &len, (size_t)policy_max_file());
  if (!t) return tool_fail(res, "cannot read file: %s", strerror(errno));
  const char *old = json_str(args, "old", ""), *nw = json_str(args, "new", ""); int all = json_bool(args, "all", 0);
  size_t ol = strlen(old); int count = 0; for (char *p = t; (p = strstr(p, old)) != NULL; p += ol) count++;
  if (count == 0) { free(t); return tool_fail(res, "text to replace was not found"); }
  if (count > 1 && !all) { free(t); return tool_fail(res, "the text appears %d times; make it unique or set all=true", count); }
  sb_t b; sb_init(&b); char *p = t, *m;
  while ((m = strstr(p, old)) != NULL) { sb_appendn(&b, p, (size_t)(m - p)); sb_append(&b, nw); p = m + ol; if (!all) break; }
  sb_append(&b, p); char *out = sb_take(&b); int rc = file_write_all(OPI(op)->target, out, strlen(out), 0600); free(out); free(t);
  if (rc != 0) return tool_fail(res, "write failed: %s", strerror(errno));
  tool_ok(res, str_fmt("replaced %d occurrence(s) in %s", all ? count : 1, op_display_path(OPI(op)->target))); return 0;
}
TOOL_FN(tool_move_file) {
  (void)ctx; char src[PATH_MAX], err[200];
  if (path_guard_resolve(json_str(args, "from", ""), 1, src, err, sizeof err) != 0) return tool_fail(res, "%s", err);
  char dir[PATH_MAX]; str_copy(dir, sizeof dir, OPI(op)->target); char *sl = strrchr(dir, '/'); if (sl) { *sl = 0; mkdir_p(dir, 0700); }
  if (rename(src, OPI(op)->target) != 0) return tool_fail(res, "move failed: %s", strerror(errno));
  tool_ok(res, str_fmt("moved to %s", op_display_path(OPI(op)->target))); return 0;
}
TOOL_FN(tool_delete_file) {
  (void)ctx; (void)args; struct stat st;
  if (stat(OPI(op)->target, &st) != 0) return tool_fail(res, "not found");
  int rc = S_ISDIR(st.st_mode) ? rmdir(OPI(op)->target) : unlink(OPI(op)->target);
  if (rc != 0) return tool_fail(res, "delete failed: %s (directories must be empty)", strerror(errno));
  tool_ok(res, str_fmt("deleted %s", op_display_path(OPI(op)->target))); return 0;
}
static void walk(const char *dir, const char *pat, sb_t *b, int *matches, int *files) {
  DIR *d = opendir(dir); if (!d) return; struct dirent *e;
  while ((e = readdir(d)) != NULL && *matches < 200 && *files < 3000) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    char full[PATH_MAX * 2], real[PATH_MAX], er[100]; snprintf(full, sizeof full, "%s/%s", dir, e->d_name);
    struct stat st; if (lstat(full, &st) != 0 || S_ISLNK(st.st_mode)) continue;
    if (path_guard_resolve(full, 1, real, er, sizeof er) != 0) continue;
    if (S_ISDIR(st.st_mode)) { walk(real, pat, b, matches, files); continue; }
    if (!S_ISREG(st.st_mode) || st.st_size > 1 << 20) continue;
    (*files)++; char *t = file_read_all(real, NULL, 1 << 20); if (!t) continue;
    int line = 1; for (char *p = t, *nl; p && *p; p = nl ? nl + 1 : NULL, line++) {
      nl = strchr(p, '\n'); if (nl) *nl = 0;
      if (strcasestr(p, pat)) { char *s = str_truncate_dup(p, 200); sb_appendf(&b[0], "%s:%d: %s\n", real + strlen(path_guard_workspace()) + 1, line, s); free(s); (*matches)++; if (*matches >= 200) break; }
      if (!nl) break;
    }
    free(t);
  }
  closedir(d);
}
TOOL_FN(tool_search_files) {
  (void)ctx; sb_t b; sb_init(&b); int m = 0, f = 0;
  walk(OPI(op)->target, json_str(args, "pattern", ""), &b, &m, &f);
  if (!m) sb_append(&b, "(no matches)");
  tool_ok(res, sb_take(&b)); return 0;
}
