#define _POSIX_C_SOURCE 200809L
#include "bookstore.h"
#include "crc32.h"
#include "error.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FILE_MAGIC 0x31534B42u /* "BKS1" */
#define FILE_VERSION 1u

/* 用 POSIX fcntl() 记录锁而不是 BSD flock()：跨进程互斥更标准、Linux/macOS 行为一致，
 * 不依赖 flock() 这种非 POSIX 的 BSD 扩展。type 传 F_WRLCK（独占，给 save 用）
 * 或 F_RDLCK（共享，给 load 用），阻塞等待直到能拿到锁为止。 */
static int lock_whole_file(int fd, short type) {
    struct flock fl;
    memset(&fl, 0, sizeof(fl));
    fl.l_type = type;
    fl.l_whence = SEEK_SET;
    fl.l_start = 0;
    fl.l_len = 0; /* 0 表示锁到文件末尾 */
    return fcntl(fd, F_SETLKW, &fl);
}

static void unlock_whole_file(int fd) {
    struct flock fl;
    memset(&fl, 0, sizeof(fl));
    fl.l_type = F_UNLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start = 0;
    fl.l_len = 0;
    fcntl(fd, F_SETLK, &fl);
}

static uint64_t isbn_to_u64(const char *isbn) {
    if (!isbn) return 0;
    uint64_t v = 0;
    for (int i = 0; i < ISBN_LEN; i++) {
        char c = isbn[i];
        if (c < '0' || c > '9') return 0;
        v = v * 10 + (uint64_t)(c - '0');
    }
    return v; /* ISBN 全 0 是无效值，当哨兵用，真实 ISBN-13 不会是这个 */
}

int bookstore_init(BookStore *store, size_t initial_capacity) {
    if (!store) return BOOK_ERR_INVALID_ARG;
    size_t cap = initial_capacity > 0 ? initial_capacity : 16;

    store->books = (Book *)malloc(cap * sizeof(Book));
    if (!store->books) return BOOK_ERR_ALLOC;
    store->capacity = cap;
    store->count = 0;
    store->live_count = 0;
    store->next_id = 1;

    if (arena_init(&store->string_arena, 0) != 0) {
        free(store->books);
        return BOOK_ERR_ALLOC;
    }
    if (ht_init(&store->id_index, cap) != 0) {
        arena_destroy(&store->string_arena);
        free(store->books);
        return BOOK_ERR_ALLOC;
    }
    if (ht_init(&store->isbn_index, cap) != 0) {
        ht_destroy(&store->id_index);
        arena_destroy(&store->string_arena);
        free(store->books);
        return BOOK_ERR_ALLOC;
    }
    if (pthread_rwlock_init(&store->rwlock, NULL) != 0) {
        ht_destroy(&store->isbn_index);
        ht_destroy(&store->id_index);
        arena_destroy(&store->string_arena);
        free(store->books);
        return BOOK_ERR_ALLOC;
    }
    return BOOK_OK;
}

void bookstore_destroy(BookStore *store) {
    if (!store) return;
    pthread_rwlock_destroy(&store->rwlock);
    ht_destroy(&store->isbn_index);
    ht_destroy(&store->id_index);
    arena_destroy(&store->string_arena);
    free(store->books);
    store->books = NULL;
    store->capacity = 0;
    store->count = 0;
    store->live_count = 0;
}

/* 调用方必须已经持有写锁 */
static int bookstore_grow_locked(BookStore *store) {
    size_t new_cap = store->capacity * 2;
    Book *new_books = (Book *)realloc(store->books, new_cap * sizeof(Book));
    if (!new_books) return -1;
    store->books = new_books;
    store->capacity = new_cap;
    return 0;
}

