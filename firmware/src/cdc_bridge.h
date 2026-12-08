#pragma once

#include <Arduino.h>
#include <cstddef>
#include <cstdint>

namespace cdc_bridge {
    bool begin(Stream& cdc, uint16_t port, const uint8_t* psk, size_t psk_len,
               const char* identity, const char* sas);
    void stop();
    bool listening();
    bool connected();
    bool session_complete();
    uint32_t connect_count();
    uint32_t disconnect_count();
    uint32_t cdc_rx_bytes();
    uint32_t tcp_tx_bytes();
    uint32_t tcp_rx_bytes();
    uint32_t cdc_tx_bytes();
}
