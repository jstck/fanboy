#include <ArduinoJson.h>
#include <unity.h>

#include "controller.h"
#include "health.h"
#include "history.h"
#include "kickstart.h"
#include "pid.h"
#include "ping.h"
#include "schedule.h"
#include "settings_json.h"
#include "tach.h"

using namespace fancore;

void setUp() {}
void tearDown() {}

// ---------- schedule ----------

static WeekSchedule emptySchedule() {
    WeekSchedule s;
    for (auto& d : s.days) d = DayWindow{};
    return s;
}

static const int MON = 0, TUE = 1, SUN = 6;
static int hm(int h, int m) { return h * 60 + m; }

void test_schedule_same_day_window() {
    WeekSchedule s = emptySchedule();
    s.days[MON] = {true, (uint16_t)hm(13, 0), (uint16_t)hm(15, 0)};
    TEST_ASSERT_FALSE(scheduleActive(s, MON, hm(12, 59)));
    TEST_ASSERT_TRUE(scheduleActive(s, MON, hm(13, 0)));
    TEST_ASSERT_TRUE(scheduleActive(s, MON, hm(14, 59)));
    TEST_ASSERT_FALSE(scheduleActive(s, MON, hm(15, 0)));
    TEST_ASSERT_FALSE(scheduleActive(s, TUE, hm(14, 0)));
}

void test_schedule_crosses_midnight() {
    WeekSchedule s = emptySchedule();
    s.days[MON] = {true, (uint16_t)hm(21, 30), (uint16_t)hm(7, 0)};
    TEST_ASSERT_FALSE(scheduleActive(s, MON, hm(6, 0)));  // belongs to (disabled) Sunday night
    TEST_ASSERT_FALSE(scheduleActive(s, MON, hm(21, 29)));
    TEST_ASSERT_TRUE(scheduleActive(s, MON, hm(21, 30)));
    TEST_ASSERT_TRUE(scheduleActive(s, MON, hm(23, 59)));
    TEST_ASSERT_TRUE(scheduleActive(s, TUE, hm(0, 0)));
    TEST_ASSERT_TRUE(scheduleActive(s, TUE, hm(6, 59)));
    TEST_ASSERT_FALSE(scheduleActive(s, TUE, hm(7, 0)));
    TEST_ASSERT_FALSE(scheduleActive(s, TUE, hm(22, 0)));  // Tuesday itself disabled
}

void test_schedule_sunday_wraps_to_monday() {
    WeekSchedule s = emptySchedule();
    s.days[SUN] = {true, (uint16_t)hm(22, 0), (uint16_t)hm(6, 0)};
    TEST_ASSERT_TRUE(scheduleActive(s, SUN, hm(23, 0)));
    TEST_ASSERT_TRUE(scheduleActive(s, MON, hm(5, 59)));
    TEST_ASSERT_FALSE(scheduleActive(s, MON, hm(6, 0)));
}

void test_schedule_disabled_day_tail_still_runs() {
    // Monday's window runs into Tuesday morning even if Tuesday itself is disabled,
    // and a disabled Monday does not produce a Tuesday-morning tail.
    WeekSchedule s = emptySchedule();
    s.days[MON] = {false, (uint16_t)hm(21, 0), (uint16_t)hm(7, 0)};
    s.days[TUE] = {true, (uint16_t)hm(21, 0), (uint16_t)hm(7, 0)};
    TEST_ASSERT_FALSE(scheduleActive(s, TUE, hm(3, 0)));
    TEST_ASSERT_TRUE(scheduleActive(s, TUE, hm(22, 0)));
}

void test_schedule_start_equals_stop_is_24h() {
    WeekSchedule s = emptySchedule();
    s.days[MON] = {true, (uint16_t)hm(12, 0), (uint16_t)hm(12, 0)};
    TEST_ASSERT_TRUE(scheduleActive(s, MON, hm(12, 0)));
    TEST_ASSERT_TRUE(scheduleActive(s, TUE, hm(11, 59)));
    TEST_ASSERT_FALSE(scheduleActive(s, TUE, hm(12, 0)));
}

void test_weekday_from_tm() {
    TEST_ASSERT_EQUAL(SUN, weekdayFromTm(0));
    TEST_ASSERT_EQUAL(MON, weekdayFromTm(1));
}

