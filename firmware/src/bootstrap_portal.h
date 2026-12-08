#pragma once

#include <Arduino.h>
#include <cstddef>
#include <cstdint>

namespace bootstrap_portal {
    bool begin(const uint8_t* psk, size_t psk_len, const char* sas);
    void stop();
    void tick();
    bool active();
}
