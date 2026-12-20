#include "research/selenium_fetch.h"
#include "app/app_config.h"
#include "common/process_runner.h"
#include "common/string_utils.h"
#include "protocol/json_codec.h"
#include "security/path_guard.h"
#include <cjson/cJSON.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>

#define SELENIUM_RESULT_MARKER "AIP_SELENIUM_RESULT:"
#define SELENIUM_OUTPUT_MAX (16u * 1024u * 1024u)
static pthread_mutex_t g_selenium_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { pid_t pid; FILE *in, *out; char task_id[128]; } g_browser = {0};

static void set_detail(char *detail, size_t n, const char *value) {
  if (detail && n) snprintf(detail, n, "%s", value ? value : "Selenium fallback failed");
}

static cJSON *parse_worker_result(const char *out) {
  if (!out) return NULL;
  const char *line = out;
  while (*line) {
    const char *line_end = strchr(line, '\n');
    const char *marker = strstr(line, SELENIUM_RESULT_MARKER);
    if (marker && (!line_end || marker < line_end)) {
      const char *payload = marker + strlen(SELENIUM_RESULT_MARKER);
      size_t n = line_end ? (size_t)(line_end - payload) : strlen(payload);
      char *json = malloc(n + 1);
      if (!json) return NULL;
      memcpy(json, payload, n); json[n] = 0;
      cJSON *result = cJSON_Parse(json);
      free(json);
      if (result) return result;
    }
    if (!line_end) break;
    line = line_end + 1;
  }
  return NULL;
}

int selenium_fetch_url(const char *url, size_t max_bytes, int timeout_s, cancel_t *cancel,
                       char **html, size_t *length, char *detail, size_t detail_size) {
  if (html) *html = NULL;
  if (length) *length = 0;
  if (!url || !*url || !html || !length) { set_detail(detail, detail_size, "invalid Selenium request"); return -1; }
  if (cancel_is(cancel)) { set_detail(detail, detail_size, "request cancelled"); return -1; }
  const app_config_t *cfg = app_config();
  if (!cfg || !cfg->root[0]) { set_detail(detail, detail_size, "application root is unavailable"); return -1; }
  char script[PATH_MAX];
  int n = snprintf(script, sizeof script, "%s/scripts/selenium_page_fetch.py", cfg->root);
  if (n < 0 || (size_t)n >= sizeof script || access(script, R_OK) != 0) {
    set_detail(detail, detail_size, "Selenium helper script is missing"); return -1;
  }
  if (max_bytes < 4096) max_bytes = 4096;
  if (max_bytes > 2u * 1024u * 1024u) max_bytes = 2u * 1024u * 1024u;
  if (timeout_s < 8) timeout_s = 8;
  if (timeout_s > 30) timeout_s = 30;
  char timeout_arg[16], bytes_arg[32];
  snprintf(timeout_arg, sizeof timeout_arg, "%d", timeout_s);
  snprintf(bytes_arg, sizeof bytes_arg, "%zu", max_bytes);
  char *argv[] = {"python3", script, (char *)url, timeout_arg, bytes_arg, NULL};
  char *out = NULL; int exit_code = 0, timed_out = 0;
  size_t output_cap = max_bytes * 6u + 65536u;
  if (output_cap > SELENIUM_OUTPUT_MAX) output_cap = SELENIUM_OUTPUT_MAX;
  int run_timeout = timeout_s + 5;
  if (pthread_mutex_trylock(&g_selenium_lock) != 0) {
    set_detail(detail, detail_size, "Selenium renderer is busy");
    return -1;
  }
  int rc = process_run(argv, path_guard_workspace(), run_timeout, output_cap, cancel, &out, &exit_code, &timed_out);
  pthread_mutex_unlock(&g_selenium_lock);
  if (rc != 0) { free(out); set_detail(detail, detail_size, "could not start Selenium helper"); return -1; }
  if (timed_out || cancel_is(cancel)) {
    free(out); set_detail(detail, detail_size, timed_out ? "Selenium page render timed out" : "request cancelled"); return -1;
  }
  cJSON *result = parse_worker_result(out);
  free(out);
  if (!result) { set_detail(detail, detail_size, exit_code == 127 ? "python3 is unavailable" : "Selenium helper returned invalid output"); return -1; }
  cJSON *ok = cJSON_GetObjectItemCaseSensitive(result, "ok");
  cJSON *body = cJSON_GetObjectItemCaseSensitive(result, "html");
  cJSON *why = cJSON_GetObjectItemCaseSensitive(result, "detail");
  if (!cJSON_IsTrue(ok)) {
    set_detail(detail, detail_size, cJSON_IsString(why) ? why->valuestring : "Selenium fallback failed");
    cJSON_Delete(result); return -1;
  }
  if (!cJSON_IsString(body) || !body->valuestring || !*body->valuestring) {
    set_detail(detail, detail_size, "Selenium returned an empty page");
    cJSON_Delete(result); return -1;
  }
  size_t body_len = strlen(body->valuestring);
  char *copy = malloc(body_len + 1);
  if (!copy) { set_detail(detail, detail_size, "out of memory for rendered page"); cJSON_Delete(result); return -1; }
  memcpy(copy, body->valuestring, body_len + 1);
  *html = copy; *length = body_len;
  if (detail && detail_size) detail[0] = 0;
  cJSON_Delete(result);
  return 0;
}

