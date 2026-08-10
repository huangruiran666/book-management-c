#ifndef TEST_FRAMEWORK_H
#define TEST_FRAMEWORK_H

#include <stdio.h>

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define RUN_TEST(fn) do { \
    g_tests_run++; \
    printf("  %-55s ", #fn); \
    fflush(stdout); \
    if (fn()) { printf("OK\n"); } else { printf("FAIL\n"); g_tests_failed++; } \
} while (0)

#define TEST_ASSERT(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "\n    assertion failed: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
        return 0; \
    } \
} while (0)

#define TEST_SUMMARY() \
    (printf("\n%d/%d tests passed\n", g_tests_run - g_tests_failed, g_tests_run), \
     g_tests_failed == 0 ? 0 : 1)

#endif
