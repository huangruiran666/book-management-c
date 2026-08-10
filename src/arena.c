#include "arena.h"
#include <stdlib.h>
#include <string.h>

#define ARENA_DEFAULT_BLOCK_SIZE (1u << 20) /* 1MB */

int arena_init(Arena *arena, size_t block_size) {
    if (!arena) return -1;
    arena->head = NULL;
    arena->block_size = block_size ? block_size : ARENA_DEFAULT_BLOCK_SIZE;
    arena->total_capacity = 0;
    arena->total_used = 0;
    arena->block_count = 0;
    return 0;
}

static ArenaBlock *arena_new_block(size_t min_size) {
    size_t cap = min_size;
    ArenaBlock *block = (ArenaBlock *)malloc(sizeof(ArenaBlock) + cap);
    if (!block) return NULL;
    block->next = NULL;
    block->capacity = cap;
    block->used = 0;
    return block;
}

const char *arena_strndup(Arena *arena, const char *s, size_t len) {
    if (!arena || !s) return NULL;

    size_t needed = len + 1; /* 含 '\0' */

    /* 找一个有足够剩余空间的块；没有就新开一个块（超大字符串单独开块，不浪费常规块空间） */
    ArenaBlock *block = arena->head;
    while (block && block->capacity - block->used < needed) {
        block = block->next;
    }

    if (!block) {
        size_t new_block_size = needed > arena->block_size ? needed : arena->block_size;
        block = arena_new_block(new_block_size);
        if (!block) return NULL; /* malloc 失败，交给调用方处理，绝不 exit() */
        block->next = arena->head;
        arena->head = block;
        arena->total_capacity += block->capacity;
        arena->block_count++;
    }

    char *dst = block->data + block->used;
    memcpy(dst, s, len);
    dst[len] = '\0';
    block->used += needed;
    arena->total_used += needed;
    return dst;
}

void arena_destroy(Arena *arena) {
    if (!arena) return;
    ArenaBlock *block = arena->head;
    while (block) {
        ArenaBlock *next = block->next;
        free(block);
        block = next;
    }
    arena->head = NULL;
    arena->total_capacity = 0;
    arena->total_used = 0;
    arena->block_count = 0;
}
