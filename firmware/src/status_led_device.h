#pragma once
#include <cstdint>
#include "status_led.h"
#include "feature_config.h"
#if FEMTOK_CAP_OTA
#include "ota.h"
#endif

// Device-only WS2812 driver. Non-blocking: begin() once, tick() every loop.
namespace status_led_device {
    // gpio < 0 => fully disabled (every call is a no-op).
    void begin(int gpio, uint8_t brightness, bool probe, RunOutcome initial);
    void set_outcome(RunOutcome o);   // update heartbeat color after a run
    void tick();                      // advance boot/probe/heartbeat animation
#if FEMTOK_CAP_OTA
    void set_ota_state(ota::OtaLedState s);
#endif
}
