#ifndef TEST_HARNESS_H
#define TEST_HARNESS_H
#include <stdio.h>
static int t_fail = 0, t_n = 0;
#define CHECK(c) do { t_n++; if (!(c)) { t_fail++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define DONE() do { printf("  %d checks, %d failed\n", t_n, t_fail); return t_fail ? 1 : 0; } while (0)
#endif
