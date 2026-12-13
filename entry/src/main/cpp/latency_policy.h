#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace qiscreen {
struct LatencySummary { int samples = 0; double p50Ms = -1, p95Ms = -1, maxMs = -1; };
// Caller serializes access. Fixed storage keeps diagnostics from growing with stream duration.
class LatencyWindow {
public:
    void Add(int64_t us) {
        if (us < 0 || us > 30000000) return;
        values_[next_] = us; next_ = (next_ + 1) % values_.size();
        if (count_ < values_.size()) ++count_;
    }
    void Reset() { count_ = 0; next_ = 0; }
    LatencySummary Snapshot() const {
        if (!count_) return {};
        auto copy = values_; std::sort(copy.begin(), copy.begin() + count_);
        const size_t p95 = (count_ * 95 + 99) / 100 - 1;
        return {static_cast<int>(count_), copy[(count_ - 1) / 2] / 1000.0,
                copy[p95] / 1000.0, copy[count_ - 1] / 1000.0};
    }
private:
    std::array<int64_t, 120> values_{};
    size_t count_ = 0, next_ = 0;
};

constexpr int64_t kMinFrameIntervalUs = 8333;   // 120 Hz
constexpr int64_t kMaxFrameIntervalUs = 50000;  // 20 Hz
inline int64_t ClampFrameInterval(int64_t us) {
    return std::clamp<int64_t>(us, kMinFrameIntervalUs, kMaxFrameIntervalUs);
}

// Tracks the sender's real cadence. macOS may drive an AirPlay display at 30 Hz even when
// 60 was requested, so fixed 60 Hz thresholds are wrong. Add() is called by one producer;
// IntervalUs() may be read from codec callback threads.
class FrameCadence {
public:
    void Reset(int64_t fallbackUs) { last_ = 0; intervalUs_ = ClampFrameInterval(fallbackUs); }
    void Add(int64_t captureUs) {
        if (captureUs <= 0) return;
        if (last_ > 0 && captureUs > last_) {
            const int64_t delta = captureUs - last_;
            // Static desktops send sparse frames; ignore idle gaps and same-instant duplicates.
            if (delta >= 4000 && delta <= 100000) {
                const int64_t current = intervalUs_.load(std::memory_order_relaxed);
                intervalUs_.store(ClampFrameInterval(current + (delta - current) / 8), std::memory_order_relaxed);
            }
        }
        last_ = captureUs;
    }
    int64_t IntervalUs() const { return intervalUs_.load(std::memory_order_relaxed); }
private:
    int64_t last_ = 0;
    std::atomic<int64_t> intervalUs_{16667};
};

// newerFrames: frames already received after this one (still queued or inside the decoder).
inline bool SkipObsoleteOutput(bool enabled, int64_t captureUs, int64_t latestCaptureUs,
                               int64_t receivedUs, int64_t nowUs, int64_t lastPresentedUs,
                               int64_t frameIntervalUs, size_t newerFrames) {
    if (!enabled || lastPresentedUs <= 0 || captureUs <= 0 || latestCaptureUs <= captureUs) return false;
    // Dropping a frame that has only one successor makes cursor motion visibly jump while
    // saving at most one frame of latency. Catch up only on a real backlog.
    if (newerFrames < 2) return false;
    const int64_t interval = ClampFrameInterval(frameIntervalUs);
    // Guarantee visible progress after a stall.
    if (nowUs < lastPresentedUs || nowUs - lastPresentedUs >= std::max<int64_t>(100000, 3 * interval)) return false;
    const int64_t lead = latestCaptureUs - captureUs;
    if (lead > 5000000) return false; // Clock discontinuity, not a reliable latency sample.
    // Thresholds scale with the actual cadence: at 30 Hz the old fixed 50 ms limit was only
    // 1.5 frames and discarded healthy output, which made the cursor stutter.
    return lead > 3 * interval || (receivedUs > 0 && nowUs - receivedUs > 4 * interval);
}
}