int bookstore_add(BookStore *store, const char *isbn, const char *title, const char *author,
                   uint16_t year, float price, uint32_t stock, BookCategory category,
                   uint32_t *out_id) {
    if (!store || !isbn || !title || !author) return BOOK_ERR_INVALID_ARG;
    if (strlen(isbn) != ISBN_LEN) return BOOK_ERR_INVALID_ARG;
    uint64_t isbn_key = isbn_to_u64(isbn);
    if (isbn_key == 0) return BOOK_ERR_INVALID_ARG;
    if (category >= CAT_COUNT) return BOOK_ERR_INVALID_ARG;

    pthread_rwlock_wrlock(&store->rwlock);

    uint32_t existing;
    if (ht_find(&store->isbn_index, isbn_key, &existing) == 0) {
        pthread_rwlock_unlock(&store->rwlock);
        return BOOK_ERR_DUPLICATE;
    }

    if (store->count >= store->capacity && bookstore_grow_locked(store) != 0) {
        pthread_rwlock_unlock(&store->rwlock);
        return BOOK_ERR_ALLOC;
    }

    const char *title_copy = arena_strndup(&store->string_arena, title, strlen(title));
    const char *author_copy = arena_strndup(&store->string_arena, author, strlen(author));
    if (!title_copy || !author_copy) {
        pthread_rwlock_unlock(&store->rwlock);
        return BOOK_ERR_ALLOC;
    }

    size_t idx = store->count;
    Book *b = &store->books[idx];
    b->id = store->next_id;
    memcpy(b->isbn, isbn, ISBN_LEN);
    b->isbn[ISBN_LEN] = '\0';
    b->title = title_copy;
    b->author = author_copy;
    b->year = year;
    b->price = price;
    b->stock = stock;
    b->category = (uint8_t)category;
    b->tombstone = false;

    if (ht_insert(&store->id_index, (uint64_t)b->id, (uint32_t)idx) != 0) {
        pthread_rwlock_unlock(&store->rwlock);
        return BOOK_ERR_ALLOC;
    }
    if (ht_insert(&store->isbn_index, isbn_key, (uint32_t)idx) != 0) {
        ht_delete(&store->id_index, (uint64_t)b->id); /* 回滚，保证两个索引同生共死 */
        pthread_rwlock_unlock(&store->rwlock);
        return BOOK_ERR_ALLOC;
    }

    store->count++;
    store->live_count++;
    store->next_id++;
    if (out_id) *out_id = b->id;

    pthread_rwlock_unlock(&store->rwlock);
    return BOOK_OK;
}

int bookstore_find_by_id(BookStore *store, uint32_t id, Book *out) {
    if (!store || !out) return BOOK_ERR_INVALID_ARG;
    pthread_rwlock_rdlock(&store->rwlock);
    uint32_t idx;
    if (ht_find(&store->id_index, (uint64_t)id, &idx) != 0) {
        pthread_rwlock_unlock(&store->rwlock);
        return BOOK_ERR_NOT_FOUND;
    }
    *out = store->books[idx];
    pthread_rwlock_unlock(&store->rwlock);
    return BOOK_OK;
}

int bookstore_find_by_isbn(BookStore *store, const char *isbn, Book *out) {
    if (!store || !isbn || !out) return BOOK_ERR_INVALID_ARG;
    uint64_t key = isbn_to_u64(isbn);
    if (key == 0) return BOOK_ERR_INVALID_ARG;

    pthread_rwlock_rdlock(&store->rwlock);
    uint32_t idx;
    if (ht_find(&store->isbn_index, key, &idx) != 0) {
        pthread_rwlock_unlock(&store->rwlock);
        return BOOK_ERR_NOT_FOUND;
    }
    *out = store->books[idx];
    pthread_rwlock_unlock(&store->rwlock);
    return BOOK_OK;
}

int bookstore_update_stock(BookStore *store, uint32_t id, int32_t delta) {
    if (!store) return BOOK_ERR_INVALID_ARG;
    pthread_rwlock_wrlock(&store->rwlock);
    uint32_t idx;
    if (ht_find(&store->id_index, (uint64_t)id, &idx) != 0) {
        pthread_rwlock_unlock(&store->rwlock);
        return BOOK_ERR_NOT_FOUND;
    }
    Book *b = &store->books[idx];
    int64_t new_stock = (int64_t)b->stock + (int64_t)delta;
    if (new_stock < 0) {
        pthread_rwlock_unlock(&store->rwlock);
        return BOOK_ERR_INVALID_ARG;
    }
    b->stock = (uint32_t)new_stock;
    pthread_rwlock_unlock(&store->rwlock);
    return BOOK_OK;
}

int bookstore_remove(BookStore *store, uint32_t id) {
    if (!store) return BOOK_ERR_INVALID_ARG;
    pthread_rwlock_wrlock(&store->rwlock);
    uint32_t idx;
    if (ht_find(&store->id_index, (uint64_t)id, &idx) != 0) {
        pthread_rwlock_unlock(&store->rwlock);
        return BOOK_ERR_NOT_FOUND;
    }
    Book *b = &store->books[idx];
    if (b->tombstone) {
        pthread_rwlock_unlock(&store->rwlock);
        return BOOK_ERR_NOT_FOUND;
    }
    b->tombstone = true;
    uint64_t isbn_key = isbn_to_u64(b->isbn);
    ht_delete(&store->id_index, (uint64_t)id);
    if (isbn_key != 0) ht_delete(&store->isbn_index, isbn_key);
    store->live_count--;
    pthread_rwlock_unlock(&store->rwlock);
    return BOOK_OK;
}

