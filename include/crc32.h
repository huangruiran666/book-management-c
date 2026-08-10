#ifndef BOOK_CRC32_H
#define BOOK_CRC32_H

#include <stddef.h>
#include <stdint.h>

/* 流式接口：允许一边写文件一边算校验和，不需要把整份数据先攒在内存里 */
uint32_t crc32_init(void);
uint32_t crc32_update(uint32_t state, const void *data, size_t len);
uint32_t crc32_final(uint32_t state);

/* 一次性计算的便捷封装，等价于 crc32_final(crc32_update(crc32_init(), data, len)) */
uint32_t crc32_compute(const void *data, size_t len);

#endif
