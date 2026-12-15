#include "common/cancel.h"
static volatile int g_stop = 0;
void cancel_set(cancel_t *c) { if (c) __atomic_store_n(&c->flag, 1, __ATOMIC_SEQ_CST); }
void cancel_reset(cancel_t *c) { if (c) __atomic_store_n(&c->flag, 0, __ATOMIC_SEQ_CST); }
int cancel_is(const cancel_t *c) { return __atomic_load_n(&g_stop, __ATOMIC_SEQ_CST) || (c && __atomic_load_n(&c->flag, __ATOMIC_SEQ_CST)); }
int cancel_requested(const cancel_t *c) { return c && __atomic_load_n(&c->flag, __ATOMIC_SEQ_CST); }
void global_stop_set(void) { __atomic_store_n(&g_stop, 1, __ATOMIC_SEQ_CST); }
int global_stop_is(void) { return __atomic_load_n(&g_stop, __ATOMIC_SEQ_CST); }
