#include "permissions/operation_classifier.h"
#include "common/string_utils.h"
#include "permissions/policy_engine.h"
#include "protocol/json_codec.h"
#include "security/net_guard.h"
#include "security/path_guard.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

const char *op_class_name(op_class_t c) {
  static const char *N[] = {"read", "write_new", "write_overwrite", "delete", "execute", "external_read", "external_send", "move"};
  return N[c];
}
static int need_str(const cJSON *a, const char *k, const char **out, char *err, size_t en) {
  const char *v = json_str(a, k, NULL); if (!v) { snprintf(err, en, "missing or invalid argument: %s", k); return -1; }
  *out = v; return 0;
}
static const char *R(const char *abs) { const char *ws = path_guard_workspace(); size_t l = strlen(ws); return (!strncmp(abs, ws, l) && abs[l] == '/') ? abs + l + 1 : abs; }
static int exists(const char *p) { struct stat st; return stat(p, &st) == 0; }
int op_describe(const char *tool, const cJSON *a, op_info_t *o, char *err, size_t en) {
  memset(o, 0, sizeof *o); str_copy(o->tool, sizeof o->tool, tool);
  const char *s; char perr[200];
  if (!cJSON_IsObject(a)) { snprintf(err, en, "args must be an object"); return -1; }
  if (!strcmp(tool, "list_directory") || !strcmp(tool, "read_file") || !strcmp(tool, "search_files") || !strcmp(tool, "process_data")) {
    s = json_str(a, "path", "."); if (strcmp(tool, "list_directory") && strcmp(tool, "search_files") && !json_str(a, "path", NULL)) { snprintf(err, en, "missing argument: path"); return -1; }
    if (path_guard_resolve(s, 1, o->target, perr, sizeof perr) != 0) { snprintf(err, en, "%s", perr); return -1; }
    o->cls = OP_READ; struct stat st; if (stat(o->target, &st) == 0) o->bytes = st.st_size;
    snprintf(o->effect, sizeof o->effect, "%s %s", !strcmp(tool, "read_file") ? "Read file" : !strcmp(tool, "process_data") ? "Process data in" : "List/search in", R(o->target));
    if (!strcmp(tool, "search_files") && need_str(a, "pattern", &s, err, en) != 0) return -1;
    if (!strcmp(tool, "process_data") && need_str(a, "op", &s, err, en) != 0) return -1;
    return 0;
  }
  if (!strcmp(tool, "write_file")) {
    const char *content; if (need_str(a, "path", &s, err, en) || need_str(a, "content", &content, err, en)) return -1;
    const char *mode = json_str(a, "mode", "create");
    if (strcmp(mode, "create") && strcmp(mode, "overwrite") && strcmp(mode, "append")) { snprintf(err, en, "mode must be create|overwrite|append"); return -1; }
    if (path_guard_resolve(s, 0, o->target, perr, sizeof perr) != 0) { snprintf(err, en, "%s", perr); return -1; }
    o->bytes = (int64_t)strlen(content); if (o->bytes > policy_max_file()) { snprintf(err, en, "content exceeds the maximum file size"); return -1; }
    int ex = exists(o->target);
    if (ex && !strcmp(mode, "create")) { snprintf(err, en, "file already exists (use mode overwrite or append)"); return -1; }
    o->cls = ex ? OP_WRITE_OVERWRITE : OP_WRITE_NEW;
    snprintf(o->effect, sizeof o->effect, "%s %lld bytes %s %s", ex ? (strcmp(mode, "append") ? "Overwrite with" : "Append") : "Create file with", (long long)o->bytes, ex ? "to" : "at", R(o->target));
    return 0;
  }
  if (!strcmp(tool, "replace_in_file")) {
    const char *old, *nw; if (need_str(a, "path", &s, err, en) || need_str(a, "old", &old, err, en) || need_str(a, "new", &nw, err, en)) return -1;
    if (!*old) { snprintf(err, en, "old must not be empty"); return -1; }
    if (path_guard_resolve(s, 1, o->target, perr, sizeof perr) != 0) { snprintf(err, en, "%s", perr); return -1; }
    o->cls = OP_WRITE_OVERWRITE; o->bytes = (int64_t)strlen(nw); snprintf(o->effect, sizeof o->effect, "Edit text inside %s", R(o->target)); return 0;
  }
  if (!strcmp(tool, "move_file")) {
    const char *to; if (need_str(a, "from", &s, err, en) || need_str(a, "to", &to, err, en)) return -1;
    char src[PATH_MAX]; if (path_guard_resolve(s, 1, src, perr, sizeof perr) != 0) { snprintf(err, en, "from: %s", perr); return -1; }
    if (path_guard_resolve(to, 0, o->target, perr, sizeof perr) != 0) { snprintf(err, en, "to: %s", perr); return -1; }
    int replaces = exists(o->target);
    o->cls = replaces ? OP_WRITE_OVERWRITE : OP_MOVE;
    snprintf(o->effect, sizeof o->effect, "Move %s to %s%s", R(src), R(o->target), replaces ? " (replaces existing file)" : ""); return 0;
  }
  if (!strcmp(tool, "delete_file")) {
    if (need_str(a, "path", &s, err, en)) return -1;
    if (path_guard_resolve(s, 1, o->target, perr, sizeof perr) != 0) { snprintf(err, en, "%s", perr); return -1; }
    if (!strcmp(o->target, path_guard_workspace())) { snprintf(err, en, "cannot delete the workspace root"); return -1; }
    o->cls = OP_DELETE; snprintf(o->effect, sizeof o->effect, "Delete %s", R(o->target)); return 0;
  }
  if (!strcmp(tool, "run_process")) {
    cJSON *argv = cJSON_GetObjectItemCaseSensitive(a, "argv");
    if (!cJSON_IsArray(argv) || cJSON_GetArraySize(argv) < 1 || cJSON_GetArraySize(argv) > 32) { snprintf(err, en, "argv must be a non-empty array of strings"); return -1; }
    sb_t b; sb_init(&b); cJSON *x; int first = 1;
    cJSON_ArrayForEach(x, argv) {
      if (!cJSON_IsString(x) || strlen(x->valuestring) > 1000) { sb_free(&b); snprintf(err, en, "argv entries must be strings"); return -1; }
      if (first) { const char *base = strrchr(x->valuestring, '/'); base = base ? base + 1 : x->valuestring;
        if (strchr(x->valuestring, '/') || !policy_exec_allowed(base)) { sb_free(&b); snprintf(err, en, "executable not allowed by policy: %s", x->valuestring); return -1; } first = 0; }
      else sb_append(&b, " ");
      sb_append(&b, x->valuestring);
    }
    sb_free(&b); o->cls = OP_EXECUTE;
    sb_init(&b); cJSON_ArrayForEach(x, argv) { sb_append(&b, x->valuestring); sb_append(&b, " "); }
    snprintf(o->effect, sizeof o->effect, "Run command: %.300s", b.d); str_copy(o->target, sizeof o->target, b.d); sb_free(&b); return 0;
  }
  if (!strcmp(tool, "run_bash")) {
    if (need_str(a, "command", &s, err, en)) return -1;
    if (!*s || strlen(s) > 12000) { snprintf(err, en, "command must contain 1-12000 characters"); return -1; }
    o->cls = OP_EXECUTE; snprintf(o->effect, sizeof o->effect, "Run full Bash command: %.300s", s);
    snprintf(o->target, sizeof o->target, "bash -c %.350s", s); return 0;
  }
  if (!strcmp(tool, "run_test") || !strcmp(tool, "build_project")) {
    if (need_str(a, "name", &s, err, en)) return -1;
    char **av = policy_named_command(tool, s); if (!av) { snprintf(err, en, "unknown named command: %s", s); return -1; }
    policy_free_argv(av); o->cls = OP_EXECUTE; o->named_command = 1;
    snprintf(o->effect, sizeof o->effect, "Run predefined %s command \"%s\"", tool, s); str_copy(o->target, sizeof o->target, s); return 0;
  }
  if (!strcmp(tool, "web_search")) {
    if (need_str(a, "query", &s, err, en)) return -1; o->cls = OP_EXTERNAL_READ;
    snprintf(o->effect, sizeof o->effect, "Search the web for: %.200s", s); str_copy(o->destination, sizeof o->destination, "search provider"); return 0;
  }
  if (!strcmp(tool, "fetch_url")) {
    if (need_str(a, "url", &s, err, en)) return -1;
    if (net_guard_check_url(s, perr, sizeof perr) != 0) { snprintf(err, en, "%s", perr); return -1; }
    o->cls = OP_EXTERNAL_READ; net_guard_host(s, o->destination, sizeof o->destination); str_copy(o->target, sizeof o->target, s);
    snprintf(o->effect, sizeof o->effect, "Download %.300s", s); return 0;
  }
  if (!strcmp(tool, "browser_open")) {
    const char *action = json_str(a, "action", "open");
    if (strcmp(action, "open") && strcmp(action, "read") && strcmp(action, "click") && strcmp(action, "fill") && strcmp(action, "select") && strcmp(action, "submit") && strcmp(action, "screenshot") && strcmp(action, "close")) { snprintf(err, en, "unsupported browser action: %s", action); return -1; }
    const char *url = json_str(a, "url", NULL);
    if (!url || !*url) {
      if (!strcmp(action, "open")) { snprintf(err, en, "browser open requires a public url"); return -1; }
      s = "current browser session";
    } else {
      s = url;
      if (net_guard_check_url(s, perr, sizeof perr) != 0) { snprintf(err, en, "%s", perr); return -1; }
      net_guard_host(s, o->destination, sizeof o->destination); str_copy(o->target, sizeof o->target, s);
    }
    o->cls = OP_EXTERNAL_READ;
    if (strcmp(action, "open") && strcmp(action, "read") && strcmp(action, "close") && !json_str(a, "selector", NULL)) { snprintf(err, en, "browser action requires selector"); return -1; }
    if (!strcmp(action, "click") || !strcmp(action, "fill") || !strcmp(action, "select") || !strcmp(action, "submit")) o->cls = OP_EXTERNAL_SEND;
    snprintf(o->effect, sizeof o->effect, "Browser action %s with Chromium/Selenium: %.220s", action, s); return 0;
  }
  if (!strcmp(tool, "send_file")) {
    const char *url; if (need_str(a, "url", &url, err, en) || need_str(a, "path", &s, err, en)) return -1;
    if (net_guard_check_url(url, perr, sizeof perr) != 0) { snprintf(err, en, "%s", perr); return -1; }
    if (path_guard_resolve(s, 1, o->target, perr, sizeof perr) != 0) { snprintf(err, en, "%s", perr); return -1; }
    struct stat st; if (stat(o->target, &st) == 0) o->bytes = st.st_size;
    if (o->bytes > policy_max_file()) { snprintf(err, en, "file is too large to send"); return -1; }
    o->cls = OP_EXTERNAL_SEND; net_guard_host(url, o->destination, sizeof o->destination);
    snprintf(o->effect, sizeof o->effect, "Upload %s (%lld bytes) to %s", R(o->target), (long long)o->bytes, o->destination); return 0;
  }
  snprintf(err, en, "unknown tool: %s", tool); return -1;
}

const char *op_display_path(const char *abs) { return R(abs); }
