#include "test_framework.h"
#include "hashtable.h"
#include <stdlib.h>

static int test_basic_insert_find(void) {
    HashTable ht;
    TEST_ASSERT(ht_init(&ht, 8) == 0);
    TEST_ASSERT(ht_insert(&ht, 42, 7) == 0);
    uint32_t v;
    TEST_ASSERT(ht_find(&ht, 42, &v) == 0);
    TEST_ASSERT(v == 7);
    TEST_ASSERT(ht_find(&ht, 43, &v) != 0);
    ht_destroy(&ht);
    return 1;
}

static int test_update_existing_key(void) {
    HashTable ht;
    TEST_ASSERT(ht_init(&ht, 8) == 0);
    ht_insert(&ht, 1, 100);
    ht_insert(&ht, 1, 200);
    uint32_t v;
    TEST_ASSERT(ht_find(&ht, 1, &v) == 0 && v == 200);
    TEST_ASSERT(ht.count == 1); /* 更新已有 key 不应该让 count 增长 */
    ht_destroy(&ht);
    return 1;
}

static int test_delete_then_not_found(void) {
    HashTable ht;
    TEST_ASSERT(ht_init(&ht, 8) == 0);
    ht_insert(&ht, 5, 50);
    TEST_ASSERT(ht_delete(&ht, 5) == 0);
    uint32_t v;
    TEST_ASSERT(ht_find(&ht, 5, &v) != 0);
    TEST_ASSERT(ht_delete(&ht, 5) != 0); /* 删除不存在的 key 要报错，不能崩 */
    ht_destroy(&ht);
    return 1;
}

static int test_grow_preserves_all_entries(void) {
    HashTable ht;
    TEST_ASSERT(ht_init(&ht, 4) == 0); /* 很小的初始容量，强制多次 resize */
    const int n = 5000;
    for (int i = 0; i < n; i++) {
        TEST_ASSERT(ht_insert(&ht, (uint64_t)i, (uint32_t)(i * 2)) == 0);
    }
    for (int i = 0; i < n; i++) {
        uint32_t v;
        TEST_ASSERT(ht_find(&ht, (uint64_t)i, &v) == 0);
        TEST_ASSERT(v == (uint32_t)(i * 2));
    }
    TEST_ASSERT(ht.count == (size_t)n);
    ht_destroy(&ht);
    return 1;
}

/*
 * 用一个"笨但绝对正确"的参照表（数组模拟的 set）做随机 insert/delete/find 序列的交叉验证，
 * 专门用来验证 backward-shift 删除逻辑本身的正确性 —— 这段逻辑手推容易出错，
 * 光靠人工审查不放心，跑几十万次随机操作、每次跟参照结果比对，比看代码可靠得多。
 */
static int test_random_stress_against_reference(void) {
    const int key_space = 3000;
    int *ref_present = (int *)calloc(key_space, sizeof(int));
    uint32_t *ref_value = (uint32_t *)calloc(key_space, sizeof(uint32_t));
    TEST_ASSERT(ref_present != NULL && ref_value != NULL);

    HashTable ht;
    TEST_ASSERT(ht_init(&ht, 16) == 0);

    unsigned seed = 12345;
    const int ops = 300000;
    for (int i = 0; i < ops; i++) {
        seed = seed * 1103515245u + 12345u;
        int key = (int)(seed % key_space);
        seed = seed * 1103515245u + 12345u;
        int action = (int)(seed % 3); /* 0=insert 1=delete 2=find */

        if (action == 0) {
            seed = seed * 1103515245u + 12345u;
            uint32_t val = seed;
            ht_insert(&ht, (uint64_t)key, val);
            ref_present[key] = 1;
            ref_value[key] = val;
        } else if (action == 1) {
            int ht_rc = ht_delete(&ht, (uint64_t)key);
            if (ref_present[key]) {
                TEST_ASSERT(ht_rc == 0);
                ref_present[key] = 0;
            } else {
                TEST_ASSERT(ht_rc != 0);
            }
        } else {
            uint32_t v;
            int ht_rc = ht_find(&ht, (uint64_t)key, &v);
            if (ref_present[key]) {
                TEST_ASSERT(ht_rc == 0);
                TEST_ASSERT(v == ref_value[key]);
            } else {
                TEST_ASSERT(ht_rc != 0);
            }
        }
    }

    /* 全量扫描比对，这是最强的一致性检查 */
    size_t expected_count = 0;
    for (int key = 0; key < key_space; key++) {
        uint32_t v;
        int ht_rc = ht_find(&ht, (uint64_t)key, &v);
        if (ref_present[key]) {
            TEST_ASSERT(ht_rc == 0);
            TEST_ASSERT(v == ref_value[key]);
            expected_count++;
        } else {
            TEST_ASSERT(ht_rc != 0);
        }
    }
    TEST_ASSERT(ht.count == expected_count);

    free(ref_present);
    free(ref_value);
    ht_destroy(&ht);
    return 1;
}

int main(void) {
    printf("test_hashtable\n");
    RUN_TEST(test_basic_insert_find);
    RUN_TEST(test_update_existing_key);
    RUN_TEST(test_delete_then_not_found);
    RUN_TEST(test_grow_preserves_all_entries);
    RUN_TEST(test_random_stress_against_reference);
    return TEST_SUMMARY();
}
