#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include "raop.h"

namespace qiscreen {
// RAOP prepends 12 hex digits and '@' to the 63-byte DNS label.
inline bool ValidReceiverName(const std::string &name) {
    if (name.empty() || name.size() > 50) return false;
    for (unsigned char c : name) if (c == '.' || c < 32 || c == 127) return false;
    return true;
}

// Set before publishing: both TXT records and RTSP /info use this same mask.
// This receiver uses a single LAN client and has no PIN or password mode.
// Preserve legacy pairing if access control is added or compatibility is requested.
inline void ConfigureMirrorFeatures(dnssd_t *dns, bool hevc, bool legacyPairing) {
    dnssd_set_airplay_features(dns, 27, (legacyPairing || dns->pin_pw) ? 1 : 0);
    dnssd_set_airplay_features(dns, 42, hevc ? 1 : 0);
    dnssd_set_airplay_features(dns, 0, 0); // No standalone HTTP/HLS video player.
    dnssd_set_airplay_features(dns, 4, 0);
}

class LatestCommand {
public:
    uint64_t Issue() { return ++generation_; }
    bool IsCurrent(uint64_t generation) const { return generation == generation_.load(); }
private:
    std::atomic<uint64_t> generation_{0};
};

inline bool StartWithPreferredPort(raop_t *server, unsigned short preferred, unsigned short &actual) {
    actual = preferred;
    if (raop_start_httpd(server, &actual) >= 0 && actual != 0) return true;
    if (!preferred) return false;
    actual = 0;
    return raop_start_httpd(server, &actual) >= 0 && actual != 0;
}
}
