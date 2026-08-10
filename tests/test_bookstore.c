#include "test_framework.h"
#include "bookstore.h"
#include "error.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int test_add_and_find_by_id(void) {
    BookStore store;
    TEST_ASSERT(bookstore_init(&store, 16) == 0);
    uint32_t id;
    int rc = bookstore_add(&store, "9787111213826", "深入理解计算机系统", "Randal E. Bryant",
                            2016, 139.0f, 20, CAT_TECHNOLOGY, &id);
    TEST_ASSERT(rc == BOOK_OK);

    Book b;
    TEST_ASSERT(bookstore_find_by_id(&store, id, &b) == BOOK_OK);
    TEST_ASSERT(strcmp(b.title, "深入理解计算机系统") == 0);
    TEST_ASSERT(strcmp(b.author, "Randal E. Bryant") == 0);
    TEST_ASSERT(b.year == 2016);
    TEST_ASSERT(b.stock == 20);

    bookstore_destroy(&store);
    return 1;
}

static int test_add_and_find_by_isbn(void) {
    BookStore store;
    bookstore_init(&store, 16);
    uint32_t id;
    bookstore_add(&store, "9780134685991", "Effective Java", "Joshua Bloch",
                  2018, 65.0f, 5, CAT_TECHNOLOGY, &id);

    Book b;
    TEST_ASSERT(bookstore_find_by_isbn(&store, "9780134685991", &b) == BOOK_OK);
    TEST_ASSERT(b.id == id);

    bookstore_destroy(&store);
    return 1;
}

static int test_duplicate_isbn_rejected(void) {
    BookStore store;
    bookstore_init(&store, 16);
    uint32_t id1, id2;
    TEST_ASSERT(bookstore_add(&store, "9787111213826", "A", "X", 2020, 10, 1, CAT_OTHER, &id1) == BOOK_OK);
    TEST_ASSERT(bookstore_add(&store, "9787111213826", "B", "Y", 2021, 20, 2, CAT_OTHER, &id2) == BOOK_ERR_DUPLICATE);
    bookstore_destroy(&store);
    return 1;
}

static int test_invalid_isbn_rejected(void) {
    BookStore store;
    bookstore_init(&store, 16);
    uint32_t id;
    TEST_ASSERT(bookstore_add(&store, "123", "A", "X", 2020, 10, 1, CAT_OTHER, &id) == BOOK_ERR_INVALID_ARG);
    TEST_ASSERT(bookstore_add(&store, "abcdefghijklm", "A", "X", 2020, 10, 1, CAT_OTHER, &id) == BOOK_ERR_INVALID_ARG);
    bookstore_destroy(&store);
    return 1;
}

static int test_update_stock_and_negative_guard(void) {
    BookStore store;
    bookstore_init(&store, 16);
    uint32_t id;
    bookstore_add(&store, "9787111213826", "A", "X", 2020, 10, 5, CAT_OTHER, &id);

    TEST_ASSERT(bookstore_update_stock(&store, id, 3) == BOOK_OK);
    Book b;
    bookstore_find_by_id(&store, id, &b);
    TEST_ASSERT(b.stock == 8);

    TEST_ASSERT(bookstore_update_stock(&store, id, -100) == BOOK_ERR_INVALID_ARG); /* 不能扣成负数 */
    bookstore_find_by_id(&store, id, &b);
    TEST_ASSERT(b.stock == 8); /* 拒绝的操作不应该产生副作用 */

    bookstore_destroy(&store);
    return 1;
}

static int test_remove_then_not_found(void) {
    BookStore store;
    bookstore_init(&store, 16);
    uint32_t id;
    bookstore_add(&store, "9787111213826", "A", "X", 2020, 10, 5, CAT_OTHER, &id);
    TEST_ASSERT(bookstore_live_count(&store) == 1);

    TEST_ASSERT(bookstore_remove(&store, id) == BOOK_OK);
    TEST_ASSERT(bookstore_live_count(&store) == 0);

    Book b;
    TEST_ASSERT(bookstore_find_by_id(&store, id, &b) == BOOK_ERR_NOT_FOUND);
    TEST_ASSERT(bookstore_find_by_isbn(&store, "9787111213826", &b) == BOOK_ERR_NOT_FOUND);
    TEST_ASSERT(bookstore_remove(&store, id) == BOOK_ERR_NOT_FOUND); /* 不能重复删除 */

    bookstore_destroy(&store);
    return 1;
}

static int test_save_and_load_roundtrip(void) {
    const char *path = "/tmp/bookstore_test_roundtrip.bin";
    unlink(path);

    BookStore store;
    bookstore_init(&store, 16);
    uint32_t id1, id2, id3;
    bookstore_add(&store, "9787111213826", "深入理解计算机系统", "Randal E. Bryant", 2016, 139.0f, 20, CAT_TECHNOLOGY, &id1);
    bookstore_add(&store, "9780134685991", "Effective Java", "Joshua Bloch", 2018, 65.0f, 5, CAT_TECHNOLOGY, &id2);
    bookstore_add(&store, "9787020002207", "红楼梦", "曹雪芹", 1982, 39.5f, 100, CAT_FICTION, &id3);
    bookstore_remove(&store, id2); /* 删掉一本，验证 save 不会把 tombstone 记录也存下去 */

    TEST_ASSERT(bookstore_save(&store, path) == BOOK_OK);
    bookstore_destroy(&store);

    BookStore loaded;
    bookstore_init(&loaded, 4);
    TEST_ASSERT(bookstore_load(&loaded, path) == BOOK_OK);
    TEST_ASSERT(bookstore_live_count(&loaded) == 2);

    Book b1, b3;
    TEST_ASSERT(bookstore_find_by_id(&loaded, id1, &b1) == BOOK_OK);
    TEST_ASSERT(strcmp(b1.title, "深入理解计算机系统") == 0);
    TEST_ASSERT(bookstore_find_by_id(&loaded, id3, &b3) == BOOK_OK);
    TEST_ASSERT(strcmp(b3.author, "曹雪芹") == 0);

    Book gone;
    TEST_ASSERT(bookstore_find_by_id(&loaded, id2, &gone) == BOOK_ERR_NOT_FOUND);

    /* 加载之后应该还能继续正常新增（next_id 要正确延续，不能跟已有 id 冲突） */
    uint32_t id4;
    TEST_ASSERT(bookstore_add(&loaded, "9787020002214", "西游记", "吴承恩", 1986, 45.0f, 30, CAT_FICTION, &id4) == BOOK_OK);
    TEST_ASSERT(id4 != id1 && id4 != id3);

    bookstore_destroy(&loaded);
    unlink(path);
    char lock_path[512];
    snprintf(lock_path, sizeof(lock_path), "%s.lock", path);
    unlink(lock_path);
    return 1;
}

