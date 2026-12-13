#include "connection_policy.h"
#include "mdnsd/announce_policy.h"
#include <cstdio>
#include <stdexcept>
#include <string>

static void Check(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}

static void RetrySchedule() {
    mdns_retry_t retry{};
    mdns_retry_start(&retry, 500);
    for (int delay : {1000, 3000, 7000, 15000, 31000}) {
        Check(!mdns_retry_due(&retry, 500 + delay - 1), "early announcement");
        Check(mdns_retry_due(&retry, 500 + delay), "retry missing");
        Check(!mdns_retry_due(&retry, 500 + delay), "duplicate announcement");
    }
    Check(!retry.next_ms && !mdns_retry_due(&retry, 9999999), "unbounded multicast");
    mdns_retry_start(&retry, 10000);
    Check(mdns_retry_due(&retry, 90000), "late wake must announce once");
    Check(retry.next_ms == 92000 && !mdns_retry_due(&retry, 90000), "no catch-up flood");
    mdns_retry_start(&retry, 91000);
    Check(retry.interval_ms == 1000, "manual refresh resets backoff");
}

static void Features() {
    for (int protection : {0, 1, 2}) {
        dnssd_t dns{};
        dns.pin_pw = protection;
        dns.features1 = 0x5A7FFEE6;
        for (bool hevc : {false, true}) {
            for (bool legacy : {false, true, false}) {
                qiscreen::ConfigureMirrorFeatures(&dns, hevc, legacy);
                uint64_t expected = 0x527FFEE6;
                if (legacy || protection) expected |= UINT64_C(1) << 27;
                if (hevc) expected |= UINT64_C(1) << 42;
                Check(dnssd_get_airplay_features(&dns) == expected, "unexpected capability change");
            }
        }
    }
}

int main(int argc, char **argv) {
    try {
        Check(argc == 2, "specify test name");
        if (std::string(argv[1]) == "features") Features();
        else RetrySchedule();
        return 0;
    } catch (const std::exception &e) {
        fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
