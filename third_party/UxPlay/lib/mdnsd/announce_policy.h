/* QiScreen: bounded mDNS announcements. The first announcement is sent immediately. */
#ifndef QISCREEN_ANNOUNCE_POLICY_H
#define QISCREEN_ANNOUNCE_POLICY_H
#include <stdint.h>

typedef struct {
    int64_t next_ms;
    int interval_ms;
} mdns_retry_t;

static inline void mdns_retry_start(mdns_retry_t *retry, int64_t now_ms)
{
    retry->interval_ms = 1000;
    retry->next_ms = now_ms + retry->interval_ms;
}

static inline int mdns_retry_due(mdns_retry_t *retry, int64_t now_ms)
{
    if (!retry->next_ms || now_ms < retry->next_ms) return 0;
    // One burst at 0, 1, 3, 7, 15 and 31 seconds. Never replay missed ticks in a burst.
    retry->interval_ms *= 2;
    retry->next_ms = retry->interval_ms <= 16000 ? now_ms + retry->interval_ms : 0;
    return 1;
}
#endif
