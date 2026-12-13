#include "frame_buffer_pool.h"
#include "decoder_queue.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {

template<class T> struct CountingAllocator {
    using value_type = T;
    using is_always_equal = std::true_type;
    static inline size_t allocations = 0, liveBytes = 0;

    CountingAllocator() = default;
    template<class Other> CountingAllocator(const CountingAllocator<Other> &) {}
    T *allocate(size_t count) {
        T *result = std::allocator<T>{}.allocate(count);
        ++allocations;
        liveBytes += count * sizeof(T);
        return result;
    }
    void deallocate(T *ptr, size_t count) {
        liveBytes -= count * sizeof(T);
        std::allocator<T>{}.deallocate(ptr, count);
    }
    template<class Other> bool operator==(const CountingAllocator<Other> &) const { return true; }
    template<class Other> bool operator!=(const CountingAllocator<Other> &) const { return false; }
};

using Alloc = CountingAllocator<uint8_t>;
using Bytes = std::vector<uint8_t, Alloc>;
using Pool = qiscreen::FrameBufferPool<Bytes>;
struct Packet { Bytes bytes; int id; };
void Check(bool passed, const char *message) { if (!passed) throw std::runtime_error(message); }

size_t Stream(bool reuse) {
    constexpr size_t limit = 2 * 1024 * 1024;
    constexpr int frames = 1200;
    Pool pool(limit);
    qiscreen::DecoderQueue<int, Packet> queue;
    queue.Start(8, 8 * 1024 * 1024);
    std::vector<uint8_t> source(512 * 1024), decoder(512 * 1024);
    const size_t before = Alloc::allocations;
    for (int i = 0; i < frames; ++i) {
        const size_t size = i % 60 == 0 ? 384 * 1024 : (96 + (i % 5) * 2) * 1024;
        std::fill_n(source.data(), size, static_cast<uint8_t>(1 + i % 251));
        Check(queue.Push({reuse ? pool.Copy(source.data(), size)
                               : Bytes(source.data(), source.data() + size), i}), "submit");
        // Keep up to two frames in flight, then feed three codec output buffers in sequence.
        if (i % 3 != 2) continue;
        for (int index = i - 2; index <= i; ++index) {
            queue.AddInput(index);
            Packet packet{};
            int input = -1;
            Check(queue.Take(input, packet) && input == index && packet.id == index, "ordered frames");
            memcpy(decoder.data(), packet.bytes.data(), packet.bytes.size());
            const uint8_t expected = static_cast<uint8_t>(1 + index % 251);
            Check(std::all_of(decoder.data(), decoder.data() + packet.bytes.size(),
                              [expected](uint8_t value) { return value == expected; }), "exact copied bytes");
            if (reuse) pool.Recycle(std::move(packet.bytes));
        }
        Check(Alloc::liveBytes <= limit, "strict idle memory bound");
    }
    queue.Stop();
    queue.Clear();
    pool.Clear();
    Check(Alloc::liveBytes == 0, "stop releases all packet storage");
    return Alloc::allocations - before;
}

void CheckBoundsAndSizes() {
    uint8_t source[400]{};
    Pool pool(512);
    auto large = pool.Copy(source, sizeof(source));
    const size_t beforeOversize = Alloc::allocations;
    pool.Recycle(std::move(large));
    auto again = pool.Copy(source, sizeof(source));
    Check(Alloc::allocations == beforeOversize + 1, "oversize buffer is not cached");
    Bytes().swap(again);
    auto normal = pool.Copy(source, 240);
    pool.Recycle(std::move(normal));
    auto small = pool.Copy(source, 50);
    Check(small.capacity() < 240, "avoid waking queue with oversize recycled capacity");
    Check(Alloc::liveBytes <= 512 + small.capacity(), "idle cap while another buffer is in use");
    Bytes().swap(small);
    // Repeatedly changing scene sizes must evict idle capacity instead of getting stuck.
    for (size_t size : {60u, 112u, 170u, 230u, 252u, 195u, 96u}) {
        auto changing = pool.Copy(source, size);
        pool.Recycle(std::move(changing));
        Check(Alloc::liveBytes <= 512, "idle cache cap across scene changes");
    }
    pool.Clear();
    Check(Alloc::liveBytes == 0, "clear frees retained buffers");

    qiscreen::DecoderQueue<int, Packet> queue;
    queue.Start(8, 16);
    Bytes data;
    data.reserve(24); data.assign(3, 7);
    Check(!queue.Push({std::move(data), 1}), "queue must bound allocated capacity, not just used bytes");
    Check(queue.Depth() == 0, "oversized allocation cannot evict or enqueue");
    queue.Stop();
}

} // namespace

int main() {
    try {
        const auto baseline = Stream(false);
        const auto reused = Stream(true);
        Check(baseline == 1200 && reused < baseline / 10, "require a reproducible hot-path allocation reduction");
        CheckBoundsAndSizes();
        std::printf("PASS: 1200 encoded frames, allocations %zu -> %zu, exact bytes/FIFO and bounded cleanup\n",
                    baseline, reused);
    } catch (const std::exception &e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
