// Onboard RGB status LED (WS2812). Colours and priorities: fancore/health.h.
#include <Arduino.h>

#include "app.h"

namespace app {

static fancore::Rgb shown;
static bool written = false;

static void write(fancore::Rgb c) { rgbLedWriteOrdered(PIN_STATUS_LED, STATUS_LED_ORDER, c.r, c.g, c.b); }

void ledBegin(int brightnessPct) {
    // Self-test, also to check the colour order: red, green, blue.
    // Skipped when the LED is set to off.
    const fancore::Rgb seq[] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}};
    if (brightnessPct > 0) {
        for (const auto& c : seq) {
            write(fancore::scaleColor(c, brightnessPct));
            delay(300);
        }
    }
    write({});
    shown = {};
    written = true;
}

void ledShow(fancore::Rgb c) {
    if (written && c == shown) return;
    write(c);
    shown = c;
    written = true;
}

}  // namespace app
