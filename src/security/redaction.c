#include "security/redaction.h"
#include "common/string_utils.h"
#include <ctype.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SECRETS 64
static char *g_secrets[MAX_SECRETS];
static int g_n = 0;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;

void redaction_register(const char *secret) {
  if (!secret || strlen(secret) < 8) return;
  pthread_mutex_lock(&g_mu);
  for (int i = 0; i < g_n; i++) if (strcmp(g_secrets[i], secret) == 0) { pthread_mutex_unlock(&g_mu); return; }
  if (g_n < MAX_SECRETS) g_secrets[g_n++] = str_dup(secret);
  pthread_mutex_unlock(&g_mu);
}
static int tok_char(char c) { return isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.'; }
static void replace_span(char *buf, size_t start, size_t len, const char *rep) {
  size_t rl = strlen(rep), tail = strlen(buf + start + len);
  memmove(buf + start + rl, buf + start + len, tail + 1); memcpy(buf + start, rep, rl);
}
void redact_inplace(char *buf) {
  if (!buf) return;
  pthread_mutex_lock(&g_mu);
  for (int i = 0; i < g_n; i++) {
    size_t sl = strlen(g_secrets[i]); char *p;
    while ((p = strstr(buf, g_secrets[i])) != NULL) replace_span(buf, (size_t)(p - buf), sl, "***");
  }
  pthread_mutex_unlock(&g_mu);
  static const char *PFX[] = {"AIza", "gsk_", "sk-or-", "sk-", "tvly-", "BSA"};
  for (size_t k = 0; k < sizeof PFX / sizeof PFX[0]; k++) {
    char *p = buf;
    while ((p = strstr(p, PFX[k])) != NULL) {
      size_t pl = strlen(PFX[k]), n = 0; while (tok_char(p[pl + n])) n++;
      if (n >= 16) { replace_span(buf, (size_t)(p - buf), pl + n, "[REDACTED]"); p += 10; } else p += pl;
    }
  }
  char *p = buf;
  while ((p = strstr(p, "Bearer ")) != NULL) {
    p += 7; size_t n = 0; while (tok_char(p[n])) n++;
    if (n >= 12) { replace_span(buf, (size_t)(p - buf), n, "[REDACTED]"); p += 10; }
  }
}
char *redact_dup(const char *s) { char *r = str_dup(s ? s : ""); redact_inplace(r); return r; }
