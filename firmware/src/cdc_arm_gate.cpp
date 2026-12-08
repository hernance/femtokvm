#include "cdc_arm_gate.h"
#include "feature_config.h"

#if FEMTOK_CAP_LAN_RESCUE

#include "cdc_bridge.h"
#include "net.h"
#include "rescue_config.h"
#include "rescue_sas.h"
#ifdef FEMTOK_BOOTSTRAP_PORTAL
#include "bootstrap_portal.h"
#endif

#include <WiFi.h>
#include <cstring>
#include <esp_system.h>
#include <esp_task_wdt.h>

#include "diag.h"
#include "rescue_lifecycle.h"

namespace {
constexpr const char* ARM_COMMAND = "FEMTOKVM ARM 1";
constexpr const char* PSK_IDENTITY = "femtokvm-rescue";
constexpr uint32_t DTR_GRACE_MS = 5000;
constexpr size_t PSK_BYTES = 32;

uint16_t g_port = 0;
uint32_t g_arm_window_ms = 0;
uint8_t g_psk[PSK_BYTES] = {0};
bool g_have_psk = false;
char g_command[32] = {0};
size_t g_command_len = 0;
bool g_command_overflow = false;
char g_sas[15] = {0};
char g_bootstrap_url[64] = {0};
bool g_armed = false;
bool g_arm_pending = false;
volatile bool g_dtr = false;
uint32_t g_dtr_low_since = 0;
uint32_t g_armed_at = 0;
uint32_t g_wifi_deadline = 0;
bool g_prev_connected = false;

void reset_command() {
    g_command_len = 0;
    g_command[0] = '\0';
    g_command_overflow = false;
}

void generate_sas() {
    uint8_t rnd[8];
    esp_fill_random(rnd, sizeof(rnd));
    uint64_t bits = 0;
    for (size_t i = 0; i < 8; ++i) bits = (bits << 8) | rnd[i];
    sas_encode(bits >> 4, g_sas);   // 60 random bits -> xxxx-xxxx-xxxx
}

void disarm() {
    if (g_armed) FEMTOK_DIAGLN("[rescue] disarmed");
    g_prev_connected = false;
#ifdef FEMTOK_BOOTSTRAP_PORTAL
    bootstrap_portal::stop();
#endif
    cdc_bridge::stop();
    g_armed = false;
    g_arm_pending = false;
    g_dtr_low_since = 0;
    g_armed_at = 0;
    g_wifi_deadline = 0;
    memset(g_sas, 0, sizeof(g_sas));
    memset(g_psk, 0, sizeof(g_psk));   // ephemeral PSK does not outlive the window
    memset(g_bootstrap_url, 0, sizeof(g_bootstrap_url));
    reset_command();
}

void finish_arm(Stream& cdc) {
    esp_fill_random(g_psk, sizeof(g_psk));   // fresh ephemeral PSK for THIS arm window (32 bytes)
    g_arm_pending = false;
    if (!g_have_psk) {
        cdc.print("FEMTOKVM ERROR NO_PSK\n");
        cdc.flush();
        return;
    }
    generate_sas();
    // cdc_bridge::begin (TLS) and bootstrap_portal::begin (build_blob -> PBKDF2) run
    // synchronously in the loop task and take ~1-2 s; unsubscribe the loop from the task-WDT
    // for the duration so the arm cannot false-reset it (re-subscribed on every exit path).
    esp_task_wdt_delete(NULL);
    if (!cdc_bridge::begin(cdc, g_port, g_psk, sizeof(g_psk), PSK_IDENTITY, g_sas)) {
        esp_task_wdt_add(NULL);
        cdc.print("FEMTOKVM ERROR TLS_START\n");
        cdc.flush();
        return;
    }
#ifdef FEMTOK_BOOTSTRAP_PORTAL
    if (bootstrap_portal::begin(g_psk, sizeof(g_psk), g_sas)) {
        snprintf(g_bootstrap_url, sizeof(g_bootstrap_url), "http://%s/install.sh",
                 WiFi.localIP().toString().c_str());
    } else {
        snprintf(g_bootstrap_url, sizeof(g_bootstrap_url), "");
    }
#endif
    esp_task_wdt_add(NULL);
    g_armed = true;
    g_armed_at = millis();
    g_dtr_low_since = g_dtr ? 0 : g_armed_at;
    cdc.printf("FEMTOKVM OK ARMED SAS=%s IP=%s PORT=%u BOOTSTRAP=%s EXPIRES=%lu\n",
               g_sas, WiFi.localIP().toString().c_str(), g_port,
               g_bootstrap_url[0] ? g_bootstrap_url : "",
               static_cast<unsigned long>(g_arm_window_ms / 1000));
    FEMTOK_DIAGF("[rescue] armed sas=%s expires=%lus\n", g_sas,
                 static_cast<unsigned long>(g_arm_window_ms / 1000));
    cdc.flush();
}

void request_arm(Stream& cdc) {
    const rescue_lifecycle::ArmInputs in{
        g_have_psk, g_armed, cdc_bridge::connected(), net::connected()};
    switch (rescue_lifecycle::decide_arm(in)) {
        case rescue_lifecycle::ArmAction::RejectNoPsk:
            cdc.print("FEMTOKVM ERROR NO_PSK\n");
            cdc.flush();
            return;
        case rescue_lifecycle::ArmAction::RejectSessionActive:
            cdc.print("FEMTOKVM ERROR SESSION_ACTIVE\n");
            cdc.flush();
            return;
        case rescue_lifecycle::ArmAction::ArmImmediate:
            if (rescue_lifecycle::needs_predisarm(in)) disarm();
            finish_arm(cdc);
            return;
        case rescue_lifecycle::ArmAction::ArmDeferred:
            if (rescue_lifecycle::needs_predisarm(in)) disarm();
            net::resume();
            g_arm_pending = true;
            g_wifi_deadline = millis() + rescue_config::WIFI_CONNECT_TIMEOUT_MS;
            return;
    }
}

void consume_control(Stream& cdc) {
    while (cdc.available() > 0) {
        const int value = cdc.read();
        if (value < 0) return;
        const char c = static_cast<char>(value);
        if (c == '\r') continue;
        if (c == '\n') {
            if (g_command_overflow) {
                cdc.print("FEMTOKVM ERROR COMMAND_TOO_LONG\n");
                cdc.flush();
                reset_command();
                return;
            }
            g_command[g_command_len] = '\0';
            if (strcmp(g_command, ARM_COMMAND) == 0) request_arm(cdc);
            reset_command();
            return;
        }
        if (g_command_len < sizeof(g_command) - 1) {
            g_command[g_command_len++] = c;
        } else {
            g_command_overflow = true;
        }
    }
}
}