// ---------- PID ----------

void test_pid_proportional_direction_and_clamp() {
    Pid p;
    p.kp = 30;
    p.outMax = 80;
    TEST_ASSERT_FLOAT_WITHIN(0.01, 30, p.update(21, 20, 1));  // 1 °C too warm -> 30 %
    TEST_ASSERT_FLOAT_WITHIN(0.01, 0, p.update(19, 20, 1));   // too cold -> 0
    TEST_ASSERT_FLOAT_WITHIN(0.01, 80, p.update(30, 20, 1));  // clamped to max
}

void test_pid_anti_windup() {
    Pid p;
    p.kp = 10;
    p.ki = 1;
    p.outMax = 100;
    // Long time far too warm: output saturates, integral must not run away.
    for (int i = 0; i < 1000; i++) p.update(30, 20, 1);
    TEST_ASSERT_TRUE(p.integral() <= 100);
    // As soon as the room is below setpoint the output must drop quickly, not stay
    // pinned by a huge wound-up integral.
    float out = 0;
    for (int i = 0; i < 20; i++) out = p.update(19, 20, 1);
    TEST_ASSERT_TRUE(out < 100);
}

void test_pid_integral_does_not_go_negative() {
    Pid p;
    p.kp = 0;
    p.ki = 1;
    for (int i = 0; i < 100; i++) p.update(15, 20, 1);  // very cold for a long time
    TEST_ASSERT_FLOAT_WITHIN(0.001, 0, p.integral());
    // Slightly warm: should respond immediately, not after unwinding a negative integral.
    TEST_ASSERT_TRUE(p.update(20.5, 20, 1) > 0);
}

// ---------- fader ----------

void test_fader_timing_and_reversal() {
    Fader f;
    // 30 s full scale -> 50 % takes 15 s.
    for (int i = 0; i < 14; i++) f.step(50, 1, 30);
    TEST_ASSERT_TRUE(f.value() < 50);
    f.step(50, 1, 30);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 50, f.value());
    // Reverse mid-fade: goes down at the same rate from where it is.
    f.set(40);
    f.step(0, 3, 30);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 30, f.value());
    f.step(100, 0, 0);  // zero fade time -> instant
    TEST_ASSERT_FLOAT_WITHIN(0.01, 100, f.value());
}

void test_fader_floor() {
    Fader f;
    // Starting from 0 jumps to the floor, then fades on up (10 %/s).
    f.step(60, 1, 10, 25);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 25, f.value());
    f.step(60, 1, 10, 25);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 35, f.value());
    // Fading out goes 35 -> 25, then straight to 0 rather than below the floor.
    f.step(0, 1, 10, 25);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 25, f.value());
    f.step(0, 1, 10, 25);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 0, f.value());
    // A target below the floor (e.g. a low fault duty) is used as is.
    f.step(10, 1, 10, 25);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 10, f.value());
}

// ---------- kickstart ----------

void test_kickstart() {
    Kickstart k;
    // From standstill: 75 % for 0.5 s (5 ticks of 0.1 s), then the real duty.
    for (int i = 0; i < 5; i++) TEST_ASSERT_FLOAT_WITHIN(0.01, 75, k.apply(30, 75, 0.5f, 0.1f));
    TEST_ASSERT_TRUE(k.kicking());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 30, k.apply(30, 75, 0.5f, 0.1f));
    TEST_ASSERT_FALSE(k.kicking());
    // Already running: no kick when the duty changes.
    TEST_ASSERT_FLOAT_WITHIN(0.01, 20, k.apply(20, 75, 0.5f, 0.1f));
    // Stopping cancels; the next start kicks again, even if stopped only briefly.
    TEST_ASSERT_FLOAT_WITHIN(0.01, 0, k.apply(0, 75, 0.5f, 0.1f));
    TEST_ASSERT_FLOAT_WITHIN(0.01, 75, k.apply(30, 75, 0.5f, 0.1f));
    TEST_ASSERT_FLOAT_WITHIN(0.01, 0, k.apply(0, 75, 0.5f, 0.1f));  // stop mid-kick
    TEST_ASSERT_FALSE(k.kicking());
    // A start above the kick duty isn't lowered, and kickSec 0 disables it.
    TEST_ASSERT_FLOAT_WITHIN(0.01, 90, k.apply(90, 75, 0.5f, 0.1f));
    k.apply(0, 75, 0, 0.1f);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 30, k.apply(30, 75, 0, 0.1f));
}

