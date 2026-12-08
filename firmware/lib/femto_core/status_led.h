#pragma once
#include <cstdint>

// Pure status-LED logic. No Arduino/hardware deps — compiles and unit-tests on
// the native env. The device-only writer (src/status_led_device.cpp) calls these.

enum class RunOutcome : uint8_t { NONE = 0, OK = 1, UNCERTAIN = 2, FAILED = 3 };

struct LedColor { uint8_t r; uint8_t g; uint8_t b; };

namespace status_led {
    // Timing units (milliseconds).
    static constexpr uint32_t DOT_MS = 120;
    static constexpr uint32_t DASH_MS = 360;
    static constexpr uint32_t GAP_MS = 120;            // intra-letter gap
    static constexpr uint32_t HEARTBEAT_PERIOD_MS = 8000;
    static constexpr uint32_t HEARTBEAT_BLINK_MS = 80;
    static constexpr uint32_t HEARTBEAT_BLINK_GAP_MS = 120;
    static constexpr uint8_t  DEFAULT_BRIGHTNESS = 24;

    // Explicit config override (>=0) wins; else the compile-time board default.
    // Returns -1 (disabled) when neither resolves.
    int resolve_gpio(int config_gpio, int compile_default);

    // Base color for the idle heartbeat from the last run outcome (full-scale).
    LedColor outcome_color(RunOutcome o);

    // Scale a base color linearly by brightness (0..255).
    LedColor scale(LedColor c, uint8_t brightness);

    // Morse "F" ( . . - . ): true while the LED should be ON at elapsed_ms.
    bool morse_f_on(uint32_t elapsed_ms);
    uint32_t morse_f_duration_ms();

    // Idle heartbeat ".." double-blink within one HEARTBEAT_PERIOD_MS window.
    bool heartbeat_on(uint32_t elapsed_in_period_ms);
}
