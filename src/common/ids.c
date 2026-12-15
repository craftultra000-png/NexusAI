#include "common/ids.h"
#include "common/time_utils.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void random_bytes(void *buf, size_t n) {
  FILE *f = fopen("/dev/urandom", "rb");
  if (f) { size_t r = fread(buf, 1, n, f); fclose(f); if (r == n) return; }
  unsigned char *p = buf; srand((unsigned)now_ms());
  for (size_t i = 0; i < n; i++) p[i] = (unsigned char)(rand() >> 3);
}
void random_hex(char *out, size_t nbytes) {
  unsigned char b[64]; if (nbytes > sizeof b) nbytes = sizeof b;
  random_bytes(b, nbytes);
  for (size_t i = 0; i < nbytes; i++) sprintf(out + 2 * i, "%02x", b[i]);
  out[2 * nbytes] = 0;
}
void id_new(const char *prefix, char out[ID_LEN]) {
  char hex[17]; random_hex(hex, 8);
  snprintf(out, ID_LEN, "%.12s_%s", prefix, hex);
}
int id_valid(const char *id) {
  if (!id) return 0;
  size_t n = strlen(id); if (n < 3 || n >= ID_LEN) return 0;
  for (size_t i = 0; i < n; i++) if (!(isalnum((unsigned char)id[i]) || id[i] == '_' || id[i] == '-')) return 0;
  return 1;
}
