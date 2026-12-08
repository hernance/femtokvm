#include "status_led.h"

namespace status_led {

int resolve_gpio(int config_gpio, int compile_default) {
    if (config_gpio >= 0) return config_gpio;
    return compile_default;   // -1 stays -1 (disabled)
}

LedColor outcome_color(RunOutcome o) {
    switch (o) {
        case RunOutcome::OK:        return LedColor{0, 255, 0};     // green
        case RunOutcome::UNCERTAIN: return LedColor{255, 128, 0};   // amber
        case RunOutcome::FAILED:    return LedColor{255, 0, 0};     // red
        case RunOutcome::NONE:
        default:                    return LedColor{0, 0, 255};     // blue
    }
}

LedColor scale(LedColor c, uint8_t brightness) {
    return LedColor{
        (uint8_t)((c.r * brightness) / 255),
        (uint8_t)((c.g * brightness) / 255),
        (uint8_t)((c.b * brightness) / 255),
    };
}

bool morse_f_on(uint32_t t) {
    // . . - .  -> ON windows: [0,120) [240,360) [480,840) [960,1080)
    if (t < DOT_MS) return true;                                  // dot 1
    uint32_t a = DOT_MS + GAP_MS;                                 // 240
    if (t >= a && t < a + DOT_MS) return true;                    // dot 2
    uint32_t b = a + DOT_MS + GAP_MS;                             // 480
    if (t >= b && t < b + DASH_MS) return true;                   // dash
    uint32_t c = b + DASH_MS + GAP_MS;                            // 960
    if (t >= c && t < c + DOT_MS) return true;                    // dot 4
    return false;
}

uint32_t morse_f_duration_ms() {
    return DOT_MS + GAP_MS + DOT_MS + GAP_MS + DASH_MS + GAP_MS + DOT_MS; // 1080
}

bool heartbeat_on(uint32_t t) {
    if (t < HEARTBEAT_BLINK_MS) return true;                              // blink 1
    uint32_t b2 = HEARTBEAT_BLINK_MS + HEARTBEAT_BLINK_GAP_MS;            // 200
    if (t >= b2 && t < b2 + HEARTBEAT_BLINK_MS) return true;             // blink 2
    return false;
}

}  // namespace status_led
