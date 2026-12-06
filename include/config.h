#pragma once

// ---- Pins (Waveshare ESP32-C6-Zero) ----
// Header GPIOs: 0-5, 14, 15, 16 (TX), 17 (RX), 18-22.
// Avoid 4, 5, 15 (strapping/JTAG, sampled at reset) and 16/17 (boot log on TX)
// for anything that matters at boot. 8 = onboard RGB LED, 9 = BOOT button,
// 12/13 = USB: not on the header anyway.
#define PIN_DS18B20 0      // 1-wire data, 4.7k pull-up to 3.3V
#define PIN_FAN_PWM 20     // 4-pin: to the open-collector driver for fan pin 4 (PWM)
                           // 2/3-pin: to the MOSFET that switches the fans' supply
#define PIN_FAN_TACH 19    // from fan pin 3 (tach), pull-up to 3.3V. Optional
#define PIN_FAN_SWITCH 18  // 4-pin: drives the transistor that switches the high-side
                           // P-MOSFET. Held off with 2/3-pin fans (fanType setting)

// 1 if the switch GPIO goes HIGH to turn the fan supply on.
#define FAN_SWITCH_ACTIVE_HIGH 1
// PWM inversion (for the open-collector driver) is a setting: pwmInvert.

// Status LED: the C6-Zero's onboard addressable RGB LED. It takes its data in RGB
// order, unlike the usual WS2812 (GRB). On another board, if the boot self-test
// goes green, red, blue instead of red, green, blue, use LED_COLOR_ORDER_GRB.
#define PIN_STATUS_LED 8
#define STATUS_LED_ORDER LED_COLOR_ORDER_RGB

// ---- Fan PWM ----
// Intel 4-pin fan spec: 21-28 kHz. Most 2/3-pin fans also run fine with their
// supply chopped at 25 kHz (silent, but their tach reads garbage while PWMed).
// If one misbehaves, try a low frequency like 30-100 Hz instead (may tick).
#define FAN_PWM_FREQ_HZ 25000
#define FAN_PWM_BITS 10

// ---- Tach ----
#define TACH_MIN_INTERVAL_US 1000  // ignore tach edges closer than this (noise)

// ---- Test mode ----
// The test page renews its lease every second. When renewals stop (page
// closed, laptop asleep, WiFi gone) the firmware returns to automatic control
// this long after the last one.
#define TEST_LEASE_MS 5000

// ---- Degraded operation ----
// If the clock still isn't set this long after boot (no WiFi or no NTP),
// Scheduled mode regulates as if On until it is.
#define TIME_WAIT_SEC 120
// Fan failure: once a tach signal has been seen, no pulses for FAN_FAIL_SEC
// while the fan should run (FAN_FAIL_GRACE_SEC after it started) is a failure.
#define FAN_FAIL_SEC 10
#define FAN_FAIL_GRACE_SEC 10

// ---- Monitoring pings ----
#define PING_MIN_GAP_SEC 60     // at least this long between automatic pings (and the retry delay)
#define PING_TIMEOUT_MS 10000

// ---- Timing ----
#define CONTROL_TICK_MS 100         // controller/fader update period
#define SENSOR_PERIOD_MS 2000       // DS18B20 sample period
#define SENSOR_CONVERSION_MS 800    // 12-bit conversion takes up to 750 ms
#define HISTORY_INTERVAL_SEC 60     // one averaged history sample per minute
#define HISTORY_SAMPLES (24 * 60)   // 24 h at 1/min

// ---- Network ----
#define HOSTNAME "fanboy"  // http://fanboy.local, OTA target
#define NTP_SERVER_1 "pool.ntp.org"
#define NTP_SERVER_2 "time.google.com"
