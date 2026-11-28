#pragma once
#include <stdint.h>

namespace fancore {

// Decides when to send a monitoring ping (healthchecks.io style). Call due()
// about once a second and report each attempt with result().
//
// A ping is due when:
//  - nothing has been sent successfully yet (e.g. just booted), or
//  - health changed since the last successful ping (sent right away), or
//  - the interval has passed since the last successful ping, or
//  - one was requested by hand (sent right away, even during the gap).
// After any attempt the next automatic one waits at least minGapSec, which
// is also the retry delay after a failure and keeps a flapping problem from
// flooding the monitor.
class PingScheduler {
public:
    uint32_t minGapSec = 60;

    bool due(uint32_t nowSec, bool enabled, bool online, bool healthy, uint32_t intervalSec) const {
        if (!enabled || !online) return false;
        if (requested_) return true;
        if (attempted_ && nowSec - lastAttemptSec_ < minGapSec) return false;
        if (!sentOk_) return true;
        if (healthy != lastHealthy_) return true;
        return nowSec - lastOkSec_ >= intervalSec;
    }

    void result(uint32_t nowSec, bool ok, bool healthySent) {
        requested_ = false;
        attempted_ = true;
        lastAttemptSec_ = nowSec;
        if (ok) {
            sentOk_ = true;
            lastOkSec_ = nowSec;
            lastHealthy_ = healthySent;
        }
    }

    void request() { requested_ = true; }

private:
    bool requested_ = false;
    bool attempted_ = false;
    bool sentOk_ = false;
    bool lastHealthy_ = true;
    uint32_t lastAttemptSec_ = 0;
    uint32_t lastOkSec_ = 0;
};

}  // namespace fancore