// ---------- controller ----------

static Settings testSettings() {
    Settings s;
    s.setpoint = 20;
    s.kp = 30;
    s.ki = 0;
    s.kd = 0;
    s.minDuty = 25;
    s.maxDuty = 100;
    s.fadeSec = 10;
    s.fallbackDuty = 40;
    s.mode = Mode::Auto;
    s.schedule = emptySchedule();
    s.schedule.days[MON] = {true, (uint16_t)hm(21, 0), (uint16_t)hm(7, 0)};
    return s;
}

static ControlInput tick(int minute, float temp, bool valid = true, int weekday = MON) {
    ControlInput in;
    in.dt = 1;
    in.newSample = true;
    in.sampleValid = valid;
    in.temp = temp;
    in.timeValid = true;
    in.weekday = weekday;
    in.minuteOfDay = minute;
    return in;
}

static void run(Controller& c, const Settings& s, int seconds, int minute, float temp, bool valid = true,
                int weekday = MON) {
    for (int i = 0; i < seconds; i++) c.update(s, tick(minute, temp, valid, weekday));
}

void test_controller_full_cycle() {
    Controller c;
    Settings s = testSettings();

    run(c, s, 5, hm(20, 0), 22);  // outside window
    TEST_ASSERT_EQUAL(State::Idle, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 0, c.duty());

    // Window starts: 2 °C over -> 60 % target, fade at 10 %/s.
    c.update(s, tick(hm(21, 0), 22));
    TEST_ASSERT_EQUAL(State::FadingIn, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 60, c.target());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 25, c.duty());  // starts at min duty, not from 0
    run(c, s, 4, hm(21, 1), 22);
    TEST_ASSERT_EQUAL(State::Regulating, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 60, c.duty());

    // Cooler than setpoint -> held at min duty (allowStop off).
    run(c, s, 10, hm(22, 0), 19);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 25, c.duty());
    TEST_ASSERT_EQUAL(State::Regulating, c.state());

    // Warm again, then the window ends -> fade out from 60, stopping at min duty.
    run(c, s, 10, hm(6, 59), 22, true, TUE);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 60, c.duty());
    c.update(s, tick(hm(7, 0), 22, true, TUE));
    TEST_ASSERT_EQUAL(State::FadingOut, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 50, c.duty());
    for (int i = 0; i < 2; i++) c.update(s, tick(hm(7, 0), 22, true, TUE));
    TEST_ASSERT_FLOAT_WITHIN(0.01, 30, c.duty());
    c.update(s, tick(hm(7, 0), 22, true, TUE));
    TEST_ASSERT_EQUAL(State::Idle, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 0, c.duty());
}

void test_controller_heating_direction() {
    Controller c;
    Settings s = testSettings();
    s.fadeSec = 0;
    s.mode = Mode::On;
    s.direction = Direction::Heat;
    run(c, s, 2, hm(12, 0), 18);  // 2 °C below setpoint -> 60 %
    TEST_ASSERT_FLOAT_WITHIN(0.01, 60, c.duty());
    run(c, s, 2, hm(12, 0), 22);  // above setpoint -> min duty
    TEST_ASSERT_FLOAT_WITHIN(0.01, 25, c.duty());
}

void test_controller_auto_needs_time_sync() {
    Controller c;
    Settings s = testSettings();
    ControlInput in = tick(hm(22, 0), 25);
    in.timeValid = false;
    for (int i = 0; i < 5; i++) c.update(s, in);
    TEST_ASSERT_FALSE(c.active());

    s.mode = Mode::On;  // manual on works without time
    c.update(s, in);
    TEST_ASSERT_TRUE(c.active());

    s.mode = Mode::Off;  // off overrides the schedule
    c.update(s, tick(hm(22, 0), 25));
    TEST_ASSERT_FALSE(c.active());
}