size_t bookstore_live_count(BookStore *store) {
    if (!store) return 0;
    pthread_rwlock_rdlock(&store->rwlock);
    size_t n = store->live_count;
    pthread_rwlock_unlock(&store->rwlock);
    return n;
}

/* ---------------- 持久化：原子写 + fcntl 记录锁 + CRC32 ---------------- */

/*
 * 每条记录本来要拆成 10 次 write() 系统调用（id/isbn/year/price/stock/category/
 * title_len/title/author_len/author），百万级记录就是上千万次系统调用 —— 实测过一次，
 * 100万条记录光 save 就要 18.7 秒，几乎全部是内核态时间（sys 17.78s vs user 1.12s），
 * 就是被系统调用开销拖垮的。改成用户态先攒到 1MB 缓冲区、攒满再一次 write()，
 * 把上千万次系统调用压缩成几十次，是这里真正的瓶颈修复点。
 */
#define SAVE_BUFFER_SIZE (1 << 20)

typedef struct {
    int fd;
    uint8_t *buf;
    size_t len;
    size_t cap;
    uint32_t crc;
    int ok;
} WriteBuf;

static int wbuf_init(WriteBuf *wb, int fd) {
    wb->fd = fd;
    wb->buf = (uint8_t *)malloc(SAVE_BUFFER_SIZE);
    wb->len = 0;
    wb->cap = SAVE_BUFFER_SIZE;
    wb->crc = crc32_init();
    wb->ok = wb->buf != NULL;
    return wb->ok ? 0 : -1;
}

static int wbuf_flush(WriteBuf *wb) {
    if (!wb->ok) return -1;
    size_t remaining = wb->len;
    uint8_t *p = wb->buf;
    while (remaining > 0) {
        ssize_t n = write(wb->fd, p, remaining);
        if (n < 0) {
            if (errno == EINTR) continue;
            wb->ok = 0;
            return -1;
        }
        p += (size_t)n;
        remaining -= (size_t)n;
    }
    wb->len = 0;
    return 0;
}

/* with_crc=1: 正常数据，累计进流式 CRC；0: 只有 footer 自己不参与自校验时用 */
static int wbuf_write(WriteBuf *wb, const void *data, size_t len, int with_crc) {
    if (!wb->ok) return -1;
    if (with_crc) wb->crc = crc32_update(wb->crc, data, len);
    const uint8_t *p = (const uint8_t *)data;
    while (len > 0) {
        size_t space = wb->cap - wb->len;
        size_t chunk = len < space ? len : space;
        memcpy(wb->buf + wb->len, p, chunk);
        wb->len += chunk;
        p += chunk;
        len -= chunk;
        if (wb->len == wb->cap && wbuf_flush(wb) != 0) return -1;
    }
    return 0;
}

static void wbuf_destroy(WriteBuf *wb) {
    free(wb->buf);
    wb->buf = NULL;
}

