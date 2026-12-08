#include "liveness.h"
#include <ArduinoJson.h>

static const char* outcome_name(uint8_t oc) {
    switch (oc) {
        case 1:  return "OK";
        case 2:  return "UNCERTAIN";
        case 3:  return "FAILED";
        default: return "NONE";   // 0 or unknown
    }
}

size_t liveness_serialize_json(const LivenessBeat& b, char* out, size_t out_cap) {
    JsonDocument doc;
    doc["schema"]        = "femtokvm.liveness/0.1";
    doc["device_label"]  = b.device_label;
    doc["build_id"]      = b.build_id;
    doc["reset_reason"]  = b.reset_reason;
    doc["boot_id"]       = b.boot_id;
    doc["uptime_ms"]     = b.uptime_ms;
    doc["last_outcome"]  = outcome_name(b.last_outcome);
    doc["wifi_rssi_dbm"] = b.wifi_rssi_dbm;

    size_t n = serializeJson(doc, out, out_cap);
    // serializeJson writes as many bytes as fit and returns the count; if it reached
    // the buffer end there was no room for the NUL terminator => overflow (mirror run_report.cpp).
    if (n >= out_cap) return 0;
    return n;
}
