#include "net.h"
#include "feature_config.h"
#include "diag.h"
#include <Arduino.h>
#include <cstring>        // strncpy — adaptation: plan omitted this include
#include <cstdio>
#if FEMTOK_CAP_WIFI
#include <WiFi.h>
#if FEMTOK_CAP_SYSLOG || FEMTOK_CAP_WOL
#include <WiFiUdp.h>
#endif

#if FEMTOK_CAP_SYSLOG
static WiFiUDP   g_udp;
#endif
#if FEMTOK_CAP_WOL
static WiFiUDP   g_wol_udp;
#endif
static uint32_t  g_disconnects = 0;
static volatile bool g_link_expected = false;
static char      g_ssid[33] = {0};
static char      g_pass[64] = {0};
#if FEMTOK_CAP_SYSLOG
static constexpr const char* SYSLOG_PREFIX = "<134>femtokvm: ";
static constexpr size_t WIFIUDP_TX_BUFFER_BYTES = 1460;
#endif

static const char* statusName(wl_status_t status) {
    switch (status) {
        case WL_NO_SHIELD: return "NO_SHIELD";
        case WL_IDLE_STATUS: return "IDLE";
        case WL_NO_SSID_AVAIL: return "NO_SSID";
        case WL_SCAN_COMPLETED: return "SCAN_DONE";
        case WL_CONNECTED: return "CONNECTED";
        case WL_CONNECT_FAILED: return "CONNECT_FAILED";
        case WL_CONNECTION_LOST: return "CONNECTION_LOST";
        case WL_DISCONNECTED: return "DISCONNECTED";
        default: return "UNKNOWN";
    }
}

// Adaptation: callback parameter is arduino_event_id_t, not WiFiEvent_t.
// WiFiEvent_t does not exist in this arduino-esp32 version; the SDK uses
// arduino_event_id_t throughout WiFiGeneric.h.
static void onWiFiEvent(arduino_event_id_t event, arduino_event_info_t info) {
    FEMTOK_DIAGF("[net] event=%s status=%s expected=%u disconnects=%u\n",
                 WiFi.eventName(event), statusName(WiFi.status()),
                 g_link_expected ? 1 : 0, (unsigned)g_disconnects);
    if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) {
        g_link_expected = true;              // associated; real drops now count
    } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
        if (g_link_expected) g_disconnects++;  // count only unexpected drops
        FEMTOK_DIAGF("[net] disconnected reason=%u counted=%u\n",
                     (unsigned)info.wifi_sta_disconnected.reason,
                     g_link_expected ? 1 : 0);
    } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
        FEMTOK_DIAGF("[net] got_ip ip=%s rssi=%ld\n",
                     WiFi.localIP().toString().c_str(), (long)WiFi.RSSI());
    } else if (event == ARDUINO_EVENT_WIFI_STA_LOST_IP) {
        FEMTOK_DIAGLN("[net] lost_ip");
    }
}

void net::begin(const char* ssid, const char* pass) {
    strncpy(g_ssid, ssid, sizeof(g_ssid) - 1);
    strncpy(g_pass, pass, sizeof(g_pass) - 1);
    WiFi.onEvent(onWiFiEvent);
    FEMTOK_DIAGF("[net] begin ssid=%s status=%s\n", g_ssid,
                 statusName(WiFi.status()));
    WiFi.mode(WIFI_STA);
    WiFi.begin(g_ssid, g_pass);   // async; supervisor does not block on it
    FEMTOK_DIAGF("[net] begin issued status=%s\n", statusName(WiFi.status()));
}

bool     net::connected()        { return WiFi.status() == WL_CONNECTED; }
int32_t  net::rssi()             { return connected() ? WiFi.RSSI() : 0; }
uint32_t net::disconnect_count() { return g_disconnects; }
const char* net::status_name()   { return statusName(WiFi.status()); }

void net::quiesce() {
    FEMTOK_DIAGF(
        "[net] quiesce start status=%s connected=%u ip=%s rssi=%ld\n",
        statusName(WiFi.status()), connected() ? 1 : 0,
        WiFi.localIP().toString().c_str(), (long)rssi());
    g_link_expected = false;   // our own disconnect must not count as instability
    WiFi.disconnect(true);   // disconnect + turn radio off
    WiFi.mode(WIFI_OFF);
    FEMTOK_DIAGF("[net] quiesce done status=%s mode=OFF\n",
                 statusName(WiFi.status()));
}

