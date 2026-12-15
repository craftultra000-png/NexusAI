#include "security/net_guard.h"
#include "common/string_utils.h"
#include <arpa/inet.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

static void set_error(char *err, size_t n, const char *message) { if (err && n) snprintf(err, n, "%s", message); }

int net_guard_host(const char *url, char *host, size_t n) {
  if (!url || !host || n == 0) return -1;
  const char *p = strstr(url, "://"); if (!p) return -1; p += 3;
  const char *end = p; while (*end && *end != '/' && *end != '?' && *end != '#') end++;
  const char *at = memchr(p, '@', (size_t)(end - p)); if (at) p = at + 1;
  size_t l = (size_t)(end - p); if (l == 0 || l >= n) return -1;
  char tmp[300]; if (l >= sizeof tmp) return -1; memcpy(tmp, p, l); tmp[l] = 0;
  if (tmp[0] == '[') { char *rb = strchr(tmp, ']'); if (!rb) return -1; *rb = 0; str_copy(host, n, tmp + 1); return 0; }
  char *colon = strrchr(tmp, ':'); if (colon) *colon = 0;
  str_copy(host, n, tmp); return *host ? 0 : -1;
}
static int v4_bad(const unsigned char *b) {
  if (b[0] == 0 || b[0] == 10 || b[0] == 127 || b[0] >= 224) return 1;
  if (b[0] == 100 && (b[1] & 0xc0) == 64) return 1;                         /* shared */
  if (b[0] == 169 && b[1] == 254) return 1;                                /* link-local */
  if (b[0] == 172 && b[1] >= 16 && b[1] <= 31) return 1;
  if (b[0] == 192 && b[1] == 168) return 1;
  if (b[0] == 192 && b[1] == 0 && b[2] == 0) return 1;                     /* special-use */
  if (b[0] == 192 && b[1] == 0 && b[2] == 2) return 1;                     /* documentation */
  if (b[0] == 192 && b[1] == 88 && b[2] == 99) return 1;
  if (b[0] == 198 && (b[1] == 18 || b[1] == 19 || (b[1] == 51 && b[2] == 100))) return 1;
  if (b[0] == 203 && b[1] == 0 && b[2] == 113) return 1;
  return 0;
}
static int addr_bad(const struct addrinfo *a, char *ip, size_t ipn) {
  if (a->ai_family == AF_INET) {
    const struct sockaddr_in *s = (const struct sockaddr_in *)a->ai_addr;
    if (inet_ntop(AF_INET, &s->sin_addr, ip, (socklen_t)ipn) == NULL) return 1;
    return v4_bad((const unsigned char *)&s->sin_addr);
  }
  if (a->ai_family == AF_INET6) {
    const struct sockaddr_in6 *s = (const struct sockaddr_in6 *)a->ai_addr;
    const unsigned char *b = s->sin6_addr.s6_addr;
    if (inet_ntop(AF_INET6, &s->sin6_addr, ip, (socklen_t)ipn) == NULL) return 1;
    if (IN6_IS_ADDR_V4MAPPED(&s->sin6_addr)) return v4_bad(b + 12);
    if (IN6_IS_ADDR_UNSPECIFIED(&s->sin6_addr) || IN6_IS_ADDR_LOOPBACK(&s->sin6_addr) ||
        IN6_IS_ADDR_LINKLOCAL(&s->sin6_addr) || IN6_IS_ADDR_MULTICAST(&s->sin6_addr) ||
        (b[0] & 0xfe) == 0xfc) return 1;
    /* Permit global-unicast space only, excluding the documentation prefix. */
    if ((b[0] & 0xe0) != 0x20) return 1;
    if (b[0] == 0x20 && b[1] == 0x01 && b[2] == 0x0d && b[3] == 0xb8) return 1; /* documentation */
    if (b[0] == 0x20 && b[1] == 0x01 && (b[2] & 0xfe) == 0) return 1; /* special-purpose 2001::/23 */
    if (b[0] == 0x20 && b[1] == 0x02) return 1;                       /* 6to4 */
    if (b[0] == 0x3f && (b[1] & 0xf0) == 0xf0) return 1;              /* documentation */
    return 0;
  }
  return 1;
}
static int parse_port(const char *url, int *port, char *host, size_t hn) {
  const char *scheme = strstr(url, "://"); if (!scheme) return -1;
  int https = (size_t)(scheme - url) == 5 && !memcmp(url, "https", 5);
  const char *p = scheme + 3, *end = p; while (*end && *end != '/' && *end != '?' && *end != '#') end++;
  if (memchr(p, '@', (size_t)(end - p))) return -1; /* URLs with embedded credentials are not allowed. */
  const char *ps = NULL;
  if (*p == '[') {
    const char *rb = memchr(p, ']', (size_t)(end - p)); if (!rb) return -1;
    size_t n = (size_t)(rb - p - 1); if (!n || n >= hn) return -1; memcpy(host, p + 1, n); host[n] = 0;
    if (rb + 1 < end) { if (rb[1] != ':') return -1; ps = rb + 2; }
  } else {
    const char *colon = NULL; for (const char *q = p; q < end; q++) if (*q == ':') { if (colon) return -1; colon = q; }
    const char *he = colon ? colon : end; size_t n = (size_t)(he - p); if (!n || n >= hn) return -1; memcpy(host, p, n); host[n] = 0;
    if (colon) ps = colon + 1;
  }
  if (!ps) { *port = https ? 443 : 80; return 0; }
  if (ps >= end) return -1; int v = 0;
  for (const char *q = ps; q < end; q++) { if (*q < '0' || *q > '9') return -1; int digit = *q - '0'; if (v > (65535 - digit) / 10) return -1; v = v * 10 + digit; }
  if (v < 1) return -1; *port = v; return 0;
}
int net_guard_resolve_url(const char *url, char *curl_resolve, size_t rn, char *err, size_t en) {
  if (curl_resolve && rn) curl_resolve[0] = 0;
  if (!url || !(str_starts(url, "http://") || str_starts(url, "https://"))) { set_error(err, en, "only http/https URLs are allowed"); return -1; }
  char host[256]; int port;
  if (parse_port(url, &port, host, sizeof host) != 0) { set_error(err, en, "invalid URL or embedded credentials"); return -1; }
  struct in_addr literal4; struct in6_addr literal6;
  if (inet_pton(AF_INET, host, &literal4) == 1 || inet_pton(AF_INET6, host, &literal6) == 1) {
    struct addrinfo literal; struct sockaddr_storage storage; memset(&literal, 0, sizeof literal); memset(&storage, 0, sizeof storage);
    literal.ai_addr = (struct sockaddr *)&storage;
    if (inet_pton(AF_INET, host, &literal4) == 1) { struct sockaddr_in *s = (struct sockaddr_in *)&storage; s->sin_family = AF_INET; s->sin_addr = literal4; literal.ai_family = AF_INET; literal.ai_addrlen = sizeof *s; }
    else { struct sockaddr_in6 *s = (struct sockaddr_in6 *)&storage; s->sin6_family = AF_INET6; s->sin6_addr = literal6; literal.ai_family = AF_INET6; literal.ai_addrlen = sizeof *s; }
    char ip[INET6_ADDRSTRLEN] = "";
    if (addr_bad(&literal, ip, sizeof ip)) { set_error(err, en, "address is private, special-use, or non-global; blocked"); return -1; }
    return 0;
  }
  struct addrinfo hints; memset(&hints, 0, sizeof hints); hints.ai_socktype = SOCK_STREAM; hints.ai_family = AF_UNSPEC;
  struct addrinfo *res = NULL;
  if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res) { set_error(err, en, "cannot resolve host"); return -1; }
  char selected[INET6_ADDRSTRLEN] = ""; int bad = 0;
  for (struct addrinfo *a = res; a; a = a->ai_next) {
    char ip[INET6_ADDRSTRLEN] = ""; int is_bad = addr_bad(a, ip, sizeof ip);
    if (is_bad) bad = 1;
    else if (!selected[0]) str_copy(selected, sizeof selected, ip);
  }
  freeaddrinfo(res);
  if (bad || !selected[0]) { set_error(err, en, "address is private, special-use, or non-global; blocked"); return -1; }
  if (curl_resolve && rn) {
    int ipv6 = strchr(selected, ':') != NULL;
    int n = snprintf(curl_resolve, rn, "%s:%d:%s%s%s", host, port, ipv6 ? "[" : "", selected, ipv6 ? "]" : "");
    if (n < 0 || (size_t)n >= rn) { curl_resolve[0] = 0; set_error(err, en, "resolved address entry is too long"); return -1; }
  }
  return 0;
}
int net_guard_check_url(const char *url, char *err, size_t en) {
  return net_guard_resolve_url(url, NULL, 0, err, en);
}
