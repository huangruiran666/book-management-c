#include "bookstore.h"
#include "error.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void print_usage(const char *prog) {
    fprintf(stderr,
        "用法: %s [-f 数据文件] <命令> [参数]\n"
        "命令:\n"
        "  add <isbn13位> <书名> <作者> <年份> <单价> <库存> <分类0-7>\n"
        "  find-id <id>\n"
        "  find-isbn <isbn>\n"
        "  stock <id> <delta，可为负>\n"
        "  remove <id>\n"
        "  stats\n"
        "分类: 0=Fiction 1=Science 2=Technology 3=History 4=Children 5=Art 6=Economics 7=Other\n"
        "默认数据文件: data/books.db\n",
        prog);
}

static void print_book(const Book *b) {
    printf("id=%u isbn=%s title=\"%s\" author=\"%s\" year=%u price=%.2f stock=%u category=%s\n",
           b->id, b->isbn, b->title, b->author, b->year, b->price, b->stock,
           book_category_name((BookCategory)b->category));
}

int main(int argc, char **argv) {
    const char *db_path = "data/books.db";
    int argi = 1;
    if (argc >= 3 && strcmp(argv[1], "-f") == 0) {
        db_path = argv[2];
        argi = 3;
    }
    if (argc <= argi) {
        print_usage(argv[0]);
        return 1;
    }

    BookStore store;
    if (bookstore_init(&store, 1024) != BOOK_OK) {
        fprintf(stderr, "初始化失败\n");
        return 1;
    }

    if (access(db_path, F_OK) == 0) {
        int rc = bookstore_load(&store, db_path);
        if (rc != BOOK_OK) {
            fprintf(stderr, "加载 %s 失败: %s\n", db_path, book_strerror(rc));
            bookstore_destroy(&store);
            return 1;
        }
    }

    const char *cmd = argv[argi];
    int mutated = 0;
    int exit_code = 0;

    if (strcmp(cmd, "add") == 0 && argc == argi + 8) {
        uint32_t id;
        int rc = bookstore_add(&store, argv[argi + 1], argv[argi + 2], argv[argi + 3],
                                (uint16_t)atoi(argv[argi + 4]), (float)atof(argv[argi + 5]),
                                (uint32_t)atoi(argv[argi + 6]), (BookCategory)atoi(argv[argi + 7]), &id);
        if (rc == BOOK_OK) {
            printf("已添加 id=%u\n", id);
            mutated = 1;
        } else {
            printf("失败: %s\n", book_strerror(rc));
            exit_code = 1;
        }
    } else if (strcmp(cmd, "find-id") == 0 && argc == argi + 2) {
        Book b;
        int rc = bookstore_find_by_id(&store, (uint32_t)atoi(argv[argi + 1]), &b);
        if (rc == BOOK_OK) {
            print_book(&b);
        } else {
            printf("未找到: %s\n", book_strerror(rc));
            exit_code = 1;
        }
    } else if (strcmp(cmd, "find-isbn") == 0 && argc == argi + 2) {
        Book b;
        int rc = bookstore_find_by_isbn(&store, argv[argi + 1], &b);
        if (rc == BOOK_OK) {
            print_book(&b);
        } else {
            printf("未找到: %s\n", book_strerror(rc));
            exit_code = 1;
        }
    } else if (strcmp(cmd, "stock") == 0 && argc == argi + 3) {
        int rc = bookstore_update_stock(&store, (uint32_t)atoi(argv[argi + 1]), atoi(argv[argi + 2]));
        if (rc == BOOK_OK) {
            printf("库存已更新\n");
            mutated = 1;
        } else {
            printf("失败: %s\n", book_strerror(rc));
            exit_code = 1;
        }
    } else if (strcmp(cmd, "remove") == 0 && argc == argi + 2) {
        int rc = bookstore_remove(&store, (uint32_t)atoi(argv[argi + 1]));
        if (rc == BOOK_OK) {
            printf("已删除\n");
            mutated = 1;
        } else {
            printf("失败: %s\n", book_strerror(rc));
            exit_code = 1;
        }
    } else if (strcmp(cmd, "stats") == 0) {
        printf("有效记录数: %zu\n", bookstore_live_count(&store));
    } else {
        print_usage(argv[0]);
        exit_code = 1;
    }

    if (mutated) {
        int rc = bookstore_save(&store, db_path);
        if (rc != BOOK_OK) {
            fprintf(stderr, "保存 %s 失败: %s\n", db_path, book_strerror(rc));
            exit_code = 1;
        }
    }

    bookstore_destroy(&store);
    return exit_code;
}
