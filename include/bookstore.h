#ifndef BOOK_STORE_H
#define BOOK_STORE_H

#include <pthread.h>
#include "arena.h"
#include "book.h"
#include "hashtable.h"

/*
 * BookStore 是整个工具的顶层结构：一个可增长的 Book 数组 + 一个字符串 Arena
 * + 两个哈希索引（按 id、按 isbn 哈希）。所有公开 API 内部自己加读写锁，
 * 调用方不需要关心锁 —— 多个线程可以直接共用同一个 BookStore 实例。
 */
typedef struct {
    Book *books;
    size_t count;         /* 含逻辑删除的记录数（tombstone 不从数组物理移除） */
    size_t live_count;    /* 真正有效（非 tombstone）的记录数 */
    size_t capacity;
    Arena string_arena;
    HashTable id_index;
    HashTable isbn_index; /* key = fnv1a(isbn) */
    uint32_t next_id;
    pthread_rwlock_t rwlock;
} BookStore;

int bookstore_init(BookStore *store, size_t initial_capacity);
void bookstore_destroy(BookStore *store);

/* 新增一本书，成功时把新分配的 id 写入 *out_id。isbn 重复返回 BOOK_ERR_DUPLICATE。*/
int bookstore_add(BookStore *store, const char *isbn, const char *title, const char *author,
                   uint16_t year, float price, uint32_t stock, BookCategory category,
                   uint32_t *out_id);

/* 输出参数 *out 是值拷贝（含 title/author 指针，指针本身在 store 存活期间有效） */
int bookstore_find_by_id(BookStore *store, uint32_t id, Book *out);
int bookstore_find_by_isbn(BookStore *store, const char *isbn, Book *out);

int bookstore_update_stock(BookStore *store, uint32_t id, int32_t delta);
int bookstore_remove(BookStore *store, uint32_t id);

size_t bookstore_live_count(BookStore *store);

/* 原子落盘：写临时文件 + fsync + rename，并且用 flock 防止多进程同时写同一个文件 */
int bookstore_save(BookStore *store, const char *path);
/* 加载前校验 CRC32，损坏文件会返回 BOOK_ERR_CORRUPT 而不是读出一半就崩溃 */
int bookstore_load(BookStore *store, const char *path);

#endif