void net::resume() {
    FEMTOK_DIAGF("[net] resume start status=%s ssid=%s\n",
                 statusName(WiFi.status()), g_ssid);
    WiFi.mode(WIFI_STA);
    WiFi.begin(g_ssid, g_pass);
    FEMTOK_DIAGF("[net] resume issued status=%s\n", statusName(WiFi.status()));
}

bool net::syslog_send(const char* host, uint16_t port, bool enabled, const char* msg) {
#if !FEMTOK_CAP_SYSLOG
    (void)host;
    (void)port;
    (void)enabled;
    (void)msg;
    return false;
#else
    if (!enabled) {
        FEMTOK_DIAGLN("[net] syslog skipped: disabled");
        return false;
    }
    if (!connected()) {
        FEMTOK_DIAGF("[net] syslog skipped: !connected status=%s\n",
                     statusName(WiFi.status()));
        return false;
    }
    FEMTOK_DIAGF("[net] syslog send host=%s port=%u len=%u ip=%s rssi=%ld\n",
                 host, (unsigned)port, (unsigned)strlen(msg),
                 WiFi.localIP().toString().c_str(), (long)WiFi.RSSI());
    const size_t frame_len = strlen(SYSLOG_PREFIX) + strlen(msg);
    if (frame_len > WIFIUDP_TX_BUFFER_BYTES) {
        FEMTOK_DIAGF(
            "[net] syslog skipped: frame too large len=%u max=%u\n",
            (unsigned)frame_len, (unsigned)WIFIUDP_TX_BUFFER_BYTES);
        return false;
    }
    if (!g_udp.beginPacket(host, port)) {
        FEMTOK_DIAGLN("[net] syslog beginPacket failed");
        return false;
    }
    g_udp.print(SYSLOG_PREFIX);
    g_udp.print(msg);
    bool ok = g_udp.endPacket() == 1;         // fire-and-forget
    FEMTOK_DIAGF("[net] syslog endPacket ok=%u\n", ok ? 1 : 0);
    return ok;
#endif
}

bool net::wol_send(const char* mac, const char* broadcast_ip, uint16_t port) {
#if !FEMTOK_CAP_WOL
    (void)mac; (void)broadcast_ip; (void)port;
    return false;
#else
    if (!connected() || !mac || !broadcast_ip || port == 0) return false;
    unsigned values[6] = {};
    if (sscanf(mac, "%2x:%2x:%2x:%2x:%2x:%2x",
               &values[0], &values[1], &values[2], &values[3], &values[4], &values[5]) != 6)
        return false;
    int octets[4] = {};
    if (sscanf(broadcast_ip, "%d.%d.%d.%d",
               &octets[0], &octets[1], &octets[2], &octets[3]) != 4)
        return false;
    for (int i = 0; i < 4; ++i) if (octets[i] < 0 || octets[i] > 255) return false;

    uint8_t packet[102] = {};
    memset(packet, 0xff, 6);
    for (int repeat = 0; repeat < 16; ++repeat)
        for (int byte = 0; byte < 6; ++byte)
            packet[6 + repeat * 6 + byte] = (uint8_t)values[byte];
    IPAddress destination((uint8_t)octets[0], (uint8_t)octets[1],
                          (uint8_t)octets[2], (uint8_t)octets[3]);
    if (!g_wol_udp.beginPacket(destination, port)) return false;
    g_wol_udp.write(packet, sizeof(packet));
    return g_wol_udp.endPacket() == 1;
#endif
}

#else

void net::begin(const char*, const char*) {}
bool net::connected() { return false; }
int32_t net::rssi() { return 0; }
uint32_t net::disconnect_count() { return 0; }
const char* net::status_name() { return "DISABLED"; }
void net::quiesce() {}
void net::resume() {}
bool net::syslog_send(const char*, uint16_t, bool, const char*) { return false; }
bool net::wol_send(const char*, const char*, uint16_t) { return false; }

#endif
