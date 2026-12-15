#ifndef COMMON_CANCEL_H
#define COMMON_CANCEL_H
typedef struct { volatile int flag; } cancel_t;
void cancel_set(cancel_t *c);
void cancel_reset(cancel_t *c);
/* true when the token is cancelled or the whole process is stopping */
int cancel_is(const cancel_t *c);
/* true only when this specific token was set (ignores process-wide shutdown) */
int cancel_requested(const cancel_t *c);
void global_stop_set(void);
int global_stop_is(void);
#endif
