/*
 * 生成 N 本合成图书数据，实测插入吞吐、保存耗时，验证百万级数据下的可用性。
 * 用法: gen_books <数量> <输出文件>
 */
#include "bookstore.h"
#include "error.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *TITLES[] = {
    "计算机网络", "操作系统原理", "数据结构与算法", "数据库系统概论", "编译原理",
    "深入理解计算机系统", "机器学习实战", "分布式系统设计", "软件工程导论", "线性代数",
};
static const char *AUTHORS[] = {
    "张伟", "王芳", "李娜", "刘敏", "陈静", "杨丽", "黄强", "赵磊", "周洋", "吴艳",
};

static double now_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

int main(int argc, char **argv) {
    long n = argc > 1 ? atol(argv[1]) : 100000;
    const char *out_path = argc > 2 ? argv[2] : "data/books.db";

    BookStore store;
    if (bookstore_init(&store, (size_t)n) != BOOK_OK) {
        fprintf(stderr, "初始化失败\n");
        return 1;
    }

    double t0 = now_seconds();
    unsigned seed = 20240101u;
    for (long i = 0; i < n; i++) {
        char isbn[ISBN_BUF_SIZE];
        char title[64];
        snprintf(isbn, sizeof(isbn), "978%010ld", i);
        snprintf(title, sizeof(title), "%s (卷%ld)", TITLES[i % 10], i / 10);

        seed = seed * 1103515245u + 12345u;
        uint16_t year = (uint16_t)(1990 + (seed % 35));
        seed = seed * 1103515245u + 12345u;
        float price = 20.0f + (float)(seed % 20000) / 100.0f;
        seed = seed * 1103515245u + 12345u;
        uint32_t stock = seed % 500;
        seed = seed * 1103515245u + 12345u;
        BookCategory cat = (BookCategory)(seed % CAT_COUNT);

        uint32_t id;
        int rc = bookstore_add(&store, isbn, title, AUTHORS[i % 10], year, price, stock, cat, &id);
        if (rc != BOOK_OK) {
            fprintf(stderr, "第 %ld 条插入失败: %s\n", i, book_strerror(rc));
            bookstore_destroy(&store);
            return 1;
        }
    }
    double t_insert = now_seconds();

    printf("插入 %ld 条记录耗时: %.3fs (%.0f 条/秒)\n", n, t_insert - t0, (double)n / (t_insert - t0));
    printf("string arena: %zu 个块, 已用 %.2f MB / 已分配 %.2f MB\n",
           store.string_arena.block_count,
           store.string_arena.total_used / (1024.0 * 1024.0),
           store.string_arena.total_capacity / (1024.0 * 1024.0));
    printf("Book 定长数组: %zu 条 x %zu 字节 = %.2f MB\n",
           store.capacity, sizeof(Book), store.capacity * sizeof(Book) / (1024.0 * 1024.0));

    double t_save_start = now_seconds();
    int rc = bookstore_save(&store, out_path);
    double t_save_end = now_seconds();
    if (rc != BOOK_OK) {
        fprintf(stderr, "保存失败: %s\n", book_strerror(rc));
        bookstore_destroy(&store);
        return 1;
    }
    printf("保存到 %s 耗时: %.3fs\n", out_path, t_save_end - t_save_start);

    bookstore_destroy(&store);
    return 0;
}
