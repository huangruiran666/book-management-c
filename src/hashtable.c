#include "hashtable.h"
#include <stdlib.h>
#include <string.h>

#define HT_MAX_LOAD_FACTOR_NUM 7
#define HT_MAX_LOAD_FACTOR_DEN 10  /* 负载因子超过 0.7 就扩容 */

static size_t next_pow2(size_t n) {
    size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}

/* 64位 Fibonacci hashing：乘黄金分割比常数再取高位，分布比简单取模更均匀 */
static size_t ht_slot(uint64_t key, size_t capacity) {
    uint64_t h = key * 0x9E3779B97F4A7C15ULL;
    h ^= h >> 32;
    return (size_t)(h & (uint64_t)(capacity - 1));
}

int ht_init(HashTable *ht, size_t initial_capacity) {
    if (!ht) return -1;
    size_t cap = next_pow2(initial_capacity < 8 ? 8 : initial_capacity);
    ht->keys = (uint64_t *)malloc(cap * sizeof(uint64_t));
    ht->values = (uint32_t *)malloc(cap * sizeof(uint32_t));
    if (!ht->keys || !ht->values) {
        free(ht->keys);
        free(ht->values);
        ht->keys = NULL;
        ht->values = NULL;
        return -1;
    }
    for (size_t i = 0; i < cap; i++) ht->keys[i] = HT_EMPTY_KEY;
    ht->capacity = cap;
    ht->count = 0;
    return 0;
}

static int ht_insert_raw(uint64_t *keys, uint32_t *values, size_t capacity,
                          uint64_t key, uint32_t value) {
    size_t idx = ht_slot(key, capacity);
    for (size_t probe = 0; probe < capacity; probe++) {
        size_t slot = (idx + probe) & (capacity - 1);
        if (keys[slot] == HT_EMPTY_KEY || keys[slot] == key) {
            keys[slot] = key;
            values[slot] = value;
            return 0;
        }
    }
    return -1; /* 理论上不会发生，负载因子控制在 0.7 以内就一定有空位 */
}

static int ht_grow(HashTable *ht) {
    size_t new_cap = ht->capacity * 2;
    uint64_t *new_keys = (uint64_t *)malloc(new_cap * sizeof(uint64_t));
    uint32_t *new_values = (uint32_t *)malloc(new_cap * sizeof(uint32_t));
    if (!new_keys || !new_values) {
        free(new_keys);
        free(new_values);
        return -1;
    }
    for (size_t i = 0; i < new_cap; i++) new_keys[i] = HT_EMPTY_KEY;

    for (size_t i = 0; i < ht->capacity; i++) {
        if (ht->keys[i] != HT_EMPTY_KEY) {
            ht_insert_raw(new_keys, new_values, new_cap, ht->keys[i], ht->values[i]);
        }
    }

    free(ht->keys);
    free(ht->values);
    ht->keys = new_keys;
    ht->values = new_values;
    ht->capacity = new_cap;
    return 0;
}

int ht_insert(HashTable *ht, uint64_t key, uint32_t value) {
    if (!ht || key == HT_EMPTY_KEY) return -1;

    if ((ht->count + 1) * HT_MAX_LOAD_FACTOR_DEN >= ht->capacity * HT_MAX_LOAD_FACTOR_NUM) {
        if (ht_grow(ht) != 0) return -1;
    }

    size_t idx = ht_slot(key, ht->capacity);
    for (size_t probe = 0; probe < ht->capacity; probe++) {
        size_t slot = (idx + probe) & (ht->capacity - 1);
        if (ht->keys[slot] == key) {
            ht->values[slot] = value; /* 更新已存在的 key */
            return 0;
        }
        if (ht->keys[slot] == HT_EMPTY_KEY) {
            ht->keys[slot] = key;
            ht->values[slot] = value;
            ht->count++;
            return 0;
        }
    }
    return -1;
}

int ht_find(const HashTable *ht, uint64_t key, uint32_t *out_value) {
    if (!ht || key == HT_EMPTY_KEY) return -1;
    size_t idx = ht_slot(key, ht->capacity);
    for (size_t probe = 0; probe < ht->capacity; probe++) {
        size_t slot = (idx + probe) & (ht->capacity - 1);
        if (ht->keys[slot] == HT_EMPTY_KEY) return -1; /* 探测链断了，肯定不存在 */
        if (ht->keys[slot] == key) {
            if (out_value) *out_value = ht->values[slot];
            return 0;
        }
    }
    return -1;
}

int ht_delete(HashTable *ht, uint64_t key) {
    if (!ht || key == HT_EMPTY_KEY) return -1;
    size_t mask = ht->capacity - 1;
    size_t i = ht_slot(key, ht->capacity);

    while (ht->keys[i] != key) {
        if (ht->keys[i] == HT_EMPTY_KEY) return -1; /* 探测链断了，key 不存在 */
        i = (i + 1) & mask;
    }

    /* 找到要删除的槽位 i，backward-shift：不断把后面探测链上"能挪回来"的元素
     * 往前搬，直到遇到空槽为止，全程不产生墓碑（不然大量删除后平均探测长度会退化）。 */
    size_t hole = i;
    for (;;) {
        ht->keys[hole] = HT_EMPTY_KEY;
        size_t j = hole;
        for (;;) {
            j = (j + 1) & mask;
            if (ht->keys[j] == HT_EMPTY_KEY) {
                ht->count--;
                return 0;
            }
            size_t k = ht_slot(ht->keys[j], ht->capacity); /* j 位置元素的"理想"槽位 */
            int k_in_open_interval; /* k 是否落在环形区间 (hole, j] 内 */
            if (hole <= j) {
                k_in_open_interval = (k > hole) && (k <= j);
            } else {
                k_in_open_interval = (k > hole) || (k <= j);
            }
            if (!k_in_open_interval) {
                break; /* j 位置的元素可以安全地搬到 hole */
            }
            /* 否则 j 位置元素必须留在原地（挪走会让它在自己的探测链上变得不可达），继续往后找 */
        }
        ht->keys[hole] = ht->keys[j];
        ht->values[hole] = ht->values[j];
        hole = j;
    }
}

void ht_destroy(HashTable *ht) {
    if (!ht) return;
    free(ht->keys);
    free(ht->values);
    ht->keys = NULL;
    ht->values = NULL;
    ht->capacity = 0;
    ht->count = 0;
}
