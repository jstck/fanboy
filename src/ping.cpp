// Monitoring pings (healthchecks.io style): a POST to the configured URL every
// interval, at once when health changes, and URL + "/fail" while unhealthy.
// Runs in its own task, so a slow server never stalls WiFi, OTA or the web UI.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_system.h>

#include <atomic>
#include <string>

#include "app.h"
#include "ping.h"

using namespace fancore;

namespace {

std::atomic<bool> requested{false};

const char* resetReason() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "power on";
        case ESP_RST_SW: return "software restart";
        case ESP_RST_PANIC: return "crash (panic)";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT: return "watchdog";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_DEEPSLEEP: return "deep sleep";
        case ESP_RST_EXT: return "external reset";
        default: return "other";
    }
}

// Short plain-text summary; healthchecks.io shows it with each ping.
std::string summary(const app::Status& st, const Settings& cfg, bool boot) {
    char buf[384];
    std::string out;
    if (st.problems.bits == 0) {
        out = "OK";
    } else {
        out = "Problems:";
        for (int i = kConditionCount - 1; i > 0; i--)
            if (st.problems.has((Condition)i)) (out += ' ') += conditionName((Condition)i);
    }
    if (st.holding) out += " (holding the last duty)";
    if (st.clockFallback) out += " (running as On: no clock)";
    out += '\n';
    if (st.haveTemp && !st.sensorFault) snprintf(buf, sizeof buf, "temp %.2f C", st.temp);
    else snprintf(buf, sizeof buf, "temp -");
    out += buf;
    snprintf(buf, sizeof buf, ", setpoint %.1f C (%s), duty %.0f %%%s, %.0f rpm\nstate %s, mode %s\n", cfg.setpoint,
             directionName(cfg.direction), st.duty, st.fanOn ? "" : " (off)", st.rpm, stateName(st.state),
             modeName(cfg.mode));
    out += buf;
    const uint32_t up = st.uptimeSec;
    snprintf(buf, sizeof buf, "uptime %ud %uh %um, WiFi %s %d dBm, free heap %u\n", (unsigned)(up / 86400),
             (unsigned)(up % 86400 / 3600), (unsigned)(up % 3600 / 60), WiFi.SSID().c_str(), (int)WiFi.RSSI(),
             (unsigned)ESP.getFreeHeap());
    out += buf;
    if (boot) {
        out += "booted: ";
        out += resetReason();
        out += '\n';
    }
    return out;
}

// POSTs body to url. HTTPS is verified against ESP-IDF's CA bundle.
bool post(const std::string& url, const std::string& body, std::string& err) {
    esp_http_client_config_t cfg = {};
    cfg.url = url.c_str();
    cfg.method = HTTP_METHOD_POST;
    cfg.timeout_ms = PING_TIMEOUT_MS;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.user_agent = "fanboy";
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        err = "bad URL";
        return false;
    }
    esp_http_client_set_header(c, "Content-Type", "text/plain");
    esp_http_client_set_post_field(c, body.data(), (int)body.size());
    const esp_err_t e = esp_http_client_perform(c);
    const int status = esp_http_client_get_status_code(c);
    esp_http_client_cleanup(c);
    if (e != ESP_OK) {
        err = esp_err_to_name(e);
        return false;
    }
    if (status < 200 || status >= 300) {
        err = "HTTP " + std::to_string(status);
        return false;
    }
    err.clear();
    return true;
}

void pingTask(void*) {
    PingScheduler sched;
    sched.minGapSec = PING_MIN_GAP_SEC;
    std::string lastUrl;
    bool boot = true;  // the first successful ping also reports the reset reason

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        app::Status st;
        Settings cfg;
        {
            app::Guard g;
            st = app::status;
            cfg = app::settings;
            app::ping.enabled = !cfg.pingUrl.empty();
        }
        if (cfg.pingUrl != lastUrl) {  // new URL: start over (ping it soon)
            sched = PingScheduler();
            sched.minGapSec = PING_MIN_GAP_SEC;
            lastUrl = cfg.pingUrl;
        }
        if (requested.exchange(false)) sched.request();

        const uint32_t now = app::uptimeSec();
        const bool healthy = !st.problems.unhealthy();
        if (!sched.due(now, !cfg.pingUrl.empty(), app::wifiUp, healthy, (uint32_t)cfg.pingIntervalMin * 60)) continue;

        std::string url = cfg.pingUrl;
        while (!url.empty() && url.back() == '/') url.pop_back();
        if (!healthy) url += "/fail";
        std::string err;
        const bool ok = post(url, summary(st, cfg, boot), err);
        sched.result(now, ok, healthy);
        if (ok) boot = false;
        Serial.printf("ping: %s %s\n", healthy ? "ok" : "fail", ok ? "sent" : err.c_str());

        app::Guard g;
        app::PingInfo& p = app::ping;
        p.attempted = true;
        p.lastOk = ok;
        p.lastFail = !healthy;
        p.lastAttemptSec = now;
        if (ok) p.lastOkSec = now;
        strlcpy(p.error, err.c_str(), sizeof p.error);
    }
}

}  // namespace

namespace app {

void startPingTask() {
    // TLS needs a fair bit of stack. Low priority: it's never urgent.
    xTaskCreate(pingTask, "ping", 8192, nullptr, 1, nullptr);
}

void requestPing() { requested = true; }

}  // namespace app
