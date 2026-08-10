#include "test_framework.h"
#include "arena.h"
#include <string.h>

static int test_basic_strndup(void) {
    Arena a;
    TEST_ASSERT(arena_init(&a, 0) == 0);
    const char *s = arena_strndup(&a, "hello", 5);
    TEST_ASSERT(s != NULL);
    TEST_ASSERT(strcmp(s, "hello") == 0);
    arena_destroy(&a);
    return 1;
}

static int test_multiple_allocations_share_one_block(void) {
    Arena a;
    TEST_ASSERT(arena_init(&a, 4096) == 0);
    const char *s1 = arena_strndup(&a, "abc", 3);
    const char *s2 = arena_strndup(&a, "defgh", 5);
    TEST_ASSERT(s1 != NULL && s2 != NULL);
    TEST_ASSERT(strcmp(s1, "abc") == 0);
    TEST_ASSERT(strcmp(s2, "defgh") == 0);
    TEST_ASSERT(a.block_count == 1); /* 两个小字符串应该共用同一个块 */
    arena_destroy(&a);
    return 1;
}

static int test_oversized_string_gets_own_block(void) {
    Arena a;
    TEST_ASSERT(arena_init(&a, 16) == 0); /* 故意开一个很小的默认块 */
    char big[200];
    memset(big, 'x', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    const char *s = arena_strndup(&a, big, strlen(big));
    TEST_ASSERT(s != NULL);
    TEST_ASSERT(strcmp(s, big) == 0);
    arena_destroy(&a);
    return 1;
}

static int test_many_strings_survive_after_block_growth(void) {
    Arena a;
    TEST_ASSERT(arena_init(&a, 64) == 0); /* 很小的块，强制频繁跨块 */
    const char *ptrs[500];
    char buf[32];
    for (int i = 0; i < 500; i++) {
        snprintf(buf, sizeof(buf), "item-%d", i);
        ptrs[i] = arena_strndup(&a, buf, strlen(buf));
        TEST_ASSERT(ptrs[i] != NULL);
    }
    /* 全部指针在 arena 生命周期内应该始终有效、内容不被后续分配污染 */
    for (int i = 0; i < 500; i++) {
        snprintf(buf, sizeof(buf), "item-%d", i);
        TEST_ASSERT(strcmp(ptrs[i], buf) == 0);
    }
    TEST_ASSERT(a.block_count > 1);
    arena_destroy(&a);
    return 1;
}

int main(void) {
    printf("test_arena\n");
    RUN_TEST(test_basic_strndup);
    RUN_TEST(test_multiple_allocations_share_one_block);
    RUN_TEST(test_oversized_string_gets_own_block);
    RUN_TEST(test_many_strings_survive_after_block_growth);
    return TEST_SUMMARY();
}
