#ifndef SEC_PATH_GUARD_H
#define SEC_PATH_GUARD_H
#include <limits.h>
#include <stddef.h>
int path_guard_init(const char *workspace);
void path_guard_set_denied(const char **patterns, int n);
const char *path_guard_workspace(void);
/* Per-thread operation scope; root must already exist and is canonicalised. */
int path_guard_scope_enter(const char *root, char *err, size_t errn);
void path_guard_scope_leave(void);
/* resolves a user path inside the workspace (symlinks resolved, ".." rejected). 0 ok */
int path_guard_resolve(const char *user_path, int must_exist, char out[PATH_MAX], char *err, size_t errn);
#endif
