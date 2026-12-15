#include "tools/tools_impl.h"
#include "common/string_utils.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

int tool_fail(tool_result_t *r, const char *fmt, ...) {
  va_list ap; va_start(ap, fmt); vsnprintf(r->error, sizeof r->error, fmt, ap); va_end(ap); r->ok = 0; return -1;
}
void tool_ok(tool_result_t *r, char *out) { r->ok = 1; r->output = out; }
void tool_result_free(tool_result_t *r) { free(r->output); r->output = NULL; }

static const tool_def_t TOOLS[] = {
  {"list_directory", "List files under the selected Termux-home or restricted-workspace root.", "{path?: string}", 1, tool_list_directory},
  {"read_file", "Read a text file under the selected tool root.", "{path: string, offset?: int, max_bytes?: int}", 1, tool_read_file},
  {"search_files", "Search text under the selected tool root (case-insensitive).", "{pattern: string, path?: string}", 1, tool_search_files},
  {"write_file", "Create, overwrite or append a file. mode: create (default, fails if exists) | overwrite | append.", "{path: string, content: string, mode?: string}", 0, tool_write_file},
  {"replace_in_file", "Replace text inside an existing file. The old text must be unique unless all=true.", "{path: string, old: string, new: string, all?: bool}", 0, tool_replace_in_file},
  {"move_file", "Move or rename a file inside the selected tool root.", "{from: string, to: string}", 0, tool_move_file},
  {"delete_file", "Delete a file or an empty directory (requires approval).", "{path: string}", 0, tool_delete_file},
  {"run_process", "Run an allow-listed program without a shell. Requires approval.", "{argv: [string], cwd?: string, timeout_s?: int}", 0, tool_run_process},
  {"run_bash", "Run one full Bash command in the Termux home environment. Always requires explicit user approval.", "{command: string, cwd?: string, timeout_s?: int}", 0, tool_run_bash},
  {"run_test", "Run a predefined test command by name.", "{name: string, cwd?: string}", 0, tool_run_named},
  {"build_project", "Run a predefined build command by name.", "{name: string, cwd?: string}", 0, tool_run_named},
  {"process_data", "Inspect a data file. op: line_count | csv_head | csv_stats | json_get (pointer like a.b[0].c).", "{op: string, path: string, rows?: int, pointer?: string}", 1, tool_process_data},
  {"web_search", "Search the web and get titles, URLs and snippets.", "{query: string}", 1, tool_web_search},
  {"fetch_url", "Download a public web page or API response as text. After web_search, use this on a selected result URL to get page content; use browser_open only when JavaScript or interaction is required.", "{url: string}", 1, tool_fetch_url},
  {"browser_open", "Use a temporary Chromium/Selenium session. Use action=open with a public url, then action=read without url for the current page; read with url also opens it automatically. Supports click/fill/select/submit/screenshot/close and does not use web search.", "{url?: string, action?: string, selector?: string, value?: string}", 1, tool_browser_open},
  {"send_file", "Upload a file under the selected tool root to an external web service (always requires approval).", "{url: string, path: string, field?: string, fields?: object}", 0, tool_send_file},
};
int tool_registry_init(void) { return 0; }
const tool_def_t *tool_find(const char *name) {
  for (size_t i = 0; i < sizeof TOOLS / sizeof TOOLS[0]; i++) if (name && !strcmp(TOOLS[i].name, name)) return &TOOLS[i];
  return NULL;
}
char *tools_prompt_text(int read_only_only, int allow_process, int allow_bash, int isolated) {
  sb_t b; sb_init(&b);
  sb_append(&b, "TOOLS\nTo use a tool, reply with ONLY one fenced block and nothing else:\n```tool\n{\"name\":\"read_file\",\"args\":{\"path\":\"notes.txt\"}}\n```\n"
                "Use exactly the JSON key `args` for arguments. Required parameter names must be present. Examples:\n"
                "```tool\n{\"name\":\"web_search\",\"args\":{\"query\":\"your search terms\"}}\n```\n"
                "```tool\n{\"name\":\"search_files\",\"args\":{\"pattern\":\"text to find\",\"path\":\".\"}}\n```\n"
                "You then receive the result and may call another tool. If validation returns an error, correct the arguments and retry. Never claim a tool succeeded unless its result says OK. Use only listed tools. After web_search, call fetch_url on a selected result URL to retrieve its page content; use browser_open only when the page needs JavaScript or interaction. For browser_open, use action open with a public URL, then read without URL for the current page (read with URL also opens it automatically). It starts Chromium/Selenium directly without web_search and keeps a temporary session per task. Use action open/read/click/fill/select/submit/screenshot/close and stable CSS selectors; click, fill, select and submit require user approval and must not be used for payments, public posting, account changes, or login without explicit authorization. "
                );
  sb_appendf(&b, "%s All file paths are relative to %s. Some actions need the user's approval; if denied, adapt. Never invent tool results.\n\nAvailable tools:\n",
             isolated ? "Workspace-scoped mode: process execution and Bash are unavailable." : "Termux home mode: paths resolve within the app's Termux home root.",
             isolated ? "the restricted workspace" : "the Termux home");
  for (size_t i = 0; i < sizeof TOOLS / sizeof TOOLS[0]; i++) {
    if (read_only_only && !TOOLS[i].read_only) continue;
    if (isolated && (!strcmp(TOOLS[i].name, "run_process") || !strcmp(TOOLS[i].name, "run_test") || !strcmp(TOOLS[i].name, "build_project") || !strcmp(TOOLS[i].name, "run_bash"))) continue;
    if (!allow_process && (!strcmp(TOOLS[i].name, "run_process") || !strcmp(TOOLS[i].name, "run_test") || !strcmp(TOOLS[i].name, "build_project"))) continue;
    if (allow_bash && (!strcmp(TOOLS[i].name, "run_process") || !strcmp(TOOLS[i].name, "run_test") || !strcmp(TOOLS[i].name, "build_project"))) continue;
    if (!allow_bash && !strcmp(TOOLS[i].name, "run_bash")) continue;
    sb_appendf(&b, "- %s %s — %s\n", TOOLS[i].name, TOOLS[i].params, TOOLS[i].description);
  }
  return sb_take(&b);
}
static const cJSON *first_item(const cJSON *obj, const char *a, const char *b, const char *c, const char *d) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, a);
  if (!v && b) v = cJSON_GetObjectItemCaseSensitive(obj, b);
  if (!v && c) v = cJSON_GetObjectItemCaseSensitive(obj, c);
  if (!v && d) v = cJSON_GetObjectItemCaseSensitive(obj, d);
  return v;
}
static cJSON *direct_args(const cJSON *obj) {
  cJSON *out = cJSON_CreateObject(); const cJSON *it;
  cJSON_ArrayForEach(it, obj) {
    if (!it->string || !strcmp(it->string, "name") || !strcmp(it->string, "tool") ||
        !strcmp(it->string, "tool_name") || !strcmp(it->string, "function") ||
        !strcmp(it->string, "tool_call") || !strcmp(it->string, "id") || !strcmp(it->string, "call_id") ||
        !strcmp(it->string, "args") || !strcmp(it->string, "arguments") || !strcmp(it->string, "parameters") || !strcmp(it->string, "input")) continue;
    cJSON_AddItemToObject(out, it->string, cJSON_Duplicate(it, 1));
  }
  return out;
}
static cJSON *decode_args(const cJSON *value) {
  if (cJSON_IsObject(value)) return cJSON_Duplicate(value, 1);
  if (cJSON_IsString(value)) {
    cJSON *parsed = cJSON_Parse(value->valuestring);
    if (cJSON_IsObject(parsed)) return parsed;
    cJSON_Delete(parsed);
  }
  return NULL;
}
static void copy_string_alias(cJSON *args, const char *canonical, const char *a, const char *b, const char *c, const char *d) {
  if (cJSON_IsString(cJSON_GetObjectItemCaseSensitive(args, canonical))) return;
  const cJSON *v = first_item(args, a, b, c, d);
  if (cJSON_IsString(v)) cJSON_AddStringToObject(args, canonical, v->valuestring);
}
static void normalize_args(const char *name, cJSON *args) {
  if (!strcmp(name, "web_search")) copy_string_alias(args, "query", "q", "search_query", "search_term", "text");
  else if (!strcmp(name, "search_files")) copy_string_alias(args, "pattern", "query", "q", "search_term", "text");
  else if (!strcmp(name, "fetch_url")) copy_string_alias(args, "url", "link", "uri", NULL, NULL);
  else if (!strcmp(name, "browser_open")) copy_string_alias(args, "url", "link", "uri", NULL, NULL);
  else if (!strcmp(name, "run_bash")) copy_string_alias(args, "command", "cmd", "script", NULL, NULL);
}
int tool_extract_request(const char *text, char *name, size_t nn, cJSON **args) {
  const char *p = text ? strstr(text, "```tool") : NULL; if (!p) return 0;
  p += 7; const char *e = strstr(p, "```"); if (!e) return -1;
  cJSON *j = cJSON_ParseWithLength(p, (size_t)(e - p)); if (!cJSON_IsObject(j)) { cJSON_Delete(j); return -1; }
  const cJSON *payload = cJSON_GetObjectItemCaseSensitive(j, "function");
  if (!cJSON_IsObject(payload)) payload = cJSON_GetObjectItemCaseSensitive(j, "tool_call");
  if (!cJSON_IsObject(payload)) payload = cJSON_GetObjectItemCaseSensitive(j, "tool");
  if (!cJSON_IsObject(payload)) payload = j;
  const cJSON *n = first_item(payload, "name", "tool_name", NULL, NULL);
  if (!cJSON_IsString(n)) n = first_item(j, "name", "tool_name", NULL, NULL);
  if (!cJSON_IsString(n) && cJSON_IsString(cJSON_GetObjectItemCaseSensitive(j, "tool"))) n = cJSON_GetObjectItemCaseSensitive(j, "tool");
  if (!cJSON_IsString(n)) { cJSON_Delete(j); return -1; }
  str_copy(name, nn, n->valuestring);
  const cJSON *av = first_item(payload, "args", "arguments", "parameters", "input");
  if (!av && payload != j) av = first_item(j, "args", "arguments", "parameters", "input");
  cJSON *a = decode_args(av);
  if (!a || !a->child) { cJSON_Delete(a); a = direct_args(payload); }
  if (!a->child && payload != j) { cJSON_Delete(a); a = direct_args(j); }
  cJSON_Delete(j); normalize_args(name, a); *args = a; return 1;
}
cJSON *tools_list_json(void) {
  cJSON *a = cJSON_CreateArray();
  for (size_t i = 0; i < sizeof TOOLS / sizeof TOOLS[0]; i++) {
    cJSON *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "name", TOOLS[i].name); cJSON_AddStringToObject(o, "description", TOOLS[i].description);
    cJSON_AddStringToObject(o, "params", TOOLS[i].params); cJSON_AddBoolToObject(o, "read_only", TOOLS[i].read_only); cJSON_AddItemToArray(a, o);
  }
  return a;
}
