#pragma once
#include <cstdint>

struct Config {
    char     wifi_ssid[33];
    char     wifi_pass[64];
    char     syslog_host[40];   // IP or hostname; empty => telemetry off
    uint16_t syslog_port;
    bool     syslog_enabled;    // derived: strlen(syslog_host) > 0
    uint32_t liveness_interval_ms; // periodic liveness-beat cadence; 0 => off (needs syslog_enabled)
    char     device_label[32];
    char     bios_version[32];
    bool     f1_enabled;          // explicit opt-in; false prevents all HID injection
    uint32_t f1_window_start_ms;
    uint32_t f1_window_end_ms;
    uint32_t f1_interkey_ms;
    uint32_t settle_ms;
    uint32_t enum_timeout_ms;
    uint32_t f1_window2_start_ms; // second F1 burst start; 0 => disabled
    uint32_t f1_window2_end_ms;   // second F1 burst end;   0 => disabled
    uint32_t f1_window2_interkey_ms; // rate for window 2 (ms between F1s)
    // --- OTA (pull-based firmware update; all optional, OTA off unless configured) ---
    char     ota_url[192];          // manifest URL; empty => OTA off
    char     ota_hmac_key[65];      // per-device secret; < OTA_MIN_KEY_LEN => OTA off (fail-closed)
    uint32_t ota_check_interval_ms; // how often to check while IDLE (0 => OTA off)
    int32_t  arm_gpio;              // GPIO that must read armed to APPLY; -1 => gate disabled (never flashes)
    bool     ota_arm_active_high;   // logic level meaning "armed"
    bool     ota_allow_http;        // if false, only https:// URLs accepted
    bool     ota_enabled;           // derived: url set AND key >= OTA_MIN_KEY_LEN AND interval > 0
    int      status_led_gpio;       // -1 => use compile-time board default
    bool     status_led_probe;      // boot-time candidate-pin sweep
    uint8_t  status_led_brightness; // 0..255
    char     wol_target_mac[18];
    char     wol_broadcast_ip[16];
    uint16_t wol_port;
    uint8_t  wol_retries;
    uint16_t wol_interval_ms;
    bool     wol_enabled;
};

// Parse JSON config text. Returns false on malformed JSON or missing required keys:
// wifi_ssid always, plus a non-zero f1_window_end_ms only when f1_enabled is true
// (with f1_enabled false or absent the key is optional and defaults to 8000).
// On false, `out` is left zeroed.
bool config_parse(const char* json, Config& out);
