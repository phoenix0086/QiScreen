#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <utility>
#include <vector>

namespace qiscreen {

// An encoded packet must own its bytes until the decoder input is ready.
// Recycle capacity after the payload has been copied into that input.
template<class Bytes = std::vector<uint8_t>> class FrameBufferPool {
public:
    explicit FrameBufferPool(size_t maxCachedBytes) : maxCachedBytes_(maxCachedBytes) {}

    Bytes Copy(const uint8_t *data, size_t size) {
        Bytes bytes;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            size_t best = slots_.size();
            for (size_t i = 0; i < slots_.size(); ++i) {
                const size_t capacity = slots_[i].capacity();
                // Don't send a big key-frame buffer through the queue for a tiny delta frame.
                if (capacity && capacity >= size && capacity - size <= size / 4 &&
                    (best == slots_.size() || capacity < slots_[best].capacity())) best = i;
            }
            if (best != slots_.size()) {
                cachedBytes_ -= slots_[best].capacity();
                bytes.swap(slots_[best]);
            }
        }
        if (size) bytes.assign(data, data + size);
        return bytes;
    }

    void Recycle(Bytes bytes) {
        const size_t capacity = bytes.capacity();
        if (capacity == 0 || capacity > maxCachedBytes_ / 2) return;
        bytes.clear();
        std::array<Bytes, 4> retired;
        std::lock_guard<std::mutex> lock(mutex_);
        // FIFO replacement of idle buffers keeps the cache useful after scene changes.
        size_t retiredCount = 0;
        while (cachedBytes_ > maxCachedBytes_ - capacity) {
            const size_t victim = OldestSlot();
            Evict(victim, retired[retiredCount++]);
        }
        size_t slot = 0;
        while (slot < slots_.size() && slots_[slot].capacity()) ++slot;
        if (slot == slots_.size()) {
            slot = OldestSlot();
            Evict(slot, retired[retiredCount++]);
        }
        slots_[slot].swap(bytes);
        cachedBytes_ += capacity;
        age_[slot] = ++sequence_;
        // The lock is destroyed before retired capacity is freed.
    }

    void Clear() {
        std::array<Bytes, 4> retired;
        std::lock_guard<std::mutex> lock(mutex_);
        retired.swap(slots_);
        age_.fill(0);
        cachedBytes_ = 0;
        sequence_ = 0;
    }

private:
    size_t OldestSlot() const {
        size_t best = slots_.size();
        for (size_t i = 0; i < slots_.size(); ++i) {
            if (slots_[i].capacity() && (best == slots_.size() || age_[i] < age_[best])) best = i;
        }
        return best;
    }
    void Evict(size_t i, Bytes &retired) {
        cachedBytes_ -= slots_[i].capacity();
        slots_[i].swap(retired);
        age_[i] = 0;
    }

    const size_t maxCachedBytes_;
    size_t cachedBytes_ = 0;
    uint64_t sequence_ = 0;
    std::array<uint64_t, 4> age_{};
    std::array<Bytes, 4> slots_;
    std::mutex mutex_;
};

} // namespace qiscreen
