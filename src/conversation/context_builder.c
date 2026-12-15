#include "conversation/context_builder.h"
#include "common/string_utils.h"
#include "protocol/json_codec.h"
#include "storage/repository.h"
#include <stdlib.h>
#include <string.h>

char *context_build_history(const char *conv, const char *until, int max_chars, int *trimmed) {
  cJSON *msgs = msg_list(conv), *m; int n = 0, cap = cJSON_GetArraySize(msgs);
  char **lines = calloc((size_t)cap + 1, sizeof *lines);
  cJSON_ArrayForEach(m, msgs) {
    if (until && *until && !strcmp(json_str(m, "id", ""), until)) break;
    const char *role = json_str(m, "role", "user"), *author = json_str(m, "author", NULL);
    if (!strcmp(role, "user")) lines[n++] = str_fmt("User: %s\n\n", json_str(m, "content", ""));
    else lines[n++] = str_fmt("Assistant%s%s%s: %s\n\n", author ? " (" : "", author ? author : "", author ? ")" : "", json_str(m, "content", ""));
  }
  cJSON_Delete(msgs);
  size_t total = 0; for (int i = 0; i < n; i++) total += strlen(lines[i]);
  int start = 0; if (trimmed) *trimmed = 0;
  while (start < n - 1 && total > (size_t)max_chars) { total -= strlen(lines[start]); start++; if (trimmed) *trimmed = 1; }
  sb_t b; sb_init(&b);
  for (int i = start; i < n; i++) sb_append(&b, lines[i]);
  for (int i = 0; i < n; i++) free(lines[i]);
  free(lines); return sb_take(&b);
}
