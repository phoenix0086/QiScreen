/* QiScreen: one bounded buffer per TCP stream. The consumer borrows it only
 * for the synchronous video_process callback. */
#ifndef QISCREEN_MIRROR_PACKET_H
#define QISCREEN_MIRROR_PACKET_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { MIRROR_PREFIX = 1024, MIRROR_MAX_PAYLOAD = 4 * 1024 * 1024 };
typedef struct {
    unsigned char *storage;
    size_t capacity;
} mirror_packet_t;

static inline unsigned char *mirror_reserve(mirror_packet_t *packet, size_t size) {
    if (size > MIRROR_MAX_PAYLOAD) return NULL;
    if (!packet->storage || size > packet->capacity) {
        size_t capacity = 4096;
        while (capacity < size) capacity *= 2;
        // Called only at the start of a packet. No previous bytes need copying.
        free(packet->storage);
        packet->storage = (unsigned char *)malloc(MIRROR_PREFIX + capacity);
        packet->capacity = packet->storage ? capacity : 0;
        if (!packet->storage) return NULL;
    }
    return packet->storage + MIRROR_PREFIX;
}

static inline int mirror_avc_config(const unsigned char *src, size_t size,
                                    unsigned char *dst, size_t capacity, size_t *written) {
    const unsigned char marker[4] = {0, 0, 0, 1};
    *written = 0;
    if (size < 11) return 0;
    size_t sps = (size_t)src[6] * 256 + src[7];
    if (!sps || sps > size - 11) return 0;
    size_t pps = (size_t)src[sps + 9] * 256 + src[sps + 10];
    if (!pps || pps > size - 11 - sps || 8 + sps + pps > capacity) return 0;
    memcpy(dst, marker, 4);
    memcpy(dst + 4, src + 8, sps);
    memcpy(dst + 4 + sps, marker, 4);
    memcpy(dst + 8 + sps, src + 11 + sps, pps);
    *written = 8 + sps + pps;
    return 1;
}

/* Convert complete length-prefixed units in place. Lengths may be unaligned. */
static inline int mirror_annex_b(unsigned char *p, size_t remaining, int hevc) {
    int count = 0;
    while (remaining) {
        if (remaining < 4) return 0;
        uint32_t n = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
                     ((uint32_t)p[2] << 8) | p[3];
        if (n < (hevc ? 2u : 1u) || n > remaining - 4 || (p[4] & 0x80)) return 0;
        p[0] = p[1] = p[2] = 0;
        p[3] = 1;
        p += 4 + n;
        remaining -= 4 + n;
        ++count;
    }
    return count;
}
#endif
