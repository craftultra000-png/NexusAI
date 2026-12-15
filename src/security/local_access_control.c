#include "security/local_access_control.h"
#include "common/ids.h"
#include "common/string_utils.h"
#include "security/redaction.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static char g_token[80];
static int g_port;

int lac_init(const char *dir, int port) {
  g_port = port;
  char p[800]; snprintf(p, sizeof p, "%s/session.token", dir);
  char *v = file_read_all(p, NULL, 256);
  if (v) { char *t = str_trim(v); if (strlen(t) == 64) { str_copy(g_token, sizeof g_token, t); free(v); redaction_register(g_token); return 0; } free(v); }
  random_hex(g_token, 32);
  if (file_write_all(p, g_token, strlen(g_token), 0600) != 0) return -1;
  chmod(p, 0600); redaction_register(g_token); return 0;
}
const char *lac_token(void) { return g_token; }
int lac_check_host(const char *h) {
  if (!h) return 0;
  char a[64], b[64]; snprintf(a, sizeof a, "127.0.0.1:%d", g_port); snprintf(b, sizeof b, "localhost:%d", g_port);
  return strcasecmp(h, a) == 0 || strcasecmp(h, b) == 0;
}
int lac_check_origin(const char *o, int require) {
  if (!o || !*o) return !require;
  char a[96], b[96]; snprintf(a, sizeof a, "http://127.0.0.1:%d", g_port); snprintf(b, sizeof b, "http://localhost:%d", g_port);
  return strcmp(o, a) == 0 || strcmp(o, b) == 0;
}
static int ct_eq(const char *a, const char *b) {
  size_t la = strlen(a), lb = strlen(b); unsigned char d = (unsigned char)(la != lb);
  for (size_t i = 0; i < la && i < lb; i++) d |= (unsigned char)(a[i] ^ b[i]);
  return d == 0;
}
int lac_check_auth(const char *cookie, const char *hdr) {
  if (hdr && ct_eq(hdr, g_token)) return 1;
  if (!cookie) return 0;
  const char *p = strstr(cookie, "aip_session="); if (!p) return 0;
  p += 12; char tok[96]; size_t n = 0; while (p[n] && p[n] != ';' && n < sizeof tok - 1) { tok[n] = p[n]; n++; } tok[n] = 0;
  return ct_eq(tok, g_token);
}

int lac_rotate(const char *dir) {
  char old[80]; str_copy(old, sizeof old, g_token); random_hex(g_token, 32);
  char p[800]; snprintf(p, sizeof p, "%s/session.token", dir);
  if (file_write_all(p, g_token, strlen(g_token), 0600) != 0) { str_copy(g_token, sizeof g_token, old); return -1; }
  chmod(p, 0600); redaction_register(g_token); return 0;
}
