#include "error.h"

const char *book_strerror(int code) {
    switch (code) {
        case BOOK_OK: return "ok";
        case BOOK_ERR_ALLOC: return "memory allocation failed";
        case BOOK_ERR_NOT_FOUND: return "record not found";
        case BOOK_ERR_DUPLICATE: return "duplicate ISBN";
        case BOOK_ERR_IO: return "I/O error";
        case BOOK_ERR_CORRUPT: return "corrupt or invalid file";
        case BOOK_ERR_INVALID_ARG: return "invalid argument";
        case BOOK_ERR_LOCK: return "failed to acquire lock";
        default: return "unknown error";
    }
}
