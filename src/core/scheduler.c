#include "core/scheduler.h"
#include <pthread.h>
#include <stdlib.h>
typedef struct { par_fn fn; void *arg; int idx; } job_t;
static void *run(void *p) { job_t *j = p; j->fn(j->idx, j->arg); return NULL; }
void sched_parallel(int n, par_fn fn, void *arg) {
  if (n <= 0) return;
  if (n == 1) { fn(0, arg); return; }
  pthread_t *th = calloc((size_t)n, sizeof *th); job_t *jobs = calloc((size_t)n, sizeof *jobs); char *ok = calloc((size_t)n, 1);
  for (int i = 0; i < n; i++) { jobs[i].fn = fn; jobs[i].arg = arg; jobs[i].idx = i; ok[i] = pthread_create(&th[i], NULL, run, &jobs[i]) == 0; if (!ok[i]) fn(i, arg); }
  for (int i = 0; i < n; i++) if (ok[i]) pthread_join(th[i], NULL);
  free(th); free(jobs); free(ok);
}
