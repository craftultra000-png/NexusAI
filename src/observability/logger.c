#include "observability/logger.h"
#include "common/string_utils.h"
#include "security/redaction.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static FILE *g_f[LOG_N];
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static char g_dir[512];
static log_lvl_t g_min = L_INFO;
static int g_stderr = 0, g_writes = 0;
static const char *CH[LOG_N] = {"engine", "providers", "tools", "security"};
static const char *LV[] = {"DEBUG", "INFO", "WARN", "ERROR"};

static void open_ch(int i) {
  char p[640]; snprintf(p, sizeof p, "%s/%s.log", g_dir, CH[i]);
  g_f[i] = fopen(p, "a");
}
int log_init(const char *dir, log_lvl_t min, int also_stderr) {
  str_copy(g_dir, sizeof g_dir, dir); g_min = min; g_stderr = also_stderr;
  if (mkdir_p(dir, 0700) != 0) return -1;
  for (int i = 0; i < LOG_N; i++) open_ch(i);
  return 0;
}
static void rotate_if_needed(int i) {
  if (!g_f[i]) return;
  if (ftell(g_f[i]) < 5 * 1024 * 1024) return;
  fclose(g_f[i]); char a[640], b[660];
  snprintf(a, sizeof a, "%s/%s.log", g_dir, CH[i]); snprintf(b, sizeof b, "%s.1", a);
  rename(a, b); open_ch(i);
}
void log_write(log_ch_t ch, log_lvl_t lvl, const char *fmt, ...) {
  if (lvl < g_min) return;
  char msg[4096]; va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
  redact_inplace(msg);
  char ts[32]; time_t t = time(NULL); struct tm tm; gmtime_r(&t, &tm); strftime(ts, sizeof ts, "%Y-%m-%dT%H:%M:%SZ", &tm);
  pthread_mutex_lock(&g_mu);
  if (g_f[ch]) { fprintf(g_f[ch], "%s %s %s\n", ts, LV[lvl], msg); fflush(g_f[ch]); if (++g_writes % 100 == 0) rotate_if_needed(ch); }
  if (g_stderr && (lvl >= L_WARN || ch == LOG_ENGINE)) fprintf(stderr, "[%s] %s %s\n", CH[ch], LV[lvl], msg);
  pthread_mutex_unlock(&g_mu);
}
void log_close(void) {
  pthread_mutex_lock(&g_mu);
  for (int i = 0; i < LOG_N; i++) if (g_f[i]) { fclose(g_f[i]); g_f[i] = NULL; }
  pthread_mutex_unlock(&g_mu);
}
