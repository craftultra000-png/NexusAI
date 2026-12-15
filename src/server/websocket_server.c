#include "server/http_server.h"
#include "common/memory.h"
#include "common/cancel.h"
#include "common/string_utils.h"
#include "observability/logger.h"
#include "storage/repository.h"
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/* ---- SHA-1 + base64 (RFC 3174 / RFC 4648), only for the WebSocket handshake ---- */
typedef struct { uint32_t h[5]; uint64_t len; unsigned char buf[64]; size_t n; } sha1_t;
#define ROL(x, c) (((x) << (c)) | ((x) >> (32 - (c))))
static void sha1_block(sha1_t *s, const unsigned char *p) {
  uint32_t w[80], a, b, c, d, e, f, k, t;
  for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
  for (int i = 16; i < 80; i++) w[i] = ROL(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
  a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4];
  for (int i = 0; i < 80; i++) {
    if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; } else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
    else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; } else { f = b ^ c ^ d; k = 0xCA62C1D6; }
    t = ROL(a, 5) + f + e + k + w[i]; e = d; d = c; c = ROL(b, 30); b = a; a = t;
  }
  s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e;
}
static void sha1(const unsigned char *data, size_t len, unsigned char out[20]) {
  sha1_t s = {{0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0}, 0, {0}, 0};
  size_t i = 0; for (; i + 64 <= len; i += 64) sha1_block(&s, data + i);
  unsigned char tail[128]; size_t rem = len - i; memcpy(tail, data + i, rem); tail[rem++] = 0x80;
  size_t pad = rem <= 56 ? 64 : 128; memset(tail + rem, 0, pad - rem); uint64_t bits = (uint64_t)len * 8;
  for (int k = 0; k < 8; k++) tail[pad - 1 - (size_t)k] = (unsigned char)(bits >> (8 * k));
  sha1_block(&s, tail); if (pad == 128) sha1_block(&s, tail + 64);
  for (int k = 0; k < 5; k++) { out[4 * k] = (unsigned char)(s.h[k] >> 24); out[4 * k + 1] = (unsigned char)(s.h[k] >> 16); out[4 * k + 2] = (unsigned char)(s.h[k] >> 8); out[4 * k + 3] = (unsigned char)s.h[k]; }
}
static void b64(const unsigned char *in, size_t n, char *out) {
  static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
    out[o++] = T[v >> 18 & 63]; out[o++] = T[v >> 12 & 63]; out[o++] = i + 1 < n ? T[v >> 6 & 63] : '='; out[o++] = i + 2 < n ? T[v & 63] : '=';
  }
  out[o] = 0;
}

/* ---- client registry ---- */
#define MAXC 32
static struct { int fd; int used; pthread_mutex_t mu; } g_c[MAXC];
static pthread_mutex_t g_reg = PTHREAD_MUTEX_INITIALIZER;
int ws_client_count(void) { int n = 0; pthread_mutex_lock(&g_reg); for (int i = 0; i < MAXC; i++) if (g_c[i].used) n++; pthread_mutex_unlock(&g_reg); return n; }

