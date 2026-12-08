#pragma once
#include <cstdint>

namespace net {
    void begin(const char* ssid, const char* pass);  // start station, async connect
    bool connected();
    int32_t  rssi();
    uint32_t disconnect_count();
    const char* status_name();

    void quiesce();   // stop the radio (called before first F1)
    void resume();    // restart + reconnect (called in FLUSH)

    // Fire-and-forget RFC5424-ish syslog datagram. No-op if !enabled or !connected.
    bool syslog_send(const char* host, uint16_t port, bool enabled, const char* msg);
    bool wol_send(const char* mac, const char* broadcast_ip, uint16_t port);
}