void test_controller_clock_fallback_runs_auto_as_on() {
    Controller c;
    Settings s = testSettings();
    ControlInput in = tick(hm(12, 0), 25);  // outside the window, but no clock anyway
    in.timeValid = false;
    in.clockFallback = true;
    c.update(s, in);
    TEST_ASSERT_TRUE(c.active());
    // Once the clock is set, the schedule decides again (12:00 is outside it).
    c.update(s, tick(hm(12, 0), 25));
    TEST_ASSERT_FALSE(c.active());
}

void test_controller_sensor_fault_fallback() {
    Controller c;
    Settings s = testSettings();
    s.fadeSec = 0;
    run(c, s, 2, hm(22, 0), 21);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 30, c.duty());

    run(c, s, 2, hm(22, 0), 0, false);  // two bad reads: not yet a fault
    TEST_ASSERT_FALSE(c.sensorFault());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 30, c.duty());

    c.update(s, tick(hm(22, 0), 0, false));  // third
    TEST_ASSERT_TRUE(c.sensorFault());
    TEST_ASSERT_EQUAL(State::Fault, c.state());
    TEST_ASSERT_TRUE(c.holding());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 30, c.duty());  // holds the last duty, not fallbackDuty

    c.update(s, tick(hm(22, 0), 21));  // recovers on the next good read
    TEST_ASSERT_FALSE(c.sensorFault());
    TEST_ASSERT_EQUAL(State::Regulating, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 30, c.duty());
}

void test_controller_sensor_recovery_is_bumpless() {
    Controller c;
    Settings s = testSettings();
    s.fadeSec = 0;
    s.ki = 0.1f;
    run(c, s, 100, hm(22, 0), 21);  // P 30 + integral ~10
    const float before = c.duty();
    TEST_ASSERT_TRUE(before > 39);
    run(c, s, 3, hm(22, 0), 0, false);
    TEST_ASSERT_FLOAT_WITHIN(0.01, before, c.duty());  // held
    // Back at 20.5 °C. A fresh PI would give 15 %; instead it continues from
    // the held duty, with the integral taking up the difference.
    c.update(s, tick(hm(22, 0), 20.5f));
    TEST_ASSERT_EQUAL(State::Regulating, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.1, before, c.duty());
}

void test_controller_sensor_fault_hold_details() {
    Settings s = testSettings();
    s.fadeSec = 0;

    // No good reading since boot: fallbackDuty.
    Controller boot;
    run(boot, s, 3, hm(22, 0), 0, false);
    TEST_ASSERT_EQUAL(State::Fault, boot.state());
    TEST_ASSERT_FALSE(boot.holding());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 40, boot.duty());

    // Demand was 0 (room cool): holds min duty.
    Controller cool;
    run(cool, s, 3, hm(22, 0), 19);
    run(cool, s, 3, hm(22, 0), 0, false);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 25, cool.duty());

    // The held duty survives an inactive spell: the next window uses it.
    Controller c;
    run(c, s, 3, hm(22, 0), 21);  // 30 %
    run(c, s, 3, hm(8, 0), 21, true, TUE);  // window over
    TEST_ASSERT_FLOAT_WITHIN(0.01, 0, c.duty());
    run(c, s, 3, hm(8, 0), 0, false, TUE);  // sensor dies during the day
    TEST_ASSERT_FLOAT_WITHIN(0.01, 0, c.duty());
    s.schedule.days[TUE] = {true, (uint16_t)hm(21, 0), (uint16_t)hm(7, 0)};
    run(c, s, 1, hm(21, 0), 0, false, TUE);  // next window starts
    TEST_ASSERT_EQUAL(State::Fault, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 30, c.duty());
}

void test_controller_allow_stop_hysteresis() {
    Controller c;
    Settings s = testSettings();
    s.fadeSec = 0;
    s.allowStop = true;
    run(c, s, 5, hm(22, 0), 21);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 30, c.duty());

    // Too cold: holds min duty until the stop delay elapses, then stops.
    run(c, s, (int)Controller::kStopDelaySec - 5, hm(22, 0), 19);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 25, c.duty());
    run(c, s, 10, hm(22, 0), 19);
    TEST_ASSERT_EQUAL(State::Standby, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 0, c.duty());

    // Slightly warm (PI demand 15 % < minDuty 25 %): stays stopped.
    run(c, s, 5, hm(22, 0), 20.5);
    TEST_ASSERT_EQUAL(State::Standby, c.state());
    // Warm enough (demand 30 %): restarts.
    run(c, s, 1, hm(22, 0), 21);
    TEST_ASSERT_EQUAL(State::Regulating, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 30, c.duty());
}

