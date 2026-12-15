#include "server/http_server.h"
#include "common/cancel.h"
#include "common/memory.h"
#include "common/string_utils.h"
#include "core/event_bus.h"
#include "observability/logger.h"
#include "observability/metrics.h"
#include "protocol/json_codec.h"
#include "security/local_access_control.h"
#include "server/http_types.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

static const app_config_t *g_cfg;
static int g_conns = 0;

static int send_all(int fd, const char *p, size_t n) {
  while (n) { ssize_t w = send(fd, p, n, MSG_NOSIGNAL); if (w < 0) { if (errno == EINTR) continue; return -1; } p += w; n -= (size_t)w; }
  return 0;
}
static const char *reason(int s) {
  switch (s) { case 200: return "OK"; case 302: return "Found"; case 400: return "Bad Request"; case 401: return "Unauthorized"; case 403: return "Forbidden"; case 404: return "Not Found";
    case 405: return "Method Not Allowed"; case 409: return "Conflict"; case 413: return "Payload Too Large"; case 500: return "Internal Server Error"; case 503: return "Service Unavailable"; default: return "OK"; }
}
static void send_response(int fd, const http_request_t *rq, http_response_t *rs) {
  char hdr[1400]; int port = g_cfg->port;
  int n = snprintf(hdr, sizeof hdr,
    "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\n"
    "Referrer-Policy: no-referrer\r\nContent-Security-Policy: default-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'self' ws://127.0.0.1:%d ws://localhost:%d; frame-ancestors 'none'\r\n%s\r\n",
    rs->status, reason(rs->status), rs->ctype[0] ? rs->ctype : "text/plain", rs->len, port, port, rs->headers);
  (void)rq; send_all(fd, hdr, (size_t)n); if (rs->len && rs->body) send_all(fd, rs->body, rs->len);
}
static void simple_error(http_response_t *rs, int status, const char *code, const char *msg) { resp_error(rs, status, code, msg); }

