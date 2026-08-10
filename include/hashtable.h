#ifndef BOOK_HASHTABLE_H
#define BOOK_HASHTABLE_H

#include <stddef.h>
#include <stdint.h>

/*
 * uint64_t -> uint32_t 的开放寻址哈希表（线性探测），value 是记录在 Book 数组里的下标。
 * key 用 uint64_t 而不是 uint32_t，是因为 ISBN-13 本身就能无损编码成一个 64 位整数
 * （13 位十进制数字 < 10^13），用它直接做 key 可以做到精确匹配，
 * 不会有"两个不同 ISBN 哈希到同一个 32 位值导致互相覆盖"的问题 ——
 * 百万级数据规模下，32 位哈希的生日碰撞概率已经不可忽略（期望碰撞数量级在百次左右）。
 * book id 同理直接原样存成 uint64_t 使用（不损失精度，只是多用 4 个字节）。
 *
 * 删除用 backward-shift 而不是墓碑标记，避免大量删除后墓碑堆积拖慢平均查找长度。
 */

#define HT_EMPTY_KEY UINT64_MAX

typedef struct {
    uint64_t *keys;    /* HT_EMPTY_KEY 表示该槽位为空 */
    uint32_t *values;
    size_t capacity;   /* 总是 2 的幂 */
    size_t count;
} HashTable;

int ht_init(HashTable *ht, size_t initial_capacity);
int ht_insert(HashTable *ht, uint64_t key, uint32_t value);
int ht_find(const HashTable *ht, uint64_t key, uint32_t *out_value);
int ht_delete(HashTable *ht, uint64_t key);
void ht_destroy(HashTable *ht);

#endif
