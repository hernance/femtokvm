#include "feature_config.h"
#include "status_led_device.h"
#include <Arduino.h>

namespace {
    int       g_gpio = -1;
    uint8_t   g_brightness = status_led::DEFAULT_BRIGHTNESS;
    bool      g_probe = false;
    RunOutcome g_outcome = RunOutcome::NONE;

    enum class Phase { SELFTEST, MORSE, HEARTBEAT, PROBE };
    Phase     g_phase = Phase::SELFTEST;
    uint32_t  g_phase_start = 0;

#if FEMTOK_CAP_OTA
    ota::OtaLedState g_ota_state = ota::OtaLedState::IDLE;
#endif

    const int  PROBE_PINS[] = {21, 38, 48, 18};
    const int  PROBE_N = 4;
    int        g_probe_idx = 0;

    void put(LedColor c) {
        if (g_gpio < 0) return;
        neopixelWrite(g_gpio, c.r, c.g, c.b);
    }
    void off() { put(LedColor{0, 0, 0}); }
    LedColor dim(LedColor base) { return status_led::scale(base, g_brightness); }
}

void status_led_device::begin(int gpio, uint8_t brightness, bool probe, RunOutcome initial) {
    g_gpio = gpio;
    g_brightness = brightness;
    g_probe = probe;
    g_outcome = initial;
    g_phase = probe ? Phase::PROBE : Phase::SELFTEST;
    g_phase_start = millis();
    if (g_gpio < 0) return;   // disabled: nothing else happens
}

void status_led_device::set_outcome(RunOutcome o) { g_outcome = o; }

#if FEMTOK_CAP_OTA
void status_led_device::set_ota_state(ota::OtaLedState s) { g_ota_state = s; }
#endif

void status_led_device::tick() {
    if (g_gpio < 0 && g_phase != Phase::PROBE) return;   // disabled, UNLESS probing (probe must run when no pin is known)
    uint32_t now = millis();
    uint32_t el = now - g_phase_start;

#if FEMTOK_CAP_OTA
    if (g_ota_state != ota::OtaLedState::IDLE && g_phase == Phase::HEARTBEAT) {
        switch (g_ota_state) {
            case ota::OtaLedState::DOWNLOADING: {
                bool on = (now % 200) < 100;
                put(on ? dim(LedColor{0, 255, 255}) : LedColor{0, 0, 0});
                return;
            }
            case ota::OtaLedState::PENDING_VERIFY: {
                bool cyan = (now % 1000) < 500;
                put(dim(cyan ? LedColor{0, 255, 255} : LedColor{0, 0, 255}));
                return;
            }
            case ota::OtaLedState::ACCEPTED: {
                static uint32_t s_accepted_start = 0;
                if (s_accepted_start == 0) s_accepted_start = now;
                if (now - s_accepted_start < 1000) {
                    put(dim(LedColor{0, 255, 0}));
                } else {
                    s_accepted_start = 0;
                    g_ota_state = ota::OtaLedState::IDLE;
                }
                return;
            }
            case ota::OtaLedState::FAILED: {
                uint32_t cycle = now % 1300;
                bool on = (cycle < 100) || (cycle >= 200 && cycle < 300) || (cycle >= 400 && cycle < 500);
                put(on ? dim(LedColor{255, 0, 0}) : LedColor{0, 0, 0});
                return;
            }
            case ota::OtaLedState::ROLLBACK: {
                bool red = (now % 500) < 250;
                put(dim(red ? LedColor{255, 0, 0} : LedColor{0, 0, 255}));
                return;
            }
            default: break;
        }
    }
#endif

    switch (g_phase) {
        case Phase::PROBE: {
            // 3 white blinks on the current candidate pin, then 2s gap, then next pin.
            int pin = PROBE_PINS[g_probe_idx];
            uint32_t cycle = el % 2600;            // 3*(80+120)=600 active + 2000 gap
            bool on = (cycle < 600) && ((cycle % 200) < 80);
            neopixelWrite(pin, on ? 40 : 0, on ? 40 : 0, on ? 40 : 0);
            if (el >= 2600) { g_probe_idx = (g_probe_idx + 1) % PROBE_N; g_phase_start = now; }
            break;
        }
        case Phase::SELFTEST: {
            if (el < 300)       put(dim(LedColor{255, 0, 0}));
            else if (el < 600)  put(dim(LedColor{0, 255, 0}));
            else if (el < 900)  put(dim(LedColor{0, 0, 255}));
            else { g_phase = Phase::MORSE; g_phase_start = now; }
            break;
        }
        case Phase::MORSE: {
            if (el < status_led::morse_f_duration_ms()) {
                put(status_led::morse_f_on(el) ? dim(LedColor{255, 255, 255})
                                               : LedColor{0, 0, 0});
            } else { g_phase = Phase::HEARTBEAT; g_phase_start = now; }
            break;
        }
        case Phase::HEARTBEAT: {
            uint32_t p = el % status_led::HEARTBEAT_PERIOD_MS;
            put(status_led::heartbeat_on(p) ? dim(status_led::outcome_color(g_outcome))
                                            : LedColor{0, 0, 0});
            break;
        }
    }
}
