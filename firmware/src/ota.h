#pragma once
#include <cstdint>
#include "config_parse.h"

// Pull-based, HMAC-authenticated, physically-armed, rollback-safe OTA. Outbound
// only — NO listening socket of any kind (the invariant that got ArduinoOTA
// dropped from v0.1). Security decisions live in femto_core/ota_manifest.* and are
// unit-tested natively; this file is the thin device-side HTTP + flash glue.
//
namespace ota {
    enum class OtaLedState : uint8_t {
        IDLE,            // no OTA activity
        DOWNLOADING,     // writing new image to inactive partition
        PENDING_VERIFY,  // we are the new candidate; health check in progress
        ACCEPTED,        // health contract satisfied; rollback cancelled
        FAILED,          // verify/write error; old image still active
        ROLLBACK         // bootloader rolled back to us; previous candidate rejected
    };

    // Store the config and, if an ARM gpio is set, configure it to read DISARMED
    // when floating (INPUT_PULLDOWN for active-high, INPUT_PULLUP for active-low).
    // No-op if OTA is disabled in config.
    void begin(const Config& cfg);

    // Called from the supervisor's IDLE state. Performs at most one manifest check
    // per ota_check_interval_ms (rollover-safe). On an available, authentic, fresh,
    // newer, ARMED update it downloads + verifies + commits + reboots.
    //
    // B-3 preemption: this runs on the supervisor thread, so it must yield fast when
    // a USB enum arrives (the F1 window). should_abort() is polled before every GET
    // and inside every read loop, so the bulk transfer aborts within a couple ms.
    // The TCP/TLS connect + response-header wait inside http.GET() are NOT pollable;
    // they are instead BOUNDED by short timeouts (~HTTP_CONNECT_MS + HTTP_TIMEOUT_MS
    // worst case, and effectively instant against the LAN-local OTA server). That
    // residual opaque window is the one thing bench Step 7 must confirm acceptable.
    // No-op if OTA disabled, !wifi_connected, or should_abort() is already true.
    void maybe_check(uint32_t now_ms, bool wifi_connected, bool (*should_abort)());

    // SF-7: cancel the bootloader's pending rollback once the running image has
    // proven healthy. Returns true if the running image is now in a validated state
    // (either just marked valid, or already valid / not a rollback partition).
    // Returns false only if the partition state could not be read or the mark did
    // not take — the caller must then NOT treat the image as proven.
    bool mark_running_image_valid();

    OtaLedState led_state();
    void        set_led_state(OtaLedState s);
}
