#ifndef BOOK_H
#define BOOK_H

#include <stdint.h>
#include <stdbool.h>

#define ISBN_LEN 13
#define ISBN_BUF_SIZE (ISBN_LEN + 1)

typedef enum {
    CAT_FICTION = 0,
    CAT_SCIENCE,
    CAT_TECHNOLOGY,
    CAT_HISTORY,
    CAT_CHILDREN,
    CAT_ART,
    CAT_ECONOMICS,
    CAT_OTHER,
    CAT_COUNT
} BookCategory;

const char *book_category_name(BookCategory c);

/*
 * 定长部分放在结构体里（方便数组连续存放、cache 友好），title/author 是变长字符串，
 * 指向 Arena 里的内存，不是这条记录独立 malloc 出来的 —— 这是"百万级数据、低内存开销"
 * 这个目标下的关键设计决策，见 arena.h 顶部注释。
 */
typedef struct {
    uint32_t id;
    char isbn[ISBN_BUF_SIZE];
    const char *title;   /* 指向 Arena，本结构体不拥有它的生命周期 */
    const char *author;  /* 同上 */
    uint16_t year;
    float price;
    uint32_t stock;
    uint8_t category;
    bool tombstone;       /* 逻辑删除标记，数组里的槽位删除后不整体搬移，避免下标失效 */
} Book;

#endif