void cdc_arm_gate::begin(uint16_t port, const char* psk_hex, uint32_t arm_window_ms) {
    g_port = port;
    g_arm_window_ms = arm_window_ms;
    (void)psk_hex;
    g_have_psk = true;   // PSK is generated fresh per arm; arming no longer needs a config PSK
    g_armed = false;
    g_arm_pending = false;
    g_dtr = false;
    g_dtr_low_since = 0;
    g_armed_at = 0;
    g_wifi_deadline = 0;
    reset_command();
    cdc_bridge::stop();
#ifdef FEMTOK_BOOTSTRAP_PORTAL
    bootstrap_portal::stop();
#endif
}

void cdc_arm_gate::on_line_state(bool dtr) {
    g_dtr = dtr;
    if (dtr) g_dtr_low_since = 0;
}

void cdc_arm_gate::tick(Stream& cdc) {
    if (g_arm_pending) {
        if (net::connected()) {
            finish_arm(cdc);
        } else if (static_cast<int32_t>(millis() - g_wifi_deadline) >= 0) {
            g_arm_pending = false;
            g_wifi_deadline = 0;
            cdc.print("FEMTOKVM ERROR WIFI_DOWN\n");
            cdc.flush();
        }
        return;
    }
    // Once armed, the getty owns every byte, including output produced before
    // the TLS client connects. Rearm an abandoned wait via disarm -> arm.
    if (rescue_lifecycle::control_reader_may_consume(g_armed)) consume_control(cdc);
    if (!g_armed) return;

#ifdef FEMTOK_BOOTSTRAP_PORTAL
    bootstrap_portal::tick();
#endif

    const bool now_connected = cdc_bridge::connected();
    if (now_connected != g_prev_connected) {
        FEMTOK_DIAGLN(now_connected ? "[rescue] session confirmed"
                                    : "[rescue] session ended");
        g_prev_connected = now_connected;
    }

    const uint32_t now = millis();
    if (cdc_bridge::session_complete()) {
        disarm();
        return;
    }
    if (g_arm_window_ms > 0 && now - g_armed_at >= g_arm_window_ms) {
        disarm();
        return;
    }
    if (!g_dtr) {
        if (g_dtr_low_since == 0) g_dtr_low_since = now;
        if (now - g_dtr_low_since >= DTR_GRACE_MS) {
            disarm();
            return;
        }
    } else {
        g_dtr_low_since = 0;
    }
}

bool cdc_arm_gate::armed() { return g_armed; }
bool cdc_arm_gate::dtr() { return g_dtr; }
const char* cdc_arm_gate::sas() { return g_sas; }
const char* cdc_arm_gate::bootstrap_url() { return g_bootstrap_url; }

#endif
