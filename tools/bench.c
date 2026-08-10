/*
 * 压测：随机查找吞吐 + 多线程并发读写吞吐。
 * 用法: bench <数据文件> [并发读线程数] [并发写线程数] [每线程操作数]
 */
#include "bookstore.h"
#include "error.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double now_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

typedef struct {
    BookStore *store;
    uint32_t max_id;
    long ops;
    unsigned seed;
} WorkerArg;

static void *reader_worker(void *arg) {
    WorkerArg *w = (WorkerArg *)arg;
    unsigned seed = w->seed;
    Book b;
    for (long i = 0; i < w->ops; i++) {
        seed = seed * 1103515245u + 12345u;
        uint32_t id = 1 + (seed % w->max_id);
        bookstore_find_by_id(w->store, id, &b);
    }
    return NULL;
}

static void *writer_worker(void *arg) {
    WorkerArg *w = (WorkerArg *)arg;
    unsigned seed = w->seed;
    for (long i = 0; i < w->ops; i++) {
        seed = seed * 1103515245u + 12345u;
        uint32_t id = 1 + (seed % w->max_id);
        bookstore_update_stock(w->store, id, (i % 2 == 0) ? 1 : -1);
    }
    return NULL;
}

int main(int argc, char **argv) {
    const char *db_path = argc > 1 ? argv[1] : "data/books.db";
    int readers = argc > 2 ? atoi(argv[2]) : 8;
    int writers = argc > 3 ? atoi(argv[3]) : 2;
    long ops_per_thread = argc > 4 ? atol(argv[4]) : 200000;

    BookStore store;
    if (bookstore_init(&store, 1024) != BOOK_OK) {
        fprintf(stderr, "初始化失败\n");
        return 1;
    }
    printf("加载 %s ...\n", db_path);
    double t0 = now_seconds();
    if (bookstore_load(&store, db_path) != BOOK_OK) {
        fprintf(stderr, "加载失败，先跑 gen_books 生成数据文件\n");
        bookstore_destroy(&store);
        return 1;
    }
    double t_load = now_seconds();
    size_t n = bookstore_live_count(&store);
    printf("加载完成: %zu 条记录，耗时 %.3fs\n", n, t_load - t0);

    /* 单线程随机查找基线 */
    long single_ops = 500000;
    unsigned seed = 42;
    Book b;
    double t_lookup_start = now_seconds();
    for (long i = 0; i < single_ops; i++) {
        seed = seed * 1103515245u + 12345u;
        uint32_t id = 1 + (seed % (uint32_t)n);
        bookstore_find_by_id(&store, id, &b);
    }
    double t_lookup_end = now_seconds();
    printf("单线程随机 find_by_id: %ld 次, %.3fs, %.0f 次/秒\n",
           single_ops, t_lookup_end - t_lookup_start,
           (double)single_ops / (t_lookup_end - t_lookup_start));

    /* 多线程并发读写压测 */
    int total_threads = readers + writers;
    pthread_t *threads = (pthread_t *)malloc(sizeof(pthread_t) * (size_t)total_threads);
    WorkerArg *args = (WorkerArg *)malloc(sizeof(WorkerArg) * (size_t)total_threads);

    double t_conc_start = now_seconds();
    int ti = 0;
    for (int i = 0; i < readers; i++, ti++) {
        args[ti] = (WorkerArg){.store = &store, .max_id = (uint32_t)n, .ops = ops_per_thread, .seed = (unsigned)(ti * 7919 + 1)};
        pthread_create(&threads[ti], NULL, reader_worker, &args[ti]);
    }
    for (int i = 0; i < writers; i++, ti++) {
        args[ti] = (WorkerArg){.store = &store, .max_id = (uint32_t)n, .ops = ops_per_thread, .seed = (unsigned)(ti * 7919 + 1)};
        pthread_create(&threads[ti], NULL, writer_worker, &args[ti]);
    }
    for (int i = 0; i < total_threads; i++) {
        pthread_join(threads[i], NULL);
    }
    double t_conc_end = now_seconds();

    long total_ops = (long)total_threads * ops_per_thread;
    printf("并发压测: %d 读线程 + %d 写线程, 每线程 %ld 次操作, 总耗时 %.3fs, 聚合吞吐 %.0f 次/秒\n",
           readers, writers, ops_per_thread, t_conc_end - t_conc_start,
           (double)total_ops / (t_conc_end - t_conc_start));

    free(threads);
    free(args);
    bookstore_destroy(&store);
    return 0;
}
