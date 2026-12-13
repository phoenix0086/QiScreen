extern "C" {
#include "raop_rtp.h"
#include "byteutils.h"
#include "mdnsd/mdnsd.h"
}
#include <arpa/inet.h>
#include <chrono>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <thread>
#include <unistd.h>
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
static void Check(bool ok, const char *why) { if (!ok) throw std::runtime_error(why); }
static int Fds() {
    int n = 0;
    for (int fd = 0; fd < 2048; ++fd) if (fcntl(fd, F_GETFD) != -1) ++n;
    return n;
}
static void StopClock() {
    // Receive an actual timing request, but never respond. Stop while recv is pending.
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof(addr);
    Check(bind(fd, reinterpret_cast<sockaddr*>(&addr), len) == 0, "UDP bind");
    Check(getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) == 0, "UDP port");
    timeval timeout{1,0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    auto *logger = logger_init();
    logger_set_level(logger, LOGGER_EMERG);
    raop_callbacks_t cb{};
    timing_protocol_t protocol = NTP;
    auto *clock = raop_ntp_init(logger, &cb, "127.0.0.1", 4, ntohs(addr.sin_port), &protocol);
    Check(clock, "clock init");
    for (int i = 0; i < 3; ++i) {
        unsigned short port = 0;
        raop_ntp_start(clock, &port);
        char buffer[64];
        Check(port && recv(fd, buffer, sizeof(buffer), 0) == 32, "clock request");
        std::this_thread::sleep_for(10ms);
        auto begin = Clock::now();
        raop_ntp_stop(clock);
        double ms = std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
        printf("silent_peer_stop_ms=%.3f\n", ms);
        Check(ms < 150, "must not wait for NTP receive timeout or next clock burst");
    }
    raop_ntp_destroy(clock);
    logger_destroy(logger);
    close(fd);
}
static void SyncClock() {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in peer{};
    peer.sin_family = AF_INET;
    peer.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof(peer);
    Check(bind(fd, reinterpret_cast<sockaddr*>(&peer), len) == 0, "timing bind");
    Check(getsockname(fd, reinterpret_cast<sockaddr*>(&peer), &len) == 0, "timing port");
    timeval timeout{1,0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    auto *logger = logger_init();
    logger_set_level(logger, LOGGER_EMERG);
    raop_callbacks_t cb{};
    timing_protocol_t protocol = NTP;
    auto *clock = raop_ntp_init(logger, &cb, "127.0.0.1", 4, ntohs(peer.sin_port), &protocol);
    Check(clock, "clock init");
    for (int cycle = 0; cycle < 2; ++cycle) {
        unsigned short port = 0;
        raop_ntp_start(clock, &port);
        Check(!raop_ntp_get_remote_time(clock), "no stale clock before synchronization");
        alignas(8) unsigned char packet[32]{};
        Check(recvfrom(fd, packet, sizeof(packet), 0, reinterpret_cast<sockaddr*>(&peer), &len) == 32,
              "time request");
        packet[1] = 0xd3;
        memcpy(packet + 8, packet + 24, 8);
        uint64_t now = raop_ntp_get_local_time();
        byteutils_put_ntp_timestamp(packet, 16, now);
        byteutils_put_ntp_timestamp(packet, 24, now);
        Check(sendto(fd, packet, sizeof(packet), 0, reinterpret_cast<sockaddr*>(&peer), len) == 32,
              "time response");
        double rtt = 0;
        for (int i = 0; i < 100 && !rtt; ++i) {
            std::this_thread::sleep_for(2ms);
            raop_ntp_get_sync_params(clock, nullptr, &rtt);
        }
        Check(rtt > 0, "valid sync response");
        uint64_t remote = raop_ntp_convert_local_time(clock, now);
        Check(remote && raop_ntp_convert_remote_time(clock, remote) == now, "synchronized timestamp roundtrip");
        Check(raop_ntp_get_remote_time(clock) >= remote, "remote clock active");
        raop_ntp_stop(clock);
    }
    raop_ntp_destroy(clock);
    logger_destroy(logger);
    close(fd);
}
static void AudioEvents() {
    auto *logger = logger_init();
    logger_set_level(logger, LOGGER_EMERG);
    raop_callbacks_t cb{};
    std::atomic<int> changes{0};
    cb.cls = &changes;
    cb.audio_set_volume = [](void *ctx, float level) {
        if (level == -12.0f) ++*static_cast<std::atomic<int>*>(ctx);
    };
    unsigned char key[16]{}, iv[16]{}, ct = 8;
    unsigned int rate = 44100;
    auto *audio = raop_rtp_init(logger, &cb, nullptr, "127.0.0.1", 4, key, iv);
    Check(audio, "audio init");
    for (int cycle = 1; cycle <= 3; ++cycle) {
        unsigned short remote = 0, ctrl = 0, data = 0;
        raop_rtp_start_audio(audio, &remote, &ctrl, &data, &ct, &rate);
        Check(ctrl && data, "audio sockets");
        std::this_thread::sleep_for(10ms);
        raop_rtp_set_volume(audio, -12.0f);
        for (int i = 0; i < 100 && changes < cycle; ++i) std::this_thread::sleep_for(2ms);
        Check(changes == cycle, "volume callback without audio packets");
        raop_rtp_stop(audio);
    }
    raop_rtp_destroy(audio);
    logger_destroy(logger);
}
static void StopDiscovery() {
    auto *mdns = mdnsd_init("qiscreen-test.local");
    for (int i = 0; i < 4; ++i) {
        Check(mdnsd_start(mdns) == 0, "discovery bind");
        // Coalesce a burst of refresh commands and race the last with Stop.
        for (int n = 0; n < 8; ++n) mdnsd_refresh(mdns);
        std::this_thread::sleep_for(10ms);
        auto begin = Clock::now();
        mdnsd_refresh(mdns);
        mdnsd_stop(mdns);
        Check(Clock::now() - begin < 150ms, "discovery must be interruptible");
    }
    mdnsd_destroy(mdns);
}
int main(int argc, char **argv) {
    try {
        ntp_global_init();
        Check(argc == 2, "provide test name");
        auto test = !strcmp(argv[1],"clock") ? StopClock : !strcmp(argv[1],"sync") ? SyncClock :
                    !strcmp(argv[1],"audio") ? AudioEvents : StopDiscovery;
        test();
        auto before = Fds();
        test();
        Check(Fds() <= before, "wake descriptors leaked after restart");
        return 0;
    } catch (const std::exception &err) { fprintf(stderr, "%s\n", err.what()); return 1; }
}
