#pragma once
#include <cstdint>
#include <cstddef>

// Compact "I'm alive" payload pushed to the operator's own syslog. NOT telemetry:
// a subsystem reporting its own state to its owner. See the 2026-06-15 liveness design spec.
struct LivenessBeat {
    const char* device_label;
    const char* build_id;
    const char* reset_reason;
    uint32_t    boot_id;
    uint32_t    uptime_ms;
    uint8_t     last_outcome;   // RunOutcome: 0 NONE, 1 OK, 2 UNCERTAIN, 3 FAILED
    int32_t     wifi_rssi_dbm;
};

// Serialize to JSON. Returns bytes written (excluding NUL), or 0 if `out` is too small.
size_t liveness_serialize_json(const LivenessBeat& b, char* out, size_t out_cap);
