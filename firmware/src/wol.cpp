#include "wol.h"
#include "feature_config.h"

#if FEMTOK_CAP_WOL
#include "net.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <cstring>

static WebServer g_server(80);
static Config g_config{};
static bool g_ready = false;
static uint32_t g_last_request = 0;
static uint32_t g_request_count = 0;
static bool authorized() {
    // The VPN/management LAN is the authentication boundary. No credential is stored
    // on the device, per project policy; never port-forward this endpoint to the Internet.
    return g_config.wol_enabled;
}

static void send_json(int status, const char* body) {
    g_server.send(status, "application/json", body);
}

static void handle_health() {
    char body[256];
    snprintf(body, sizeof(body),
             "{\"service\":\"femtokvm-wol\",\"ready\":%s,\"wifi\":%s,\"ip\":\"%s\",\"requests\":%lu}",
             g_ready ? "true" : "false", net::connected() ? "true" : "false",
             WiFi.localIP().toString().c_str(), (unsigned long)g_request_count);
    send_json(g_ready ? 200 : 503, body);
}

static void handle_wake() {
    if (!authorized()) {
        send_json(401, "{\"error\":\"unauthorized\"}");
        return;
    }
    if (g_server.method() != HTTP_POST) {
        send_json(405, "{\"error\":\"method_not_allowed\"}");
        return;
    }
    if (!net::connected()) {
        send_json(503, "{\"error\":\"wifi_not_connected\"}");
        return;
    }
    uint32_t now = millis();
    // g_request_count > 0 guard: with g_last_request still 0, a first request made in the
    // first 5 s of uptime would otherwise be rate-limited spuriously.
    if (g_request_count > 0 && now - g_last_request < 5000) {
        send_json(429, "{\"error\":\"rate_limited\"}");
        return;
    }
    g_last_request = now;
    ++g_request_count;
    uint8_t sent = 0;
    for (uint8_t i = 0; i < g_config.wol_retries; ++i) {
        if (net::wol_send(g_config.wol_target_mac, g_config.wol_broadcast_ip,
                          g_config.wol_port)) ++sent;
        if (i + 1 < g_config.wol_retries) delay(g_config.wol_interval_ms);
    }
    char body[256];
    snprintf(body, sizeof(body),
             "{\"service\":\"femtokvm-wol\",\"accepted\":true,\"packets_sent\":%u,\"retries\":%u,\"target_mac\":\"%s\"}",
             (unsigned)sent, (unsigned)g_config.wol_retries, g_config.wol_target_mac);
    send_json(sent > 0 ? 202 : 502, body);
}

void wol::begin(const Config& config) {
    g_config = config;
    if (!g_config.wol_enabled) return;
    g_server.on("/health", HTTP_GET, handle_health);
    g_server.on("/v1/wake", HTTP_POST, handle_wake);
    g_server.onNotFound([]() { send_json(404, "{\"error\":\"not_found\"}"); });
    g_server.begin();
    g_ready = true;
}

void wol::tick() {
    if (g_ready) g_server.handleClient();
}

#else

void wol::begin(const Config&) {}
void wol::tick() {}

#endif
