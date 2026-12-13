extern "C" {
#include "raop_rtp_mirror.h"
#include "mirror_buffer.h"
}
#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <thread>
#include <unistd.h>
#include <vector>
using namespace std::chrono_literals;
using Bytes = std::vector<unsigned char>;
static void Check(bool ok, const char *why) { if (!ok) throw std::runtime_error(why); }
struct Session {
    std::atomic<int> stage{0};
    std::atomic<bool> ok{true};
    Bytes result;
};
static void Send(int fd, const unsigned char *data, size_t size) {
    Check(send(fd, data, size, 0) == static_cast<ssize_t>(size), "TCP write");
}
static void Packet(int fd, unsigned char type, const Bytes &data) {
    unsigned char header[128]{};
    header[0] = static_cast<unsigned char>(data.size());
    header[4] = type;
    header[6] = type ? 0x16 : 0;
    header[12] = 11;
    float width = 1920, height = 1080;
    memcpy(header + 40, &width, 4);
    memcpy(header + 44, &height, 4);
    Send(fd, header, 3);
    std::this_thread::sleep_for(6ms);
    Send(fd, header + 3, sizeof(header) - 3);
    Send(fd, data.data(), 1);
    std::this_thread::sleep_for(6ms);
    Send(fd, data.data() + 1, data.size() - 1);
}
int main() {
    try {
        ntp_global_init();
        Session session;
        raop_callbacks_t cb{};
        cb.cls = &session;
        cb.video_prepare = [](void *ctx) { static_cast<Session*>(ctx)->stage = 1; };
        cb.video_set_codec_and_size = [](void *ctx, video_codec_t codec, unsigned short w,
            unsigned short h, unsigned short, unsigned short, unsigned short, unsigned short) {
            auto &session = *static_cast<Session*>(ctx);
            if (session.stage != 1 || codec != VIDEO_CODEC_H264 || w != 1920 || h != 1080) session.ok = false;
            session.stage = 2;
            return 0;
        };
        cb.video_process = [](void *ctx, raop_ntp_t*, video_decode_struct *frame) {
            auto &session = *static_cast<Session*>(ctx);
            if (session.stage != 2 || frame->nal_count != 3) session.ok = false;
            session.result.assign(frame->data, frame->data + frame->data_len);
            session.stage = 3;
        };
        unsigned char key[16]{};
        uint64_t id = 41;
        auto *logger = logger_init();
        logger_set_level(logger, LOGGER_EMERG);
        timing_protocol_t protocol = NTP;
        auto *clock = raop_ntp_init(logger, &cb, "127.0.0.1", 4, 0, &protocol);
        auto *mirror = raop_rtp_mirror_init(logger, &cb, clock, "127.0.0.1", 4, key);
        raop_rtp_mirror_init_aes(mirror, &id);
        unsigned short port = 0;
        raop_rtp_mirror_start(mirror, &port, 0);
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Check(connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0, "connect");
        Packet(fd, 1, {1,66,0,32,255,225,0,2,103,11,1,0,2,104,12});
        Bytes slice{0,0,0,3,0x65,11,12};
        auto *sender = mirror_buffer_init(logger, key);
        mirror_buffer_init_aes(sender, &id);
        mirror_buffer_decrypt(sender, slice.data(), slice.data(), slice.size());
        mirror_buffer_destroy(sender);
        Packet(fd, 0, slice);
        for (int i = 0; i < 100 && session.stage != 3; ++i) std::this_thread::sleep_for(5ms);
        Check(session.stage == 3 && session.ok, "prepare, format and frame order");
        Check(session.result == Bytes{0,0,0,1,103,11,0,0,0,1,104,12,0,0,0,1,0x65,11,12}, "received frame");
        unsigned char fragment[130]{32};
        Send(fd, fragment, sizeof(fragment));
        std::this_thread::sleep_for(20ms);
        auto begin = std::chrono::steady_clock::now();
        raop_rtp_mirror_destroy(mirror);
        Check(std::chrono::steady_clock::now() - begin < 150ms, "immediate shutdown during partial payload");
        close(fd);
        raop_ntp_destroy(clock);
        logger_destroy(logger);
        return 0;
    } catch (const std::exception &e) { fprintf(stderr, "%s\n", e.what()); return 1; }
}
