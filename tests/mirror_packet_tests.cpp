extern "C" {
#include "mirror_buffer.h"
#include "mirror_packet.h"
}
#include <cstdio>
#include <stdexcept>
#include <vector>
#include <algorithm>
static void Check(bool ok, const char *why) { if (!ok) throw std::runtime_error(why); }

static void CheckFrames() {
    unsigned char params[] = {1, 66, 0, 32, 255, 225, 0, 2, 103, 11, 1, 0, 2, 104, 12};
    unsigned char out[16]{};
    size_t n = 0;
    for (size_t i = 0; i < sizeof(params); ++i)
        Check(!mirror_avc_config(params, i, out, sizeof(out), &n) && !n, "truncated config");
    Check(!mirror_avc_config(params, sizeof(params), out, 11, &n), "prefix size limit");
    Check(mirror_avc_config(params, sizeof(params), out, 12, &n) && n == 12, "valid parameter sets");
    const unsigned char expected[] = {0,0,0,1,103,11,0,0,0,1,104,12};
    Check(!memcmp(out, expected, sizeof(expected)), "AVC prefix bytes");
    params[6] = 255;
    Check(!mirror_avc_config(params, sizeof(params), out, sizeof(out), &n), "invalid SPS size");
    unsigned char units[]{0,0,0,3,0x65,11,12,0,0,0,2,0x41,14};
    Check(mirror_annex_b(units, sizeof(units), 0) == 2 && units[3] == 1 && units[10] == 1,
          "unaligned second NAL");
    unsigned char tiny[]{0,0,0,1,0x65};
    for (size_t i = 0; i <= 5; ++i) Check(!mirror_annex_b(tiny, i, 1), "short HEVC unit");
    tiny[3] = 0;
    Check(!mirror_annex_b(tiny, sizeof(tiny), 0), "empty unit");
}
static void CheckReuse() {
    mirror_packet_t packet{};
    size_t grows = 0;
    for (size_t i = 1; i <= 1200; ++i) {
        auto old = packet.capacity;
        size_t size = (i * 3271) % 200000;
        auto *ptr = mirror_reserve(&packet, size);
        Check(ptr && ptr - MIRROR_PREFIX == packet.storage && packet.capacity >= size, "prefix headroom");
        if (packet.capacity > old) ++grows;
    }
    printf("1200 frames: %zu network payload allocations, %zu retained bytes\n", grows, packet.capacity + MIRROR_PREFIX);
    Check(grows <= 7 && !mirror_reserve(&packet, MIRROR_MAX_PAYLOAD + 1), "bounded growth");
    free(packet.storage);
}
static void CheckStream() {
    unsigned char key[16]{};
    uint64_t id = 18;
    auto *ctx = mirror_buffer_init(nullptr, key);
    std::vector<unsigned char> bytes(4099), expected(bytes.size());
    for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = (i * 17) & 255;
    mirror_buffer_init_aes(ctx, &id);
    mirror_buffer_decrypt(ctx, bytes.data(), expected.data(), bytes.size());
    mirror_buffer_init_aes(ctx, &id);
    auto split = bytes;
    for (size_t pos = 0; pos < split.size();) {
        size_t n = std::min(split.size() - pos, pos % 47 + 1);
        mirror_buffer_decrypt(ctx, split.data() + pos, split.data() + pos, n);
        pos += n;
    }
    Check(split == expected, "short packets, carry and in-place transform");
    mirror_buffer_init_aes(ctx, &id);
    mirror_buffer_decrypt(ctx, split.data(), split.data(), split.size());
    Check(split == bytes, "restarted stream must discard previous tail");
    mirror_buffer_destroy(ctx);
}
int main() {
    try { CheckFrames(); CheckReuse(); CheckStream(); return 0; }
    catch (const std::exception &err) { fprintf(stderr, "%s\n", err.what()); return 1; }
}