void test_controller_resume_fades_out_when_off() {
    Controller c;
    Settings s = testSettings();
    s.mode = Mode::Off;
    run(c, s, 3, hm(22, 0), 22);
    c.resumeFrom(80);  // test mode left the fan at 80 %
    c.update(s, tick(hm(22, 0), 22));
    TEST_ASSERT_EQUAL(State::FadingOut, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 70, c.duty());  // 10 %/s from 80, no jump
    run(c, s, 8, hm(22, 0), 22);
    TEST_ASSERT_EQUAL(State::Idle, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 0, c.duty());
}

void test_controller_resume_fades_to_pid_target() {
    Controller c;
    Settings s = testSettings();
    s.mode = Mode::On;
    run(c, s, 20, hm(12, 0), 22);  // regulating at 60 %
    TEST_ASSERT_EQUAL(State::Regulating, c.state());
    c.resumeFrom(10);
    c.update(s, tick(hm(12, 0), 22));
    TEST_ASSERT_EQUAL(State::FadingIn, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 20, c.duty());  // from 10, not from 60 or 0
    run(c, s, 5, hm(12, 0), 22);
    TEST_ASSERT_EQUAL(State::Regulating, c.state());
    TEST_ASSERT_FLOAT_WITHIN(0.01, 60, c.duty());
}

// ---------- tach ----------

// Feeds the meter one update per second of a fan pulsing at `hz`, starting
// from the given counter state. Returns the micros() of the last pulse.
static uint32_t pulse(TachMeter& m, uint32_t& count, uint32_t& us, uint32_t& ms, float hz, int seconds) {
    const uint32_t period = (uint32_t)(1e6f / hz);
    for (int s = 0; s < seconds; s++) {
        const uint32_t n = (uint32_t)hz;
        count += n;
        us += n * period;
        ms += 1000;
        m.update(count, us, ms);
    }
    return us;
}

void test_tach_rpm_and_ppr() {
    TachMeter m;
    uint32_t count = 0, us = 0, ms = 0;
    pulse(m, count, us, ms, 40, 3);  // 40 Hz
    TEST_ASSERT_FLOAT_WITHIN(0.01, 40, m.hz());
    TEST_ASSERT_FLOAT_WITHIN(0.1, 1200, m.rpm(2));
    TEST_ASSERT_FLOAT_WITHIN(0.1, 600, m.rpm(4));
}

void test_tach_micros_wrap() {
    TachMeter m;
    uint32_t count = 0, us = 0xFFFFFFFFu - 1500000u, ms = 0;  // wraps during the run
    pulse(m, count, us, ms, 50, 4);
    TEST_ASSERT_TRUE(us < 0xFFFFFFFFu - 1500000u);  // did wrap
    TEST_ASSERT_FLOAT_WITHIN(0.01, 50, m.hz());
}

void test_tach_stop_and_restart() {
    TachMeter m;
    uint32_t count = 0, us = 0, ms = 0;
    pulse(m, count, us, ms, 40, 3);
    // No pulses: still reports the last speed briefly, then 0.
    for (int i = 0; i < 2; i++) m.update(count, us, ms += 1000);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 40, m.hz());
    m.update(count, us, ms += 1000);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 0, m.hz());
    // A minute later it restarts. The first update only takes a baseline
    // (no bogus low reading measured from the old pulse), the next is exact.
    ms += 60000;
    us += 60000000;
    pulse(m, count, us, ms, 20, 1);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 0, m.hz());
    pulse(m, count, us, ms, 20, 1);
    TEST_ASSERT_FLOAT_WITHIN(0.01, 20, m.hz());
}

// ---------- health: fan failure, LED ----------

static void watch(TachWatch& w, bool on, float rpm, int seconds) {
    for (int i = 0; i < seconds * 10; i++) w.update(on, rpm, 0.1f);
}

