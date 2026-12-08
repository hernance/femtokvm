#pragma once
#include <cstdint>
#include <cstddef>

enum class EvType : uint8_t {
    ENUM, RADIO_QUIESCE, KEY_F1, LED_CHANGE, WINDOW_END, SETTLE_END, NO_ENUM,
    KEY_SENT, REPORT_EVENT, TIMEOUT
};
enum class Led : uint8_t { NONE, NUMLOCK, CAPSLOCK, SCROLLLOCK };

struct Event {
    uint32_t t_ms;
    EvType   ev;
    Led      led;
    bool     led_state;
};

struct LedState { bool numlock; bool capslock; bool scrolllock; };

struct RunReport {
    // metadata (set by rr_set_meta)
    const char* device_label;
    const char* fw_version;
    const char* bios_version;
    const char* reset_reason;
    uint32_t    device_boot_id;
    uint32_t    device_uptime_at_enum_ms;
    uint32_t    run_id;
    bool        f1_enabled;
    // event buffer (caller-owned storage)
    Event*  events;
    size_t  cap;
    size_t  count;
    bool    truncated;
    // confirmation fields
    LedState led_final;
    int32_t  wifi_rssi_dbm;
    uint32_t wifi_disconnects;
};

// Initialize with caller-provided event storage. Clears counts and metadata.
void rr_init(RunReport& rr, Event* storage, size_t cap);

// Append one event in order. Returns false (and sets rr.truncated) if full.
bool rr_add(RunReport& rr, const Event& e);

void rr_set_meta(RunReport& rr, const char* device_label, const char* fw_version,
                 const char* bios_version, const char* reset_reason,
                 uint32_t device_boot_id, uint32_t device_uptime_at_enum_ms,
                 uint32_t run_id, bool f1_enabled);

// Serialize to JSON. Returns bytes written (excluding NUL), or 0 if `out` too small.
size_t rr_serialize_json(const RunReport& rr, char* out, size_t out_cap);
