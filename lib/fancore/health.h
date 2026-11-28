#pragma once
#include <stdint.h>

namespace fancore {

// Detects a fan that has stopped turning. It arms once a tach signal has been
// seen; after that, RPM 0 for failSec while the fan should be running (and
// graceSec after it started) is a failure. Without a tach it never triggers,
// so the tach stays optional. Regulation doesn't depend on it.
class TachWatch {
public:
    float graceSec = 10;  // spin-up time after the fan is switched on
    float failSec = 10;   // no pulses for this long -> failure

    // fanOn: the fan is supposed to run. rpm: 0 = no pulses.
    void update(bool fanOn, float rpm, float dt) {
        if (!fanOn) {
            onFor_ = zeroFor_ = 0;
            failed_ = false;  // can't tell while it's off
            return;
        }
        onFor_ += dt;
        if (rpm > 0) {
            seen_ = true;
            zeroFor_ = 0;
            failed_ = false;
            return;
        }
        if (seen_ && onFor_ >= graceSec) zeroFor_ += dt;
        if (zeroFor_ >= failSec) failed_ = true;
    }

    bool failed() const { return failed_; }
    bool seen() const { return seen_; }

private:
    bool seen_ = false;
    bool failed_ = false;
    float onFor_ = 0;
    float zeroFor_ = 0;
};

// Conditions shown by the status LED, lowest priority first. The LED shows the
// highest-priority one that is active.
enum class Condition : uint8_t { Ok, TestMode, NoTime, NoWifi, FanFailure, SensorFault };
constexpr int kConditionCount = 6;

inline const char* conditionName(Condition c) {
    switch (c) {
        case Condition::Ok: return "ok";
        case Condition::TestMode: return "test_mode";
        case Condition::NoTime: return "no_time";
        case Condition::NoWifi: return "no_wifi";
        case Condition::FanFailure: return "fan_failure";
        case Condition::SensorFault: return "sensor_fault";
    }
    return "ok";
}

// Set of active conditions (bit n = Condition n; Ok is never set).
struct Problems {
    uint8_t bits = 0;
    void set(Condition c, bool on) {
        if (on) bits |= 1u << (int)c;
        else bits &= ~(1u << (int)c);
    }
    bool has(Condition c) const { return bits & (1u << (int)c); }
    Condition worst() const {
        for (int i = kConditionCount - 1; i > 0; i--)
            if (bits & (1u << i)) return (Condition)i;
        return Condition::Ok;
    }
    // Problems worth reporting to monitoring (test mode and no WiFi aren't:
    // one is deliberate, the other can't be reported anyway).
    bool unhealthy() const {
        return has(Condition::SensorFault) || has(Condition::FanFailure) || has(Condition::NoTime);
    }
};

struct Rgb {
    uint8_t r = 0, g = 0, b = 0;
    bool operator==(const Rgb& o) const { return r == o.r && g == o.g && b == o.b; }
    bool operator!=(const Rgb& o) const { return !(*this == o); }
};

// Full-brightness colour for a condition.
inline Rgb conditionColor(Condition c) {
    switch (c) {
        case Condition::Ok: return {0, 255, 0};             // green
        case Condition::TestMode: return {0, 200, 255};     // cyan
        case Condition::NoTime: return {255, 170, 0};       // yellow
        case Condition::NoWifi: return {0, 0, 255};         // blue
        case Condition::FanFailure: return {255, 0, 200};   // magenta
        case Condition::SensorFault: return {255, 0, 0};    // red
    }
    return {};
}

// Scales a colour by a brightness setting in percent. The scale is squared so
// it follows perceived brightness: low settings stay usable in a dark room.
inline Rgb scaleColor(Rgb c, int brightnessPct) {
    if (brightnessPct <= 0) return {};
    if (brightnessPct > 100) brightnessPct = 100;
    int level = (255 * brightnessPct * brightnessPct + 5000) / 10000;
    if (level < 1) level = 1;
    auto ch = [level](uint8_t v) -> uint8_t { return v ? (uint8_t)((v * level + 254) / 255) : 0; };
    return {ch(c.r), ch(c.g), ch(c.b)};
}

// What the LED should show.
inline Rgb ledColor(const Problems& p, bool okOff, int brightnessPct) {
    const Condition c = p.worst();
    if (c == Condition::Ok && okOff) return {};
    return scaleColor(conditionColor(c), brightnessPct);
}

}  // namespace fancore
