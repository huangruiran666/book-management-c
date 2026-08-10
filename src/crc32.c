#include "crc32.h"
#include <pthread.h>

/* 标准 CRC-32 (poly 0xEDB88320, IEEE 802.3)，运行时生成查表，不用预算好的静态表占代码体积。
 * 用 pthread_once 保证多线程并发第一次调用时只建一次表，不会有数据竞争。 */
static uint32_t crc_table[256];
static pthread_once_t crc_table_once = PTHREAD_ONCE_INIT;

static void crc32_build_table(void) {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) {
            c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        crc_table[i] = c;
    }
}

uint32_t crc32_init(void) {
    pthread_once(&crc_table_once, crc32_build_table);
    return 0xFFFFFFFFu;
}

uint32_t crc32_update(uint32_t state, const void *data, size_t len) {
    pthread_once(&crc_table_once, crc32_build_table);
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = state;
    for (size_t i = 0; i < len; i++) {
        crc = crc_table[(crc ^ bytes[i]) & 0xFF] ^ (crc >> 8);
    }
    return crc;
}

uint32_t crc32_final(uint32_t state) {
    return state ^ 0xFFFFFFFFu;
}

uint32_t crc32_compute(const void *data, size_t len) {
    return crc32_final(crc32_update(crc32_init(), data, len));
}