static void browser_stop(void) {
  if (g_browser.in) fclose(g_browser.in);
  if (g_browser.out) fclose(g_browser.out);
  if (g_browser.pid > 0) { kill(g_browser.pid, SIGTERM); waitpid(g_browser.pid, NULL, 0); }
  memset(&g_browser, 0, sizeof g_browser);
}

static int browser_start(const char *task_id, const char *script, char *detail, size_t detail_size) {
  int to_child[2], from_child[2];
  if (pipe(to_child) || pipe(from_child)) { set_detail(detail, detail_size, "cannot create browser session pipes"); return -1; }
  pid_t pid = fork();
  if (pid < 0) { close(to_child[0]); close(to_child[1]); close(from_child[0]); close(from_child[1]); set_detail(detail, detail_size, "cannot start browser session"); return -1; }
  if (pid == 0) {
    dup2(to_child[0], STDIN_FILENO); dup2(from_child[1], STDOUT_FILENO); dup2(from_child[1], STDERR_FILENO);
    close(to_child[0]); close(to_child[1]); close(from_child[0]); close(from_child[1]); chdir(path_guard_workspace());
    execlp("python3", "python3", script, "--interactive", (char *)NULL); _exit(127);
  }
  close(to_child[0]); close(from_child[1]);
  g_browser.pid = pid; g_browser.in = fdopen(to_child[1], "w"); g_browser.out = fdopen(from_child[0], "r");
  if (!g_browser.in || !g_browser.out) { browser_stop(); set_detail(detail, detail_size, "cannot attach to browser session"); return -1; }
  setvbuf(g_browser.in, NULL, _IOLBF, 0); str_copy(g_browser.task_id, sizeof g_browser.task_id, task_id ? task_id : ""); return 0;
}

int selenium_browser_action(const char *session_id, const cJSON *args, size_t max_bytes, int timeout_s, cancel_t *cancel,
                            char **html, size_t *length, char *detail, size_t detail_size) {
  if (html) *html = NULL; if (length) *length = 0;
  if (!session_id || !args || !html || !length) { set_detail(detail, detail_size, "invalid browser session request"); return -1; }
  pthread_mutex_lock(&g_selenium_lock);
  const app_config_t *cfg = app_config(); char script[PATH_MAX];
  int n = cfg ? snprintf(script, sizeof script, "%s/scripts/selenium_page_fetch.py", cfg->root) : -1;
  if (n < 0 || (size_t)n >= sizeof script || access(script, R_OK) != 0) { pthread_mutex_unlock(&g_selenium_lock); set_detail(detail, detail_size, "Selenium helper script is missing"); return -1; }
  if (g_browser.pid <= 0 || strcmp(g_browser.task_id, session_id) != 0) { browser_stop(); if (browser_start(session_id, script, detail, detail_size) != 0) { pthread_mutex_unlock(&g_selenium_lock); return -1; } }
  char *wire = cJSON_PrintUnformatted(args);
  if (!wire || cancel_is(cancel) || fprintf(g_browser.in, "%s\n", wire) < 0 || fflush(g_browser.in) != 0) { free(wire); browser_stop(); pthread_mutex_unlock(&g_selenium_lock); set_detail(detail, detail_size, cancel_is(cancel) ? "request cancelled" : "browser session write failed"); return -1; }
  free(wire);
  char *line = NULL; size_t line_cap = 0;
  ssize_t line_len = getline(&line, &line_cap, g_browser.out);
  if (line_len < 0) { free(line); browser_stop(); pthread_mutex_unlock(&g_selenium_lock); set_detail(detail, detail_size, "browser session ended unexpectedly"); return -1; }
  cJSON *result = parse_worker_result(line); free(line);
  if (!result) { pthread_mutex_unlock(&g_selenium_lock); set_detail(detail, detail_size, "browser session returned invalid output"); return -1; }
  cJSON *ok = cJSON_GetObjectItemCaseSensitive(result, "ok"), *body = cJSON_GetObjectItemCaseSensitive(result, "html"), *why = cJSON_GetObjectItemCaseSensitive(result, "detail");
  if (!cJSON_IsTrue(ok)) { set_detail(detail, detail_size, cJSON_IsString(why) ? why->valuestring : "browser action failed"); cJSON_Delete(result); pthread_mutex_unlock(&g_selenium_lock); return -1; }
  if (cJSON_IsString(body) && body->valuestring) {
    size_t blen = strlen(body->valuestring); if (blen > max_bytes) blen = max_bytes;
    char *copy = malloc(blen + 1); if (!copy) { cJSON_Delete(result); pthread_mutex_unlock(&g_selenium_lock); set_detail(detail, detail_size, "out of memory for browser result"); return -1; }
    memcpy(copy, body->valuestring, blen); copy[blen] = 0; *html = copy; *length = blen;
  }
  const char *action = json_str(args, "action", "read"); if (action && !strcmp(action, "close")) browser_stop();
  cJSON_Delete(result); if (detail && detail_size) detail[0] = 0; (void)timeout_s; pthread_mutex_unlock(&g_selenium_lock); return 0;
}
