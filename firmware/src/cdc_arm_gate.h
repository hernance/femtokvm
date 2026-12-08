#pragma once

#include <Arduino.h>
#include <cstdint>

namespace cdc_arm_gate {
    void begin(uint16_t port, const char* psk_hex, uint32_t arm_window_ms);
    void on_line_state(bool dtr);
    void tick(Stream& cdc);
    bool armed();
    bool dtr();
    const char* sas();
    const char* bootstrap_url();
}
