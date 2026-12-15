#include "test_harness.h"
#include "security/path_guard.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void) {
  const char *td = getenv("TMPDIR"); char tmpl[300]; snprintf(tmpl, sizeof tmpl, "%s/aip-pg-XXXXXX", td && *td ? td : "/tmp"); char *base = mkdtemp(tmpl);
  if (!base) { printf("  mkdtemp failed\n"); return 1; } char ws[300], out[PATH_MAX], err[200];
  snprintf(ws, sizeof ws, "%s/ws", base); path_guard_init(ws);
  const char *deny[] = {"*.key", "secrets", ".env"}; path_guard_set_denied(deny, 3);
  char p[400]; snprintf(p, sizeof p, "%s/ws/a.txt", base); FILE *f = fopen(p, "w"); fputs("x", f); fclose(f);
  CHECK(path_guard_resolve("a.txt", 1, out, err, sizeof err) == 0);
  CHECK(path_guard_resolve("new/dir/file.txt", 0, out, err, sizeof err) == 0 && strstr(out, "/ws/new/dir/file.txt"));
  CHECK(path_guard_resolve("../outside.txt", 0, out, err, sizeof err) != 0);
  CHECK(path_guard_resolve("a/../../x", 0, out, err, sizeof err) != 0);
  CHECK(path_guard_resolve("/etc/passwd", 1, out, err, sizeof err) != 0);
  CHECK(path_guard_resolve("", 1, out, err, sizeof err) != 0);
  CHECK(path_guard_resolve("missing.txt", 1, out, err, sizeof err) != 0);
  CHECK(path_guard_resolve("my.key", 0, out, err, sizeof err) != 0);
  CHECK(path_guard_resolve("secrets/x.txt", 0, out, err, sizeof err) != 0);
  CHECK(path_guard_resolve(".env", 0, out, err, sizeof err) != 0);
  char link[400]; snprintf(link, sizeof link, "%s/ws/escape", base); symlink("/", link);
  CHECK(path_guard_resolve("escape", 1, out, err, sizeof err) != 0);   /* symlink pointing outside */
  CHECK(path_guard_resolve("/definitely/not/there/file", 1, out, err, sizeof err) != 0 && strstr(err, "outside"));   /* no existence oracle for outside paths */
  CHECK(path_guard_resolve("escape/newfile", 0, out, err, sizeof err) != 0);
  snprintf(p, sizeof p, "%s/ws/a.txt", base); CHECK(path_guard_resolve(p, 1, out, err, sizeof err) == 0);  /* absolute inside is fine */
  char home[400]; snprintf(home, sizeof home, "%s/home", base); mkdir(home, 0700);
  char homefile[500]; snprintf(homefile, sizeof homefile, "%s/note.txt", home); f = fopen(homefile, "w"); fputs("home", f); fclose(f);
  CHECK(path_guard_scope_enter(home, err, sizeof err) == 0);
  CHECK(path_guard_resolve("note.txt", 1, out, err, sizeof err) == 0 && strstr(out, "/home/note.txt"));
  CHECK(path_guard_resolve("../ws/a.txt", 1, out, err, sizeof err) != 0);
  path_guard_scope_leave();
  CHECK(path_guard_resolve("a.txt", 1, out, err, sizeof err) == 0 && strstr(out, "/ws/a.txt"));
  DONE();
}
