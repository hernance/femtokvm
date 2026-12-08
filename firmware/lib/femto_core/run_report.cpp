#include "run_report.h"
#include <cstring>
#include <ArduinoJson.h>

void rr_init(RunReport& rr, Event* storage, size_t cap) {
    std::memset(&rr, 0, sizeof(RunReport));
    rr.events = storage;
    rr.cap = cap;
}

bool rr_add(RunReport& rr, const Event& e) {
    if (rr.count >= rr.cap) { rr.truncated = true; return false; }
    rr.events[rr.count++] = e;
    return true;
}

void rr_set_meta(RunReport& rr, const char* device_label, const char* fw_version,
                 const char* bios_version, const char* reset_reason,
                 uint32_t device_boot_id, uint32_t device_uptime_at_enum_ms,
                 uint32_t run_id, bool f1_enabled) {
    rr.device_label = device_label;
    rr.fw_version = fw_version;
    rr.bios_version = bios_version;
    rr.reset_reason = reset_reason;
    rr.device_boot_id = device_boot_id;
    rr.device_uptime_at_enum_ms = device_uptime_at_enum_ms;
    rr.run_id = run_id;
    rr.f1_enabled = f1_enabled;
}

static const char* ev_name(EvType e) {
    switch (e) {
        case EvType::ENUM:          return "ENUM";
        case EvType::RADIO_QUIESCE: return "RADIO_QUIESCE";
        case EvType::KEY_F1:        return "KEY_F1";
        case EvType::LED_CHANGE:    return "LED_CHANGE";
        case EvType::WINDOW_END:    return "WINDOW_END";
        case EvType::SETTLE_END:    return "SETTLE_END";
        case EvType::NO_ENUM:       return "NO_ENUM";
        case EvType::KEY_SENT:      return "KEY_SENT";
        case EvType::REPORT_EVENT:  return "REPORT_EVENT";
        case EvType::TIMEOUT:       return "TIMEOUT";
    }
    return "?";
}

static const char* led_name(Led l) {
    switch (l) {
        case Led::NUMLOCK:    return "NUMLOCK";
        case Led::CAPSLOCK:   return "CAPSLOCK";
        case Led::SCROLLLOCK: return "SCROLLLOCK";
        case Led::NONE:       return "NONE";
    }
    return "?";
}

size_t rr_serialize_json(const RunReport& rr, char* out, size_t out_cap) {
    JsonDocument doc;
    doc["schema"]       = "femtokvm.run-report/0.2";
    doc["device_label"] = rr.device_label;
    doc["fw_version"]   = rr.fw_version;
    doc["mode"]         = "discovery";
    doc["bios_version"] = rr.bios_version;
    doc["reset_reason"] = rr.reset_reason;
    doc["f1_enabled"]   = rr.f1_enabled;
    doc["device_boot_id"]           = rr.device_boot_id;
    doc["device_uptime_at_enum_ms"] = rr.device_uptime_at_enum_ms;
    doc["run_id"]       = rr.run_id;
    if (rr.truncated) doc["truncated"] = true;

    JsonArray events = doc["events"].to<JsonArray>();
    for (size_t i = 0; i < rr.count; ++i) {
        const Event& e = rr.events[i];
        JsonArray o = events.add<JsonArray>();
        o.add(e.t_ms);
        o.add(ev_name(e.ev));
        if (e.ev == EvType::LED_CHANGE) {
            o.add(led_name(e.led));
            o.add(e.led_state ? "ON" : "OFF");
        }
    }

    JsonObject led = doc["led_final"].to<JsonObject>();
    led["numlock"]    = rr.led_final.numlock;
    led["capslock"]   = rr.led_final.capslock;
    led["scrolllock"] = rr.led_final.scrolllock;

    JsonObject wifi = doc["wifi"].to<JsonObject>();
    wifi["rssi_dbm"]    = rr.wifi_rssi_dbm;
    wifi["disconnects"] = rr.wifi_disconnects;

    doc["boot_succeeded"] = nullptr; // firmware never decides success

    size_t n = serializeJson(doc, out, out_cap);
    // serializeJson writes as many bytes as fit and returns the count; if it
    // reached the buffer end there was no room for the NUL terminator => overflow.
    if (n >= out_cap) return 0;
    return n;
}