void test_tach_watch() {
    TachWatch w;  // grace 10 s, fail 10 s
    // Never seen a tach signal: no alarm, however long the fan runs at 0 rpm.
    watch(w, true, 0, 60);
    TEST_ASSERT_FALSE(w.failed());
    // Signal seen, then lost: failure after the fail time.
    watch(w, true, 900, 1);
    watch(w, true, 0, 9);
    TEST_ASSERT_FALSE(w.failed());
    watch(w, true, 0, 2);
    TEST_ASSERT_TRUE(w.failed());
    // Pulses return: cleared.
    watch(w, true, 900, 1);
    TEST_ASSERT_FALSE(w.failed());
    // Fan off: no alarm, and the next start gets the grace period first.
    watch(w, false, 0, 30);
    TEST_ASSERT_FALSE(w.failed());
    watch(w, true, 0, 15);  // 10 s grace + 5 s
    TEST_ASSERT_FALSE(w.failed());
    watch(w, true, 0, 6);
    TEST_ASSERT_TRUE(w.failed());
}

void test_health_priority_and_led() {
    Problems p;
    TEST_ASSERT_EQUAL(Condition::Ok, p.worst());
    TEST_ASSERT_FALSE(p.unhealthy());
    p.set(Condition::TestMode, true);
    p.set(Condition::NoWifi, true);
    TEST_ASSERT_EQUAL(Condition::NoWifi, p.worst());
    TEST_ASSERT_FALSE(p.unhealthy());  // neither is reported as a failure
    p.set(Condition::SensorFault, true);
    p.set(Condition::FanFailure, true);
    TEST_ASSERT_EQUAL(Condition::SensorFault, p.worst());
    TEST_ASSERT_TRUE(p.unhealthy());
    p.set(Condition::SensorFault, false);
    TEST_ASSERT_EQUAL(Condition::FanFailure, p.worst());

    // LED: OK is green or off; brightness is squared, never 0 unless set to 0.
    Problems ok;
    TEST_ASSERT_TRUE(ledColor(ok, true, 100) == Rgb{});
    TEST_ASSERT_EQUAL(255, ledColor(ok, false, 100).g);
    TEST_ASSERT_EQUAL(64, scaleColor({255, 0, 0}, 50).r);
    TEST_ASSERT_EQUAL(10, scaleColor({255, 0, 0}, 20).r);
    TEST_ASSERT_EQUAL(1, scaleColor({255, 0, 0}, 1).r);
    TEST_ASSERT_TRUE(scaleColor({255, 255, 255}, 0) == Rgb{});
    TEST_ASSERT_EQUAL(255, ledColor(p, true, 100).r);  // a problem shows even with "OK is off"
}

// ---------- monitoring ping scheduling ----------

void test_ping_scheduler() {
    PingScheduler p;  // min gap 60 s
    const uint32_t hour = 3600;
    TEST_ASSERT_FALSE(p.due(5, false, true, true, hour));  // no URL
    TEST_ASSERT_FALSE(p.due(5, true, false, true, hour));  // offline
    TEST_ASSERT_TRUE(p.due(5, true, true, true, hour));    // first ping after boot

    p.result(5, false, true);  // failed: retry after the gap
    TEST_ASSERT_FALSE(p.due(30, true, true, true, hour));
    TEST_ASSERT_TRUE(p.due(65, true, true, true, hour));
    p.result(65, true, true);

    TEST_ASSERT_FALSE(p.due(65 + hour - 1, true, true, true, hour));  // interval
    TEST_ASSERT_TRUE(p.due(65 + hour, true, true, true, hour));

    // Health changes: right away, but not within the gap after the last attempt.
    TEST_ASSERT_FALSE(p.due(100, true, true, false, hour));
    TEST_ASSERT_TRUE(p.due(125, true, true, false, hour));
    p.result(125, true, false);
    TEST_ASSERT_FALSE(p.due(200, true, true, false, hour));  // still unhealthy: nothing new
    TEST_ASSERT_TRUE(p.due(200, true, true, true, hour));    // recovered

    // Manual request: immediately, even inside the gap.
    p.result(200, true, true);
    p.request();
    TEST_ASSERT_TRUE(p.due(201, true, true, true, hour));
    p.result(201, true, true);
    TEST_ASSERT_FALSE(p.due(202, true, true, true, hour));
}

// ---------- history ----------

