#include "test_harness.h"
#include "providers/http_client.h"
#include <arpa/inet.h>
#include <pthread.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

struct server_ctx { int fd; };
static void *serve_one(void *arg) {
  struct server_ctx *ctx = arg; int c = accept(ctx->fd, NULL, NULL);
  if (c >= 0) {
    char req[1024]; (void)recv(c, req, sizeof req, 0);
    const char body[] = "local provider remains reachable";
    char resp[256]; int n = snprintf(resp, sizeof resp, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\nConnection: close\r\nContent-Type: text/plain\r\n\r\n%s", sizeof body - 1, body);
    (void)send(c, resp, (size_t)n, 0); close(c);
  }
  close(ctx->fd); return NULL;
}
int main(void) {
  int fd = socket(AF_INET, SOCK_STREAM, 0); CHECK(fd >= 0);
  struct sockaddr_in addr; memset(&addr, 0, sizeof addr); addr.sin_family = AF_INET; addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK); addr.sin_port = 0;
  CHECK(bind(fd, (struct sockaddr *)&addr, sizeof addr) == 0); CHECK(listen(fd, 1) == 0);
  socklen_t alen = sizeof addr; CHECK(getsockname(fd, (struct sockaddr *)&addr, &alen) == 0);
  struct server_ctx ctx = {fd}; pthread_t th; CHECK(pthread_create(&th, NULL, serve_one, &ctx) == 0);
  CHECK(http_global_init() == 0);
  char url[128]; snprintf(url, sizeof url, "http://127.0.0.1:%u/v1/models", (unsigned)ntohs(addr.sin_port));
  http_req_t local = {"GET", url, NULL, 0, NULL, 0, 3, 2, 0, 1024, NULL, 0}; http_resp_t response;
  CHECK(http_perform(&local, &response) == 0 && response.status == 200 && response.body && strstr(response.body, "local provider remains reachable"));
  http_resp_free(&response);
  http_req_t guarded = {"GET", url, NULL, 0, NULL, 0, 3, 2, 0, 1024, NULL, 1};
  CHECK(http_perform(&guarded, &response) != 0 && response.err == E_PROVIDER);
  pthread_join(th, NULL); http_global_cleanup(); DONE();
}
