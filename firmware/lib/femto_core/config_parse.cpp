#include "config_parse.h"
#include "ota_manifest.h"   // OTA_MIN_KEY_LEN
#include <ArduinoJson.h>
#include <cstring>

static void copy_str(char* dst, size_t cap, const char* src) {
    if (!src) { dst[0] = '\0'; return; }
    std::strncpy(dst, src, cap - 1);
    dst[cap - 1] = '\0';
}

bool config_parse(const char* json, Config& out) {
    std::memset(&out, 0, sizeof(Config));
    JsonDocument doc;
    if (deserializeJson(doc, json)) return false;          // malformed
    if (!doc["wifi_ssid"].is<const char*>()) return false;      // required
    const char* ssid_raw = doc["wifi_ssid"];
    if (!ssid_raw || ssid_raw[0] == '\0') return false;          // empty SSID is unusable
    // f1_window_end_ms is required only when HID injection is armed. A WoL-only node has
    // f1_enabled false and must not be forced to carry a fake placeholder window.
    const bool f1_on = doc["f1_enabled"] | false;
    if (f1_on) {
        if (!doc["f1_window_end_ms"].is<uint32_t>()) return false;   // required
        if ((doc["f1_window_end_ms"] | 0u) == 0u) return false;      // zero-length window is never valid
    }

    copy_str(out.wifi_ssid,   sizeof(out.wifi_ssid),   doc["wifi_ssid"]   | "");
    copy_str(out.wifi_pass,   sizeof(out.wifi_pass),   doc["wifi_pass"]   | "");
    copy_str(out.syslog_host, sizeof(out.syslog_host), doc["syslog_host"] | "");
    copy_str(out.device_label,sizeof(out.device_label),doc["device_label"]| "");
    copy_str(out.bios_version,sizeof(out.bios_version),doc["bios_version"]| "unknown");

    out.syslog_port        = doc["syslog_port"]        | 514;
    out.f1_enabled         = doc["f1_enabled"]         | false;
    out.f1_window_start_ms = doc["f1_window_start_ms"] | 0;
    out.f1_window_end_ms   = doc["f1_window_end_ms"]   | 8000;
    out.f1_interkey_ms     = doc["f1_interkey_ms"]     | 200;
    out.settle_ms          = doc["settle_ms"]          | 3000;
    out.enum_timeout_ms    = doc["enum_timeout_ms"]    | 120000;
    out.f1_window2_start_ms    = doc["f1_window2_start_ms"]    | 0u;
    out.f1_window2_end_ms      = doc["f1_window2_end_ms"]      | 0u;
    out.f1_window2_interkey_ms = doc["f1_window2_interkey_ms"] | 1000u;
    out.syslog_enabled     = out.syslog_host[0] != '\0';
    out.liveness_interval_ms = doc["liveness_interval_ms"] | 0u;  // 0 => liveness-beat off
    out.status_led_gpio       = doc["status_led_gpio"]       | -1;
    out.status_led_probe      = doc["status_led_probe"]      | false;
    out.status_led_brightness = doc["status_led_brightness"] | 24;

    copy_str(out.wol_target_mac, sizeof(out.wol_target_mac), doc["wol_target_mac"] | "");
    copy_str(out.wol_broadcast_ip, sizeof(out.wol_broadcast_ip),
             doc["wol_broadcast_ip"] | "255.255.255.255");
    out.wol_port = doc["wol_port"] | 9;
    out.wol_retries = doc["wol_retries"] | 3;
    out.wol_interval_ms = doc["wol_interval_ms"] | 250;
    // Clamp the burst: handle_wake blocks the main loop with delay(interval) x retries,
    // and the task-WDT fires at 30 s, so unbounded values would reset the device.
    if (out.wol_retries < 1) out.wol_retries = 1;
    if (out.wol_retries > 10) out.wol_retries = 10;
    if (out.wol_interval_ms < 50) out.wol_interval_ms = 50;
    if (out.wol_interval_ms > 2000) out.wol_interval_ms = 2000;
    out.wol_enabled = std::strlen(out.wol_target_mac) == 17 &&
                      out.wol_retries > 0 && out.wol_port > 0;

    // OTA — all optional; absent keys leave OTA disabled (fail-closed).
    copy_str(out.ota_url,      sizeof(out.ota_url),      doc["ota_url"]      | "");
    copy_str(out.ota_hmac_key, sizeof(out.ota_hmac_key), doc["ota_hmac_key"] | "");
    out.ota_check_interval_ms = doc["ota_check_interval_ms"] | 21600000u;  // 6 h
    out.arm_gpio              = doc["arm_gpio"]              | -1;          // gate disabled
    out.ota_arm_active_high   = doc["ota_arm_active_high"]  | true;
    out.ota_allow_http        = doc["ota_allow_http"]       | true;
    // Derived enable: needs a URL, a key of adequate length, and a positive interval.
    out.ota_enabled = out.ota_url[0] != '\0'
                   && std::strlen(out.ota_hmac_key) >= OTA_MIN_KEY_LEN
                   && out.ota_check_interval_ms > 0;
    return true;
}
