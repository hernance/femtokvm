#pragma once
#include <cstdint>
#include "config_parse.h"

namespace persist {
    void begin();                       // mount NVS + LittleFS
    uint32_t next_boot_id();            // ++ and persist, per power-on (call once at BOOT)
    uint32_t next_run_id();             // ++ and persist, per enum
    const char* reset_reason();         // esp_reset_reason() as a stable string

    bool load_config(Config& out);      // read /config.json from LittleFS, parse
    void append_durable(const char* json_line);  // append-only run-report log, capped
    bool append_durable_selftest();              // write a test line; returns false if LittleFS write fails

    // OTA replay floor (B-1): highest manifest seq ever HMAC-verified. A manifest
    // with seq < this is a replay and is rejected. Persisted in NVS like boot_id.
    uint32_t ota_seen_seq();
    bool     set_ota_seen_seq(uint32_t seq);   // false if the NVS write did not persist

    // OTA rollback tracking: pending_seq is written before restart, checked on next boot.
    uint32_t ota_pending_seq();
    bool     set_ota_pending_seq(uint32_t seq);
    uint32_t ota_quarantine_seq();
    bool     set_ota_quarantine_seq(uint32_t seq);

    void     set_last_outcome(uint8_t outcome);  // store RunOutcome (0..3)
    uint8_t  get_last_outcome();                 // 0 (NONE) if never set
}
