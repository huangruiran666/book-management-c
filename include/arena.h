#ifndef BOOK_ARENA_H
#define BOOK_ARENA_H

#include <stddef.h>

/*
 * 字符串竞技场分配器：一次 malloc 一大块（默认 1MB），
 * 之后所有字符串用 bump-pointer 方式从块里切，避免百万级书目每条记录都单独 malloc
 * title/author 带来的分配器开销（每次 malloc 至少有 16~32 字节元数据 + 可能的碎片）。
 * 权衡：单条记录删除不会释放它的字符串内存，字符串生命周期跟随整个 arena。
 * 这是有意的取舍，不是遗漏 —— 图书目录这种"整体重建/整体销毁"的场景，
 * 用竞技场分配器换来的是更少的 malloc 调用次数和更好的内存局部性。
 */

typedef struct ArenaBlock {
    struct ArenaBlock *next;
    size_t capacity;
    size_t used;
    char data[];
} ArenaBlock;

typedef struct {
    ArenaBlock *head;
    size_t block_size;
    size_t total_capacity;
    size_t total_used;
    size_t block_count;
} Arena;

int arena_init(Arena *arena, size_t block_size);

/* 复制 [s, s+len) 到 arena 里，返回内部指针；失败返回 NULL */
const char *arena_strndup(Arena *arena, const char *s, size_t len);

void arena_destroy(Arena *arena);

#endif
