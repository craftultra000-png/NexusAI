#include "core/shutdown.h"
#include "common/cancel.h"
#include "common/time_utils.h"
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

static void on_signal(int s) { (void)s; global_stop_set(); }
void shutdown_install_handlers(void) {
  struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_handler = on_signal; sigaction(SIGINT, &sa, NULL); sigaction(SIGTERM, &sa, NULL);
  signal(SIGPIPE, SIG_IGN);
}
static void *later(void *p) { int ms = (int)(long)p; sleep_ms(ms); global_stop_set(); return NULL; }
void shutdown_request_async(int delay_ms) { pthread_t th; if (pthread_create(&th, NULL, later, (void *)(long)delay_ms) == 0) pthread_detach(th); }
