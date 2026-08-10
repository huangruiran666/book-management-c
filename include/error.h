#ifndef BOOK_ERROR_H
#define BOOK_ERROR_H

typedef enum {
    BOOK_OK = 0,
    BOOK_ERR_ALLOC = -1,       /* malloc/realloc 失败 */
    BOOK_ERR_NOT_FOUND = -2,
    BOOK_ERR_DUPLICATE = -3,   /* ISBN 已存在 */
    BOOK_ERR_IO = -4,          /* 文件读写失败，见 errno */
    BOOK_ERR_CORRUPT = -5,     /* 文件校验和不匹配 / 格式不合法 */
    BOOK_ERR_INVALID_ARG = -6,
    BOOK_ERR_LOCK = -7         /* flock/pthread 锁获取失败 */
} BookError;

const char *book_strerror(int code);

#endif