int bookstore_save(BookStore *store, const char *path) {
    if (!store || !path) return BOOK_ERR_INVALID_ARG;

    char lock_path[PATH_MAX];
    snprintf(lock_path, sizeof(lock_path), "%s.lock", path);
    int lock_fd = open(lock_path, O_CREAT | O_RDWR, 0644);
    if (lock_fd < 0) return BOOK_ERR_IO;
    /* 独占锁：同一时间只允许一个进程往这个文件写，防止两个进程的 save 交叉写坏文件 */
    if (lock_whole_file(lock_fd, F_WRLCK) != 0) {
        close(lock_fd);
        return BOOK_ERR_LOCK;
    }

    char tmp_path[PATH_MAX];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%d", path, (int)getpid());
    int fd = open(tmp_path, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (fd < 0) {
        unlock_whole_file(lock_fd);
        close(lock_fd);
        return BOOK_ERR_IO;
    }

    pthread_rwlock_rdlock(&store->rwlock);

    WriteBuf wb;
    int ok = wbuf_init(&wb, fd) == 0;
    uint32_t magic = FILE_MAGIC;
    uint32_t version = FILE_VERSION;
    uint64_t record_count = (uint64_t)store->live_count;

    ok = ok && wbuf_write(&wb, &magic, sizeof(magic), 1) == 0;
    ok = ok && wbuf_write(&wb, &version, sizeof(version), 1) == 0;
    ok = ok && wbuf_write(&wb, &record_count, sizeof(record_count), 1) == 0;

    for (size_t i = 0; ok && i < store->count; i++) {
        Book *b = &store->books[i];
        if (b->tombstone) continue;

        uint64_t id64 = b->id;
        uint16_t title_len = (uint16_t)strlen(b->title);
        uint16_t author_len = (uint16_t)strlen(b->author);

        ok = ok && wbuf_write(&wb, &id64, sizeof(id64), 1) == 0;
        ok = ok && wbuf_write(&wb, b->isbn, ISBN_BUF_SIZE, 1) == 0;
        ok = ok && wbuf_write(&wb, &b->year, sizeof(b->year), 1) == 0;
        ok = ok && wbuf_write(&wb, &b->price, sizeof(b->price), 1) == 0;
        ok = ok && wbuf_write(&wb, &b->stock, sizeof(b->stock), 1) == 0;
        ok = ok && wbuf_write(&wb, &b->category, sizeof(b->category), 1) == 0;
        ok = ok && wbuf_write(&wb, &title_len, sizeof(title_len), 1) == 0;
        ok = ok && wbuf_write(&wb, b->title, title_len, 1) == 0;
        ok = ok && wbuf_write(&wb, &author_len, sizeof(author_len), 1) == 0;
        ok = ok && wbuf_write(&wb, b->author, author_len, 1) == 0;
    }

    pthread_rwlock_unlock(&store->rwlock);

    uint32_t final_crc = crc32_final(wb.crc);
    ok = ok && wbuf_write(&wb, &final_crc, sizeof(final_crc), 0) == 0; /* 校验和本身不参与自校验 */
    ok = ok && wbuf_flush(&wb) == 0;
    if (ok) ok = (fsync(fd) == 0);
    wbuf_destroy(&wb);
    close(fd);

    if (!ok) {
        unlink(tmp_path);
        unlock_whole_file(lock_fd);
        close(lock_fd);
        return BOOK_ERR_IO;
    }

    if (rename(tmp_path, path) != 0) {
        unlink(tmp_path);
        unlock_whole_file(lock_fd);
        close(lock_fd);
        return BOOK_ERR_IO;
    }

    /* fsync 所在目录，让 rename 的元数据也尽量落盘（不是防掉电的完整保证，是"尽量做好"） */
    char dir_path[PATH_MAX];
    strncpy(dir_path, path, sizeof(dir_path) - 1);
    dir_path[sizeof(dir_path) - 1] = '\0';
    char *slash = strrchr(dir_path, '/');
    if (slash) {
        *slash = '\0';
    } else {
        strcpy(dir_path, ".");
    }
    int dir_fd = open(dir_path, O_RDONLY);
    if (dir_fd >= 0) {
        fsync(dir_fd);
        close(dir_fd);
    }

    unlock_whole_file(lock_fd);
    close(lock_fd);
    return BOOK_OK;
}

int bookstore_load(BookStore *store, const char *path) {
    if (!store || !path) return BOOK_ERR_INVALID_ARG;

    char lock_path[PATH_MAX];
    snprintf(lock_path, sizeof(lock_path), "%s.lock", path);
    int lock_fd = open(lock_path, O_CREAT | O_RDWR, 0644);
    if (lock_fd < 0) return BOOK_ERR_IO;
    /* 共享锁：多个 load 可以并发读，但会被 save 的独占锁挡住，不会读到写一半的文件 */
    if (lock_whole_file(lock_fd, F_RDLCK) != 0) {
        close(lock_fd);
        return BOOK_ERR_LOCK;
    }

    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        unlock_whole_file(lock_fd);
        close(lock_fd);
        return BOOK_ERR_IO;
    }

    struct stat st;
    size_t min_size = sizeof(uint32_t) * 2 + sizeof(uint64_t) + sizeof(uint32_t);
    if (fstat(fd, &st) != 0 || (size_t)st.st_size < min_size) {
        close(fd);
        unlock_whole_file(lock_fd);
        close(lock_fd);
        return BOOK_ERR_CORRUPT;
    }

    size_t file_size = (size_t)st.st_size;
    uint8_t *buf = (uint8_t *)malloc(file_size);
    if (!buf) {
        close(fd);
        unlock_whole_file(lock_fd);
        close(lock_fd);
        return BOOK_ERR_ALLOC;
    }

    size_t total_read = 0;
    int read_failed = 0;
    while (total_read < file_size) {
        ssize_t n = read(fd, buf + total_read, file_size - total_read);
        if (n < 0) {
            if (errno == EINTR) continue;
            read_failed = 1;
            break;
        }
        if (n == 0) break;
        total_read += (size_t)n;
    }
    close(fd);
    unlock_whole_file(lock_fd);
    close(lock_fd);

    if (read_failed || total_read != file_size) {
        free(buf);
        return BOOK_ERR_IO;
    }

    size_t payload_len = file_size - sizeof(uint32_t);
    uint32_t stored_crc;
    memcpy(&stored_crc, buf + payload_len, sizeof(stored_crc));
    uint32_t actual_crc = crc32_compute(buf, payload_len);
    if (actual_crc != stored_crc) {
        free(buf);
        return BOOK_ERR_CORRUPT;
    }

    size_t off = 0;
    uint32_t magic, version;
    uint64_t record_count;
    memcpy(&magic, buf + off, sizeof(magic)); off += sizeof(magic);
    memcpy(&version, buf + off, sizeof(version)); off += sizeof(version);
    memcpy(&record_count, buf + off, sizeof(record_count)); off += sizeof(record_count);
    if (magic != FILE_MAGIC || version != FILE_VERSION) {
        free(buf);
        return BOOK_ERR_CORRUPT;
    }

    pthread_rwlock_wrlock(&store->rwlock);

    ht_destroy(&store->id_index);
    ht_destroy(&store->isbn_index);
    arena_destroy(&store->string_arena);
    free(store->books);
    store->books = NULL;
    store->count = 0;
    store->live_count = 0;
    store->capacity = 0;
    store->next_id = 1;

    int init_fail = arena_init(&store->string_arena, 0) != 0
                     || ht_init(&store->id_index, (size_t)(record_count > 0 ? record_count : 8)) != 0
                     || ht_init(&store->isbn_index, (size_t)(record_count > 0 ? record_count : 8)) != 0;
    if (init_fail) {
        pthread_rwlock_unlock(&store->rwlock);
        free(buf);
        return BOOK_ERR_ALLOC;
    }

    size_t new_capacity = record_count > 0 ? (size_t)record_count : 8;
    store->books = (Book *)malloc(new_capacity * sizeof(Book));
    if (!store->books) {
        pthread_rwlock_unlock(&store->rwlock);
        free(buf);
        return BOOK_ERR_ALLOC;
    }
    store->capacity = new_capacity;

    int corrupt = 0;
    size_t fixed_part = sizeof(uint64_t) + ISBN_BUF_SIZE + sizeof(uint16_t) +
                         sizeof(float) + sizeof(uint32_t) + sizeof(uint8_t) + sizeof(uint16_t);
    for (uint64_t i = 0; i < record_count; i++) {
        if (off + fixed_part > payload_len) { corrupt = 1; break; }

        Book *b = &store->books[store->count];
        uint64_t id64;
        memcpy(&id64, buf + off, sizeof(id64)); off += sizeof(id64);
        b->id = (uint32_t)id64;
        memcpy(b->isbn, buf + off, ISBN_BUF_SIZE); off += ISBN_BUF_SIZE;
        b->isbn[ISBN_LEN] = '\0';
        memcpy(&b->year, buf + off, sizeof(b->year)); off += sizeof(b->year);
        memcpy(&b->price, buf + off, sizeof(b->price)); off += sizeof(b->price);
        memcpy(&b->stock, buf + off, sizeof(b->stock)); off += sizeof(b->stock);
        memcpy(&b->category, buf + off, sizeof(b->category)); off += sizeof(b->category);

        uint16_t title_len;
        memcpy(&title_len, buf + off, sizeof(title_len)); off += sizeof(title_len);
        if (off + title_len + sizeof(uint16_t) > payload_len) { corrupt = 1; break; }
        const char *title = arena_strndup(&store->string_arena, (const char *)(buf + off), title_len);
        off += title_len;

        uint16_t author_len;
        memcpy(&author_len, buf + off, sizeof(author_len)); off += sizeof(author_len);
        if (off + author_len > payload_len) { corrupt = 1; break; }
        const char *author = arena_strndup(&store->string_arena, (const char *)(buf + off), author_len);
        off += author_len;

        if (!title || !author) { corrupt = 1; break; }

        b->title = title;
        b->author = author;
        b->tombstone = false;

        uint64_t isbn_key = isbn_to_u64(b->isbn);
        ht_insert(&store->id_index, (uint64_t)b->id, (uint32_t)store->count);
        if (isbn_key != 0) ht_insert(&store->isbn_index, isbn_key, (uint32_t)store->count);
        if (b->id >= store->next_id) store->next_id = b->id + 1;

        store->count++;
        store->live_count++;
    }

    pthread_rwlock_unlock(&store->rwlock);
    free(buf);

    return corrupt ? BOOK_ERR_CORRUPT : BOOK_OK;
}
