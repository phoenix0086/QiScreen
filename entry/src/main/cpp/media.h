#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <multimedia/player_framework/native_avcodec_base.h>
#include <multimedia/player_framework/native_avbuffer.h>
#include <native_window/external_window.h>
#include <ohaudio/native_audiorenderer.h>
#include "latency_policy.h"
#include "decoder_queue.h"
#include "frame_buffer_pool.h"
#include "pcm_ring.h"

namespace qiscreen {
struct PipelineDiagnostics { LatencySummary queue, decode, sourceAge; };
struct MediaStats {
    std::atomic<uint64_t> frames{0}, dropped{0}, audioFrames{0};
    std::atomic<int> width{1920}, height{1080};
    std::atomic<int> targetFps{60}, requestedWidth{1920}, requestedHeight{1080};
    std::atomic<bool> hardwareVideo{false}, hevc{false};
    std::atomic<uint64_t> receivedBytes{0};
    std::atomic<int64_t> controlConnectedUs{0}, firstFrameAtUs{0};
    std::atomic<int64_t> serviceReadyMs{-1}, decoderSetupMs{-1}, firstFrameMs{-1};
    std::atomic<int64_t> mirrorStartUs{0}, decoderWaitMs{-1};
    std::atomic<bool> lowLatency{true};
    std::atomic<uint64_t> received{0}, decoded{0}, skippedOutputs{0}, timingMatches{0}, directFrames{0};
    std::atomic<int> queuedFrames{0}, queuePeak{0};
    std::atomic<int64_t> ntpRttUs{-1}, lastPerfLogUs{0};
    std::mutex metricsMutex;
    LatencyWindow queueLatency, decodeLatency, sourceAge;
    std::mutex errorMutex;
    std::string error;
    void Error(const std::string &message);
    void ResetLatencyWindows();
    void ResetDiagnostics();
    PipelineDiagnostics Diagnostics();
};

// Only Start/Stop own the codec lifetime. Callbacks never destroy their codec.
class MediaDecoder {
public:
    MediaDecoder(bool video, MediaStats &stats) : video_(video), stats_(stats),
        frameBuffers_(video ? 2 * 1024 * 1024 : 64 * 1024) {}
    ~MediaDecoder() { Stop(); }
    static bool SupportsHevc(int width, int height, int fps);
    void PrepareAvc(OHNativeWindow *window, int width, int height);
    bool StartVideo(OHNativeWindow *window, int width, int height, bool hevc = false);
    void Interrupt();
    bool StartAudio(uint8_t compression);
    void Submit(const uint8_t *data, size_t size, int64_t pts, int64_t captureUs = 0);
    void Stop();
    void SetVolume(float volume);
private:
    struct Input { uint32_t index; OH_AVBuffer *buffer; };
    struct Packet { std::vector<uint8_t> bytes; int64_t pts, receivedUs, captureUs; };
    struct Flight { int64_t pts, receivedUs, submittedUs, captureUs; };
    bool StartVideoCodec(OHNativeWindow *window, int width, int height, bool hevc, bool speculative);
    bool ConfigureCodec(OH_AVFormat *format, OHNativeWindow *window, bool speculative = false);
    bool RunCodec(bool speculative = false);
    OHNativeWindow *preparedWindow_ = nullptr;
    int preparedWidth_ = 0, preparedHeight_ = 0;
    int64_t preparedUs_ = 0;
    void StopLocked();
    void Feed();
    // Copies one compressed frame into a codec input and submits it. Returns false after a
    // fatal error (the stream has already been interrupted).
    bool PushToCodec(const Input &input, const uint8_t *data, size_t size, int64_t pts,
                     int64_t receivedUs, int64_t captureUs);
    static void OnError(OH_AVCodec *, int32_t, void *);
    static void OnFormat(OH_AVCodec *, OH_AVFormat *, void *);
    static void OnInput(OH_AVCodec *, uint32_t, OH_AVBuffer *, void *);
    static void OnOutput(OH_AVCodec *, uint32_t, OH_AVBuffer *, void *);
    static int32_t WriteAudio(OH_AudioRenderer *, void *, void *, int32_t);
    bool CreateRenderer();
    bool video_;
    MediaStats &stats_;
    OH_AVCodec *codec_ = nullptr;
    OH_AudioRenderer *renderer_ = nullptr;
    std::mutex lifecycle_, pcmMutex_, flightMutex_;
    DecoderQueue<Input,Packet> queue_;
    FrameBufferPool<> frameBuffers_;
    PcmRing pcm_;
    std::deque<Flight> flights_;
    FrameCadence cadence_;
    std::atomic<int64_t> latestCaptureUs_{0}, lastPresentedUs_{0};
    std::atomic<bool> running_{false};
    std::atomic<float> volume_{1.0f};
    std::thread feeder_;
};
}
