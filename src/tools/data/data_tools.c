#include "tools/tools_impl.h"
#include "common/string_utils.h"
#include "permissions/policy_engine.h"
#include "protocol/json_codec.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define OPI(o) ((const op_info_t *)(o))
static int split_csv(char *line, char **f, int max) {
  int n = 0; char *p = line;
  while (n < max) {
    if (*p == '"') { p++; f[n++] = p; char *w = p; while (*p) { if (*p == '"' && p[1] == '"') { *w++ = '"'; p += 2; } else if (*p == '"') { p++; break; } else *w++ = *p++; } *w = 0; }
    else { f[n++] = p; while (*p && *p != ',') p++; }
    if (*p == ',') { *p++ = 0; continue; } if (*p == 0) break; if (*p != ',') { while (*p && *p != ',') p++; if (*p == ',') *p++ = 0; else break; }
  }
  return n;
}
static const cJSON *walk_path(const cJSON *j, const char *path) {
  char tmp[300]; str_copy(tmp, sizeof tmp, path); const cJSON *cur = j;
  char *sv = NULL; for (char *tok = strtok_r(tmp, ".", &sv); tok && cur; tok = strtok_r(NULL, ".", &sv)) {
    char *br = strchr(tok, '['); int idx = -1; if (br) { *br = 0; idx = atoi(br + 1); }
    if (*tok) cur = cJSON_GetObjectItemCaseSensitive(cur, tok);
    if (idx >= 0 && cur) cur = cJSON_GetArrayItem(cur, idx);
  }
  return cur;
}
TOOL_FN(tool_process_data) {
  (void)ctx; const char *opn = json_str(args, "op", ""); char *t = file_read_all(OPI(op)->target, NULL, (size_t)policy_max_file());
  if (!t) return tool_fail(res, "cannot read file");
  sb_t b; sb_init(&b);
  if (!strcmp(opn, "line_count")) { int n = 0; for (char *p = t; *p; p++) if (*p == '\n') n++; sb_appendf(&b, "%d lines", n); }
  else if (!strcmp(opn, "csv_head")) {
    int rows = json_int(args, "rows", 5); char *p = t; for (int i = 0; i < rows + 1 && p && *p; i++) { char *nl = strchr(p, '\n'); size_t l = nl ? (size_t)(nl - p) : strlen(p); sb_appendn(&b, p, l); sb_append(&b, "\n"); p = nl ? nl + 1 : NULL; }
  } else if (!strcmp(opn, "csv_stats")) {
    char *p = t, *nl = strchr(p, '\n'); if (nl) *nl = 0; char *cols[64]; char hdr[4096]; str_copy(hdr, sizeof hdr, p); int nc = split_csv(hdr, cols, 64);
    double mn[64], mx[64], sum[64]; long cnt[64]; for (int i = 0; i < 64; i++) { mn[i] = INFINITY; mx[i] = -INFINITY; sum[i] = 0; cnt[i] = 0; }
    long rows = 0; p = nl ? nl + 1 : NULL;
    while (p && *p) {
      nl = strchr(p, '\n'); if (nl) *nl = 0; char line[4096]; str_copy(line, sizeof line, p); char *f[64]; int n = split_csv(line, f, 64); rows++;
      for (int i = 0; i < n && i < nc; i++) { char *e; double v = strtod(f[i], &e); if (e != f[i] && *e == 0) { cnt[i]++; sum[i] += v; if (v < mn[i]) mn[i] = v; if (v > mx[i]) mx[i] = v; } }
      p = nl ? nl + 1 : NULL;
    }
    sb_appendf(&b, "rows: %ld\n", rows);
    for (int i = 0; i < nc; i++) if (cnt[i]) sb_appendf(&b, "%s: count=%ld min=%g max=%g mean=%g\n", cols[i], cnt[i], mn[i], mx[i], sum[i] / (double)cnt[i]);
  } else if (!strcmp(opn, "json_get")) {
    cJSON *j = cJSON_Parse(t); if (!j) { free(t); sb_free(&b); return tool_fail(res, "file is not valid JSON"); }
    const cJSON *v = walk_path(j, json_str(args, "pointer", "")); char *s = v ? json_dump(v) : str_dup("(not found)"); sb_append(&b, s); free(s); cJSON_Delete(j);
  } else { free(t); sb_free(&b); return tool_fail(res, "op must be one of: line_count, csv_head, csv_stats, json_get"); }
  free(t); char *out = sb_take(&b); char *tr = str_truncate_dup(out, (size_t)policy_max_output()); free(out); tool_ok(res, tr); return 0;
}