static int test_load_rejects_corrupted_file(void) {
    const char *path = "/tmp/bookstore_test_corrupt.bin";
    unlink(path);

    BookStore store;
    bookstore_init(&store, 16);
    uint32_t id;
    bookstore_add(&store, "9787111213826", "A", "X", 2020, 10, 5, CAT_OTHER, &id);
    TEST_ASSERT(bookstore_save(&store, path) == BOOK_OK);
    bookstore_destroy(&store);

    /* 手动改坏文件中间的一个字节，模拟磁盘损坏/写入中断 */
    FILE *f = fopen(path, "r+b");
    TEST_ASSERT(f != NULL);
    fseek(f, 20, SEEK_SET);
    int byte = fgetc(f);
    fseek(f, 20, SEEK_SET);
    fputc(byte ^ 0xFF, f);
    fclose(f);

    BookStore loaded;
    bookstore_init(&loaded, 4);
    TEST_ASSERT(bookstore_load(&loaded, path) == BOOK_ERR_CORRUPT);
    bookstore_destroy(&loaded);

    unlink(path);
    char lock_path[512];
    snprintf(lock_path, sizeof(lock_path), "%s.lock", path);
    unlink(lock_path);
    return 1;
}

/* ---------------- 并发正确性压测 ---------------- */

#define THREAD_COUNT 8
#define BOOKS_PER_THREAD 2000

typedef struct {
    BookStore *store;
    int thread_index;
} WorkerArg;

static void *concurrent_add_worker(void *arg) {
    WorkerArg *w = (WorkerArg *)arg;
    char isbn[ISBN_BUF_SIZE];
    char title[64];
    for (int i = 0; i < BOOKS_PER_THREAD; i++) {
        /* 用 thread_index 保证不同线程生成的 ISBN 绝对不冲突 */
        snprintf(isbn, sizeof(isbn), "978%02d%08d", w->thread_index, i);
        snprintf(title, sizeof(title), "book-t%d-%d", w->thread_index, i);
        uint32_t id;
        int rc = bookstore_add(w->store, isbn, title, "concurrent-author",
                                2020, 9.9f, 1, CAT_OTHER, &id);
        if (rc != BOOK_OK) {
            fprintf(stderr, "concurrent add failed: %s\n", book_strerror(rc));
        }
    }
    return NULL;
}

static int test_concurrent_add_from_multiple_threads(void) {
    BookStore store;
    TEST_ASSERT(bookstore_init(&store, 1024) == 0);

    pthread_t threads[THREAD_COUNT];
    WorkerArg args[THREAD_COUNT];
    for (int t = 0; t < THREAD_COUNT; t++) {
        args[t].store = &store;
        args[t].thread_index = t;
        TEST_ASSERT(pthread_create(&threads[t], NULL, concurrent_add_worker, &args[t]) == 0);
    }
    for (int t = 0; t < THREAD_COUNT; t++) {
        pthread_join(threads[t], NULL);
    }

    TEST_ASSERT(bookstore_live_count(&store) == THREAD_COUNT * BOOKS_PER_THREAD);

    /* 抽查每个线程写入的记录都能正确按 isbn 查到，且内容没有被其他线程的写入污染 */
    char isbn[ISBN_BUF_SIZE];
    char expected_title[64];
    for (int t = 0; t < THREAD_COUNT; t++) {
        for (int i = 0; i < BOOKS_PER_THREAD; i += 137) { /* 抽样检查，不用每条都查，跑得快一点 */
            snprintf(isbn, sizeof(isbn), "978%02d%08d", t, i);
            snprintf(expected_title, sizeof(expected_title), "book-t%d-%d", t, i);
            Book b;
            TEST_ASSERT(bookstore_find_by_isbn(&store, isbn, &b) == BOOK_OK);
            TEST_ASSERT(strcmp(b.title, expected_title) == 0);
        }
    }

    bookstore_destroy(&store);
    return 1;
}

int main(void) {
    printf("test_bookstore\n");
    RUN_TEST(test_add_and_find_by_id);
    RUN_TEST(test_add_and_find_by_isbn);
    RUN_TEST(test_duplicate_isbn_rejected);
    RUN_TEST(test_invalid_isbn_rejected);
    RUN_TEST(test_update_stock_and_negative_guard);
    RUN_TEST(test_remove_then_not_found);
    RUN_TEST(test_save_and_load_roundtrip);
    RUN_TEST(test_load_rejects_corrupted_file);
    RUN_TEST(test_concurrent_add_from_multiple_threads);
    return TEST_SUMMARY();
}
