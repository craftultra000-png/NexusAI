#ifndef COMMON_TIME_UTILS_H
#define COMMON_TIME_UTILS_H
#include <stdint.h>
int64_t now_ms(void);
int64_t mono_ms(void);
void iso_now(char out[32]);
void sleep_ms(int ms);
#endif
