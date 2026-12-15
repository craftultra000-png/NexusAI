#ifndef COMMON_MEMORY_H
#define COMMON_MEMORY_H
#include <stddef.h>
void *xmalloc(size_t n);
void *xcalloc(size_t a, size_t b);
void *xrealloc(void *p, size_t n);
#endif