void test_ring_overwrites_oldest() {
    Ring<int, 3> r;
    for (int i = 1; i <= 5; i++) r.push(i);
    TEST_ASSERT_EQUAL(3, r.size());
    TEST_ASSERT_EQUAL(3, r.at(0));
    TEST_ASSERT_EQUAL(5, r.at(2));
}

void test_history_averager() {
    HistoryAverager a;
    a.add(true, 20, 10, false, 800, 1);
    a.add(true, 22, 30, true, 1000, 1);
    a.add(false, 0, 50, false, 0, 2);  // invalid temp / no rpm are left out of those averages
    HistorySample s = a.take(60);
    TEST_ASSERT_EQUAL(2100, s.tempCenti);
    TEST_ASSERT_EQUAL(35, s.duty);
    TEST_ASSERT_EQUAL(900, s.rpm);
    TEST_ASSERT_EQUAL(1, s.flags);
    HistorySample empty = a.take(120);
    TEST_ASSERT_EQUAL(HistorySample::kNoTemp, empty.tempCenti);
    TEST_ASSERT_EQUAL(0, empty.rpm);
    TEST_ASSERT_EQUAL(0, empty.flags);
}

// ---------- settings JSON ----------

void test_settings_roundtrip() {
    Settings s;
    s.setpoint = 18.5f;
    s.mode = Mode::On;
    s.schedule.days[3] = {false, (uint16_t)hm(22, 15), (uint16_t)hm(6, 45)};
    JsonDocument doc;
    settingsToJson(s, doc.to<JsonObject>());
    Settings back;
    back.setpoint = 0;
    TEST_ASSERT_EQUAL_STRING("", settingsFromJson(doc.as<JsonObjectConst>(), Settings{}, back).c_str());
    TEST_ASSERT_FLOAT_WITHIN(0.001, 18.5, back.setpoint);
    TEST_ASSERT_EQUAL(Mode::On, back.mode);
    TEST_ASSERT_FALSE(back.schedule.days[3].enabled);
    TEST_ASSERT_EQUAL(hm(22, 15), back.schedule.days[3].startMin);
    TEST_ASSERT_EQUAL(hm(6, 45), back.schedule.days[3].stopMin);

    s.pwmInvert = false;
    s.tachPpr = 4;
    settingsToJson(s, doc.to<JsonObject>());
    TEST_ASSERT_EQUAL_STRING("", settingsFromJson(doc.as<JsonObjectConst>(), Settings{}, back).c_str());
    TEST_ASSERT_FALSE(back.pwmInvert);
    TEST_ASSERT_EQUAL(4, back.tachPpr);

    s.direction = Direction::Heat;
    s.fanType = FanType::ThreePin;
    s.kickDuty = 90;
    s.kickSec = 1.5f;
    settingsToJson(s, doc.to<JsonObject>());
    TEST_ASSERT_EQUAL_STRING("", settingsFromJson(doc.as<JsonObjectConst>(), Settings{}, back).c_str());
    TEST_ASSERT_EQUAL(Direction::Heat, back.direction);
    TEST_ASSERT_EQUAL(FanType::ThreePin, back.fanType);
    TEST_ASSERT_FLOAT_WITHIN(0.001, 90, back.kickDuty);
    TEST_ASSERT_FLOAT_WITHIN(0.001, 1.5, back.kickSec);

    s.ledBrightness = 5;
    s.ledOkOff = true;
    settingsToJson(s, doc.to<JsonObject>());
    TEST_ASSERT_EQUAL_STRING("", settingsFromJson(doc.as<JsonObjectConst>(), Settings{}, back).c_str());
    TEST_ASSERT_EQUAL(5, back.ledBrightness);
    TEST_ASSERT_TRUE(back.ledOkOff);

    s.pingUrl = "https://hc-ping.com/abc";
    s.pingIntervalMin = 15;
    settingsToJson(s, doc.to<JsonObject>());
    TEST_ASSERT_EQUAL_STRING("", settingsFromJson(doc.as<JsonObjectConst>(), Settings{}, back).c_str());
    TEST_ASSERT_EQUAL_STRING("https://hc-ping.com/abc", back.pingUrl.c_str());
    TEST_ASSERT_EQUAL(15, back.pingIntervalMin);
}

static std::string applyJson(const char* json, Settings& out) {
    JsonDocument doc;
    deserializeJson(doc, json);
    return settingsFromJson(doc.as<JsonObjectConst>(), Settings{}, out);
}