void ws_close_all(void) {
  pthread_mutex_lock(&g_reg); for (int i = 0; i < MAXC; i++) if (g_c[i].used) shutdown(g_c[i].fd, SHUT_RDWR); pthread_mutex_unlock(&g_reg);
}
static int send_all(int fd, const void *buf, size_t n) {
  const char *p = buf; while (n) { ssize_t w = send(fd, p, n, MSG_NOSIGNAL); if (w < 0) { if (errno == EINTR) continue; return -1; } p += w; n -= (size_t)w; }
  return 0;
}
static int send_frame(int fd, int opcode, const char *data, size_t len) {
  unsigned char h[10]; size_t hl = 0; h[hl++] = (unsigned char)(0x80 | opcode);
  if (len < 126) h[hl++] = (unsigned char)len; else if (len < 65536) { h[hl++] = 126; h[hl++] = (unsigned char)(len >> 8); h[hl++] = (unsigned char)len; }
  else { h[hl++] = 127; for (int i = 7; i >= 0; i--) h[hl++] = (unsigned char)((uint64_t)len >> (8 * i)); }
  if (send_all(fd, h, hl) != 0) return -1; return len ? send_all(fd, data, len) : 0;
}
void ws_broadcast(const char *json) {
  size_t len = strlen(json);
  for (int i = 0; i < MAXC; i++) {
    pthread_mutex_lock(&g_reg); int used = g_c[i].used, fd = g_c[i].fd; pthread_mutex_unlock(&g_reg);
    if (!used) continue;
    pthread_mutex_lock(&g_c[i].mu); int rc = send_frame(fd, 1, json, len); pthread_mutex_unlock(&g_c[i].mu);
    if (rc != 0) shutdown(fd, SHUT_RDWR);
  }
}
static int read_full(int fd, unsigned char *buf, size_t n) {
  size_t got = 0;
  while (got < n) {
    if (global_stop_is()) return -1;
    struct pollfd pf = {fd, POLLIN, 0}; int pr = poll(&pf, 1, 1000);
    if (pr < 0) { if (errno == EINTR) continue; return -1; }
    if (pr == 0) continue;
    ssize_t r = recv(fd, buf + got, n - got, 0); if (r <= 0) return -1; got += (size_t)r;
  }
  return 0;
}
int ws_serve(int fd, const char *key) {
  char cat[200]; snprintf(cat, sizeof cat, "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
  unsigned char dig[20]; sha1((const unsigned char *)cat, strlen(cat), dig); char acc[40]; b64(dig, 20, acc);
  char resp[300]; int rl = snprintf(resp, sizeof resp, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n", acc);
  if (send_all(fd, resp, (size_t)rl) != 0) return -1;
  int slot = -1; pthread_mutex_lock(&g_reg);
  for (int i = 0; i < MAXC; i++) if (!g_c[i].used) { slot = i; g_c[i].used = 1; g_c[i].fd = fd; pthread_mutex_init(&g_c[i].mu, NULL); break; }
  pthread_mutex_unlock(&g_reg);
  if (slot < 0) { send_frame(fd, 8, "", 0); return -1; }
  char hello[100]; snprintf(hello, sizeof hello, "{\"type\":\"hello\",\"v\":1,\"last_seq\":%lld}", (long long)event_last_seq());
  pthread_mutex_lock(&g_c[slot].mu); send_frame(fd, 1, hello, strlen(hello)); pthread_mutex_unlock(&g_c[slot].mu);
  LOGI(LOG_ENGINE, "websocket client connected (%d total)", ws_client_count());
  for (;;) {
    unsigned char h[2]; if (read_full(fd, h, 2) != 0) break;
    int op = h[0] & 0x0F, masked = h[1] & 0x80; uint64_t len = h[1] & 0x7F;
    if (len == 126) { unsigned char e[2]; if (read_full(fd, e, 2)) break; len = (uint64_t)e[0] << 8 | e[1]; }
    else if (len == 127) { unsigned char e[8]; if (read_full(fd, e, 8)) break; len = 0; for (int i = 0; i < 8; i++) len = len << 8 | e[i]; }
    if (!masked || len > 65536) break;
    unsigned char mask[4]; if (read_full(fd, mask, 4)) break;
    unsigned char *pl = xmalloc((size_t)len + 1); if (len && read_full(fd, pl, (size_t)len)) { free(pl); break; }
    for (size_t i = 0; i < len; i++) pl[i] ^= mask[i % 4]; pl[len] = 0;
    int stop = 0;
    pthread_mutex_lock(&g_c[slot].mu);
    if (op == 8) { send_frame(fd, 8, "", 0); stop = 1; }
    else if (op == 9) send_frame(fd, 10, (const char *)pl, (size_t)len);
    else if (op == 1 && strstr((const char *)pl, "ping")) send_frame(fd, 1, "{\"type\":\"pong\"}", 15);
    pthread_mutex_unlock(&g_c[slot].mu); free(pl); if (stop) break;
  }
  pthread_mutex_lock(&g_reg); g_c[slot].used = 0; pthread_mutex_unlock(&g_reg);
  LOGI(LOG_ENGINE, "websocket client disconnected");
  return 0;
}
