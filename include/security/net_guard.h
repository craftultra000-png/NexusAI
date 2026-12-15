#ifndef SEC_NET_GUARD_H
#define SEC_NET_GUARD_H
#include <stddef.h>
/* only http/https to public addresses (blocks loopback, private, link-local) */
int net_guard_check_url(const char *url, char *err, size_t n);
/* also emits a libcurl CURLOPT_RESOLVE entry to pin the validated DNS answer */
int net_guard_resolve_url(const char *url, char *curl_resolve, size_t resolve_n, char *err, size_t n);
int net_guard_host(const char *url, char *host, size_t n);
#endif
