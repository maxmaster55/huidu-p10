/* Minimal test harness: no deps. */
#ifndef HD_TEST_H
#define HD_TEST_H
#include <stdio.h>
#include <string.h>

static int hd_t_fail = 0, hd_t_checks = 0;

#define CHECK(c) do { hd_t_checks++; if (!(c)) { hd_t_fail++; \
    printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { long long _a = (long long)(a), _b = (long long)(b); \
    hd_t_checks++; if (_a != _b) { hd_t_fail++; \
    printf("  FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, #a, #b, _a, _b); } } while (0)
#define CHECK_MEM(a, b, n) CHECK(memcmp((a), (b), (n)) == 0)

#define HD_TEST_DONE() do { printf("%d checks, %d failed\n", hd_t_checks, hd_t_fail); \
    return hd_t_fail ? 1 : 0; } while (0)
#endif
