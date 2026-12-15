#include "common/string_utils.h"
#include "common/memory.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void sb_init(sb_t *s) { s->d = NULL; s->n = 0; s->cap = 0; }
void sb_free(sb_t *s) { free(s->d); sb_init(s); }
static void sb_reserve(sb_t *s, size_t extra) {
  if (s->d && s->n + extra + 1 <= s->cap) return;
  size_t c = s->cap ? s->cap : 256;
  while (c < s->n + extra + 1) c *= 2;
  s->d = xrealloc(s->d, c); s->cap = c;
}
void sb_appendn(sb_t *s, const char *str, size_t n) {
  if (!s->d) { sb_reserve(s, n); s->d[0] = 0; }
  if (!str || !n) return;
  sb_reserve(s, n); memcpy(s->d + s->n, str, n); s->n += n; s->d[s->n] = 0;
}
void sb_append(sb_t *s, const char *str) { sb_appendn(s, str, str ? strlen(str) : 0); }
void sb_appendf(sb_t *s, const char *fmt, ...) {
  va_list ap, ap2; va_start(ap, fmt); va_copy(ap2, ap);
  int n = vsnprintf(NULL, 0, fmt, ap); va_end(ap);
  if (n > 0) { sb_reserve(s, (size_t)n); vsnprintf(s->d + s->n, (size_t)n + 1, fmt, ap2); s->n += (size_t)n; }
  va_end(ap2);
}
char *sb_take(sb_t *s) {
  if (!s->d) return str_dup("");
  char *r = s->d; sb_init(s); return r;
}
char *str_dup(const char *s) { if (!s) return NULL; size_t n = strlen(s); char *r = xmalloc(n + 1); memcpy(r, s, n + 1); return r; }
char *str_fmt(const char *fmt, ...) {
  va_list ap, ap2; va_start(ap, fmt); va_copy(ap2, ap);
  int n = vsnprintf(NULL, 0, fmt, ap); va_end(ap);
  char *r = xmalloc((size_t)(n < 0 ? 0 : n) + 1);
  vsnprintf(r, (size_t)(n < 0 ? 0 : n) + 1, fmt, ap2); va_end(ap2); return r;
}
void str_copy(char *dst, size_t n, const char *src) {
  if (!n) return;
  if (!src) { dst[0] = 0; return; }
  size_t l = strlen(src); if (l >= n) l = utf8_safe_len(src, n - 1);
  memcpy(dst, src, l); dst[l] = 0;
}
int str_starts(const char *s, const char *p) { return s && p && strncmp(s, p, strlen(p)) == 0; }
int str_ends(const char *s, const char *suf) {
  if (!s || !suf) return 0;
  size_t a = strlen(s), b = strlen(suf);
  return a >= b && strcmp(s + a - b, suf) == 0;
}
char *str_trim(char *s) {
  if (!s) return s;
  while (*s && isspace((unsigned char)*s)) s++;
  size_t n = strlen(s); while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
  return s;
}
int str_icontains(const char *h, const char *n) { return h && n && strcasestr(h, n) != NULL; }
void str_lower(char *s) { for (; s && *s; s++) *s = (char)tolower((unsigned char)*s); }
size_t utf8_safe_len(const char *s, size_t max) {
  size_t len = strlen(s); if (len <= max) return len;
  while (max > 0 && ((unsigned char)s[max] & 0xC0) == 0x80) max--;
  return max;
}
char *str_truncate_dup(const char *s, size_t max) {
  if (!s) return str_dup("");
  if (strlen(s) <= max) return str_dup(s);
  size_t l = utf8_safe_len(s, max); sb_t b; sb_init(&b); sb_appendn(&b, s, l); sb_append(&b, "\n...[truncated]"); return sb_take(&b);
}
char *file_read_all(const char *path, size_t *len, size_t max) {
  FILE *f = fopen(path, "rb"); if (!f) return NULL;
  sb_t b; sb_init(&b); char buf[8192]; size_t r, total = 0;
  while ((r = fread(buf, 1, sizeof buf, f)) > 0) {
    total += r; if (max && total > max) { sb_free(&b); fclose(f); errno = EFBIG; return NULL; }
    sb_appendn(&b, buf, r);
  }
  fclose(f); if (len) *len = total; return sb_take(&b);
}
int file_write_all(const char *path, const char *data, size_t len, int mode) {
  char tmp[1100]; snprintf(tmp, sizeof tmp, "%s.tmp.%d", path, (int)getpid());
  int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, mode); if (fd < 0) return -1;
  size_t off = 0; while (off < len) { ssize_t w = write(fd, data + off, len - off); if (w < 0) { if (errno == EINTR) continue; close(fd); unlink(tmp); return -1; } off += (size_t)w; }
  fsync(fd); close(fd);
  if (rename(tmp, path) != 0) { unlink(tmp); return -1; }
  return 0;
}
int mkdir_p(const char *path, int mode) {
  char tmp[1024]; str_copy(tmp, sizeof tmp, path);
  for (char *p = tmp + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(tmp, (mode_t)mode); *p = '/'; }
  if (mkdir(tmp, (mode_t)mode) != 0 && errno != EEXIST) return -1;
  return 0;
}