static int read_request(int fd, http_request_t *rq, int max_body, int *err_status) {
  memset(rq, 0, sizeof *rq); rq->fd = fd; *err_status = 400;
  char *buf = xmalloc(16384 + 1); size_t n = 0; char *end = NULL;
  while (!end) {
    if (n >= 16384) { free(buf); return -1; }
    ssize_t r = recv(fd, buf + n, 16384 - n, 0); if (r <= 0) { free(buf); return -1; }
    n += (size_t)r; buf[n] = 0; end = strstr(buf, "\r\n\r\n");
  }
  size_t hlen = (size_t)(end - buf) + 4; *end = 0;
  char *sp = NULL, *line = strtok_r(buf, "\r\n", &sp); char target[1600] = "";
  if (!line || sscanf(line, "%7s %1599s", rq->method, target) != 2) { free(buf); return -1; }
  char *q = strchr(target, '?'); if (q) { *q = 0; str_copy(rq->query, sizeof rq->query, q + 1); } str_copy(rq->path, sizeof rq->path, target);
  size_t clen = 0;
  for (char *l = strtok_r(NULL, "\r\n", &sp); l; l = strtok_r(NULL, "\r\n", &sp)) {
    char *c = strchr(l, ':'); if (!c) continue; *c = 0; char *v = c + 1; while (*v == ' ') v++;
    if (!strcasecmp(l, "Host")) str_copy(rq->host, sizeof rq->host, v);
    else if (!strcasecmp(l, "Origin")) str_copy(rq->origin, sizeof rq->origin, v);
    else if (!strcasecmp(l, "Cookie")) str_copy(rq->cookie, sizeof rq->cookie, v);
    else if (!strcasecmp(l, "X-Session-Token")) str_copy(rq->token_hdr, sizeof rq->token_hdr, v);
    else if (!strcasecmp(l, "Content-Type")) str_copy(rq->content_type, sizeof rq->content_type, v);
    else if (!strcasecmp(l, "Upgrade")) str_copy(rq->upgrade, sizeof rq->upgrade, v);
    else if (!strcasecmp(l, "Sec-WebSocket-Key")) str_copy(rq->ws_key, sizeof rq->ws_key, v);
    else if (!strcasecmp(l, "Content-Length")) clen = (size_t)strtoull(v, NULL, 10);
  }
  if (clen > (size_t)max_body) { free(buf); *err_status = 413; return -1; }
  if (clen) {
    rq->body = xmalloc(clen + 1); size_t have = n > hlen ? n - hlen : 0; if (have > clen) have = clen;
    memcpy(rq->body, buf + hlen, have);
    while (have < clen) { ssize_t r = recv(fd, rq->body + have, clen - have, 0); if (r <= 0) { free(buf); free(rq->body); rq->body = NULL; return -1; } have += (size_t)r; }
    rq->body[clen] = 0; rq->body_len = clen;
  }
  free(buf); return 0;
}
static const char *mime(const char *p) {
  if (str_ends(p, ".html")) return "text/html; charset=utf-8"; if (str_ends(p, ".css")) return "text/css; charset=utf-8"; if (str_ends(p, ".js") || str_ends(p, ".mjs")) return "text/javascript; charset=utf-8";
  if (str_ends(p, ".json")) return "application/json"; if (str_ends(p, ".svg")) return "image/svg+xml"; if (str_ends(p, ".png") || str_ends(p, ".apng")) return "image/png"; if (str_ends(p, ".webp")) return "image/webp";
  if (str_ends(p, ".gif")) return "image/gif"; if (str_ends(p, ".ico")) return "image/x-icon"; if (str_ends(p, ".woff2")) return "font/woff2"; return "application/octet-stream";
}
static void serve_static(const http_request_t *rq, http_response_t *rs) {
  const char *p = rq->path; if (!strcmp(p, "/")) p = "/index.html";
  if (strstr(p, "..") || strchr(p, '\\') || p[0] != '/') { simple_error(rs, 400, "bad_path", "invalid path"); return; }
  char full[1400]; snprintf(full, sizeof full, "%s%s", g_cfg->web_dir, p); struct stat st;
  if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) { simple_error(rs, 404, "not_found", "not found"); return; }
  size_t len; char *data = file_read_all(full, &len, 20 << 20); if (!data) { simple_error(rs, 500, "io", "cannot read file"); return; }
  rs->status = 200; str_copy(rs->ctype, sizeof rs->ctype, mime(p)); rs->body = data; rs->len = len;
}
static void handle(int fd) {
  struct timeval tv = {15, 0}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  http_request_t rq; http_response_t rs; memset(&rs, 0, sizeof rs); int es;
  if (read_request(fd, &rq, g_cfg->max_body_bytes, &es) != 0) { simple_error(&rs, es, "bad_request", "malformed request"); send_response(fd, &rq, &rs); free(rs.body); return; }
  metric_add(M_HTTP_REQUESTS, 1);
  if (!lac_check_host(rq.host)) { LOGW(LOG_SECURITY, "rejected request with bad Host header"); simple_error(&rs, 403, "forbidden_host", "unexpected Host header"); goto out; }
  int is_api = str_starts(rq.path, "/api/"), is_ws = !strcmp(rq.path, "/ws");
  if (is_ws) {
    if (strcasecmp(rq.upgrade, "websocket") != 0 || !rq.ws_key[0]) { simple_error(&rs, 400, "bad_request", "websocket upgrade required"); goto out; }
    if (!lac_check_origin(rq.origin, 1) || !lac_check_auth(rq.cookie, rq.token_hdr)) { LOGW(LOG_SECURITY, "websocket rejected (origin/auth)"); simple_error(&rs, 403, "forbidden", "origin or session not allowed"); goto out; }
    struct timeval none = {0, 0}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &none, sizeof none);
    ws_serve(fd, rq.ws_key); free(rq.body); return;
  }
  if (is_api) {
    if (!lac_check_auth(rq.cookie, rq.token_hdr)) { simple_error(&rs, 401, "unauthorized", "open the engine URL printed in Termux to start a session"); goto out; }
    if (strcmp(rq.method, "GET") && !lac_check_origin(rq.origin, 0)) { LOGW(LOG_SECURITY, "rejected cross-origin %s %s", rq.method, rq.path); simple_error(&rs, 403, "forbidden_origin", "cross-origin request blocked"); goto out; }
    if (!api_route(&rq, &rs)) simple_error(&rs, 404, "not_found", "unknown API route");
    goto out;
  }
  if (strcmp(rq.method, "GET") && strcmp(rq.method, "HEAD")) { simple_error(&rs, 405, "method_not_allowed", "GET only"); goto out; }
  { char tok[100] = ""; if (!strcmp(rq.path, "/") && query_param(&rq, "token", tok, sizeof tok) && lac_check_auth(NULL, tok)) {
      rs.status = 302; snprintf(rs.headers, sizeof rs.headers, "Location: /\r\nSet-Cookie: aip_session=%s; Path=/; HttpOnly; SameSite=Strict\r\n", tok); str_copy(rs.ctype, sizeof rs.ctype, "text/plain"); goto out; } }
  serve_static(&rq, &rs);
out:
  send_response(fd, &rq, &rs); free(rs.body); free(rq.body);
}
static void *conn_thread(void *arg) {
  int fd = (int)(long)arg; handle(fd); close(fd);
  __atomic_fetch_sub(&g_conns, 1, __ATOMIC_SEQ_CST); return NULL;
}
int http_server_start(const app_config_t *cfg) {
  g_cfg = cfg; int s = socket(AF_INET, SOCK_STREAM, 0); if (s < 0) return -1;
  int one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((uint16_t)cfg->port); inet_pton(AF_INET, cfg->bind_addr, &a.sin_addr);
  if (bind(s, (struct sockaddr *)&a, sizeof a) != 0) { LOGE(LOG_ENGINE, "cannot bind %s:%d: %s", cfg->bind_addr, cfg->port, strerror(errno)); close(s); return -1; }
  if (listen(s, 64) != 0) { close(s); return -1; }
  LOGI(LOG_ENGINE, "listening on http://%s:%d", cfg->bind_addr, cfg->port);
  while (!global_stop_is()) {
    struct pollfd pf = {s, POLLIN, 0}; int pr = poll(&pf, 1, 400); if (pr <= 0) continue;
    int c = accept(s, NULL, NULL); if (c < 0) continue;
    if (__atomic_add_fetch(&g_conns, 1, __ATOMIC_SEQ_CST) > cfg->max_conns) { __atomic_fetch_sub(&g_conns, 1, __ATOMIC_SEQ_CST); const char *r = "HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"; send_all(c, r, strlen(r)); close(c); continue; }
    pthread_t th; if (pthread_create(&th, NULL, conn_thread, (void *)(long)c) != 0) { __atomic_fetch_sub(&g_conns, 1, __ATOMIC_SEQ_CST); close(c); continue; }
    pthread_detach(th);
  }
  close(s); return 0;
}
