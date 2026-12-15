#include "tools/tools_impl.h"
#include "common/string_utils.h"
#include <pthread.h>
#include <string.h>
#include <time.h>

#define NLOCK 64
static char g_paths[NLOCK][PATH_MAX]; static int g_used[NLOCK];
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t g_cv = PTHREAD_COND_INITIALIZER;

void path_lock_acquire(const char *path, cancel_t *c) {
  pthread_mutex_lock(&g_mu);
  for (;;) {
    int held = 0, free_slot = -1;
    for (int i = 0; i < NLOCK; i++) { if (g_used[i] && !strcmp(g_paths[i], path)) held = 1; if (!g_used[i] && free_slot < 0) free_slot = i; }
    if (!held && free_slot >= 0) { g_used[free_slot] = 1; str_copy(g_paths[free_slot], PATH_MAX, path); break; }
    if (cancel_is(c)) break;
    struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_nsec += 200 * 1000000L; if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
    pthread_cond_timedwait(&g_cv, &g_mu, &ts);
  }
  pthread_mutex_unlock(&g_mu);
}
void path_lock_release(const char *path) {
  pthread_mutex_lock(&g_mu);
  for (int i = 0; i < NLOCK; i++) if (g_used[i] && !strcmp(g_paths[i], path)) { g_used[i] = 0; break; }
  pthread_cond_broadcast(&g_cv); pthread_mutex_unlock(&g_mu);
}