void test_settings_partial_update_and_rejects() {
    Settings out;
    out.setpoint = 99;
    TEST_ASSERT_EQUAL_STRING("", applyJson("{\"setpoint\":22}", out).c_str());
    TEST_ASSERT_FLOAT_WITHIN(0.001, 22, out.setpoint);
    TEST_ASSERT_FLOAT_WITHIN(0.001, 25, out.minDuty);  // untouched -> default

    Settings untouched;
    untouched.setpoint = 12;
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"minDuty\":80,\"maxDuty\":50}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"setpoint\":\"hot\"}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"mode\":\"turbo\"}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"schedule\":[{}]}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"tachPpr\":0}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"tachPpr\":9}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"tachPpr\":2.5}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"pwmInvert\":1}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"direction\":\"up\"}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"fanType\":\"2pin\"}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"kickDuty\":101}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"kickSec\":-1}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"ledBrightness\":101}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"ledOkOff\":\"yes\"}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"pingUrl\":\"hc-ping.com/abc\"}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"pingUrl\":\"https://x/a b\"}", untouched).size());
    TEST_ASSERT_NOT_EQUAL(0, applyJson("{\"pingIntervalMin\":0}", untouched).size());
    Settings off;
    TEST_ASSERT_EQUAL_STRING("", applyJson("{\"pingUrl\":\"\"}", off).c_str());  // empty = off
    TEST_ASSERT_NOT_EQUAL(0, applyJson(
        "{\"schedule\":[{\"start\":\"25:00\"},{},{},{},{},{},{}]}", untouched).size());
    TEST_ASSERT_FLOAT_WITHIN(0.001, 12, untouched.setpoint);  // failed updates don't write
}

void test_parse_hhmm() {
    TEST_ASSERT_EQUAL(hm(7, 5), parseHhMm("07:05"));
    TEST_ASSERT_EQUAL(-1, parseHhMm("24:00"));
    TEST_ASSERT_EQUAL(-1, parseHhMm("12:60"));
    TEST_ASSERT_EQUAL(-1, parseHhMm("12:00x"));
    TEST_ASSERT_EQUAL(-1, parseHhMm(nullptr));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_schedule_same_day_window);
    RUN_TEST(test_schedule_crosses_midnight);
    RUN_TEST(test_schedule_sunday_wraps_to_monday);
    RUN_TEST(test_schedule_disabled_day_tail_still_runs);
    RUN_TEST(test_schedule_start_equals_stop_is_24h);
    RUN_TEST(test_weekday_from_tm);
    RUN_TEST(test_pid_proportional_direction_and_clamp);
    RUN_TEST(test_pid_anti_windup);
    RUN_TEST(test_pid_integral_does_not_go_negative);
    RUN_TEST(test_fader_timing_and_reversal);
    RUN_TEST(test_fader_floor);
    RUN_TEST(test_kickstart);
    RUN_TEST(test_controller_full_cycle);
    RUN_TEST(test_controller_heating_direction);
    RUN_TEST(test_controller_auto_needs_time_sync);
    RUN_TEST(test_controller_sensor_fault_fallback);
    RUN_TEST(test_controller_sensor_fault_hold_details);
    RUN_TEST(test_controller_sensor_recovery_is_bumpless);
    RUN_TEST(test_controller_clock_fallback_runs_auto_as_on);
    RUN_TEST(test_controller_allow_stop_hysteresis);
    RUN_TEST(test_controller_resume_fades_out_when_off);
    RUN_TEST(test_controller_resume_fades_to_pid_target);
    RUN_TEST(test_tach_rpm_and_ppr);
    RUN_TEST(test_tach_micros_wrap);
    RUN_TEST(test_tach_stop_and_restart);
    RUN_TEST(test_tach_watch);
    RUN_TEST(test_health_priority_and_led);
    RUN_TEST(test_ping_scheduler);
    RUN_TEST(test_ring_overwrites_oldest);
    RUN_TEST(test_history_averager);
    RUN_TEST(test_settings_roundtrip);
    RUN_TEST(test_settings_partial_update_and_rejects);
    RUN_TEST(test_parse_hhmm);
    return UNITY_END();
}
