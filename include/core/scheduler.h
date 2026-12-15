#ifndef CORE_SCHEDULER_H
#define CORE_SCHEDULER_H
typedef void (*par_fn)(int idx, void *arg);
/* runs fn(0..n-1) in parallel threads and waits for all (per-provider limits are enforced by the provider layer) */
void sched_parallel(int n, par_fn fn, void *arg);
#endif
