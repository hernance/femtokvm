// Bench test: composite USB HID + CDC-ACM on ESP32-S3 DevKitC (s3-dev only).
// Excludes from production builds via src_filter in platformio.ini.
//
// Pass criteria:
//   1. lsusb -v shows both HID and CDC-ACM interfaces
//   2. /dev/ttyACMx appears on the Linux host
//   3. HID: host receives F1 every 5 s (visible in evtest or a text editor)
//   4. CDC: echo loop (echo hello > /dev/ttyACM0, cat /dev/ttyACM0)
//
// Debug output goes via UDP syslog to FEMTO_BENCH_SYSLOG_HOST:1514 (build define;
// run tools/femtokvm-syslog on that host). Empty default = syslog disabled.
// WiFi is independent of TinyUSB so it comes up before USB.begin(), giving
// visibility into exactly where the USB bring-up stalls without any UART or
// manual LED observation.
//
// Checkpoints logged:
//   bench/boot              — setup() entry
//   bench/wifi_up           — WiFi connected (includes IP)
//   bench/wifi_fail         — WiFi timed out (USB.begin() proceeds anyway)
//   bench/before_usb_begin  — about to call USB.begin()
//   bench/usb_begin_returned — USB.begin() returned (TinyUSB mounted)
//   bench/hid_enum_ok       — ARDUINO_USB_STARTED_EVENT received
//   bench/f1_sent           — HID F1 keystroke sent

#include "Arduino.h"
#include "USB.h"
#include "USBHID.h"
#include "USBCDC.h"
#include "USBHIDKeyboard.h"
#include "WiFi.h"
#include "WiFiUdp.h"

#ifdef FEMTO_CDC_BRIDGE
#include "cdc_arm_gate.h"
#include "cdc_bridge.h"
#include "rescue_config.h"
#ifndef FEMTO_BRIDGE_PORT
#define FEMTO_BRIDGE_PORT rescue_config::PORT
#endif
#ifndef FEMTO_RESCUE_PSK_HEX
#define FEMTO_RESCUE_PSK_HEX ""
#endif
#ifndef FEMTO_ARM_WINDOW_MS
#define FEMTO_ARM_WINDOW_MS rescue_config::ARM_WINDOW_MS
#endif
#endif

#ifndef FEMTO_BENCH_WIFI_SSID
#define FEMTO_BENCH_WIFI_SSID ""
#endif
#ifndef FEMTO_BENCH_WIFI_PASS
#define FEMTO_BENCH_WIFI_PASS ""
#endif
static const char*    WIFI_SSID     = FEMTO_BENCH_WIFI_SSID;
static const char*    WIFI_PASS     = FEMTO_BENCH_WIFI_PASS;
#ifndef FEMTO_BENCH_SYSLOG_HOST
#define FEMTO_BENCH_SYSLOG_HOST ""
#endif
static const char*    SYSLOG_HOST   = FEMTO_BENCH_SYSLOG_HOST;
static const uint16_t SYSLOG_PORT   = 1514;
static const uint32_t WIFI_TIMEOUT_MS = 10000;

static WiFiUDP g_udp;
static bool    g_wifi_ok = false;

static void syslog(const char* msg) {
    if (!g_wifi_ok) return;
    g_udp.beginPacket(SYSLOG_HOST, SYSLOG_PORT);
    g_udp.print(msg);
    g_udp.endPacket();
}

static void syslogf(const char* fmt, ...) {
    if (!g_wifi_ok) return;
    char buf[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    syslog(buf);
}

static void wifiInit() {
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_TIMEOUT_MS) {
        delay(200);
    }
    if (WiFi.status() == WL_CONNECTED) {
        g_wifi_ok = true;
        g_udp.begin(0);
        syslogf("bench/wifi_up ip=%s", WiFi.localIP().toString().c_str());
    } else {
        syslog("bench/wifi_fail");
    }
}

// USBHID must be declared before USBHIDKeyboard: its constructor registers
// the HID interface with TinyUSB; USBHIDKeyboard then adds itself to it.
// Without this global, the HID interface never appears in the USB descriptor.
USBHID        HID;
USBHIDKeyboard Keyboard;
USBCDC         SerialCDC;

static bool     g_usb_started = false;
static uint32_t g_usb_wait_at = 0;
static uint32_t g_last_f1     = 0;
#ifdef FEMTO_CDC_BRIDGE
static bool     g_bridge_connected = false;
static uint32_t g_last_bridge_stats = 0;
static uint32_t g_last_cdc_rx = 0;
static uint32_t g_last_tcp_tx = 0;
static uint32_t g_last_tcp_rx = 0;
static uint32_t g_last_cdc_tx = 0;
static bool     g_gate_armed = false;
#endif

static void onUsbEvent(void*, esp_event_base_t base, int32_t id, void* data) {
    if (base == ARDUINO_USB_EVENTS && id == ARDUINO_USB_STARTED_EVENT) {
        g_usb_started = true;
        g_usb_wait_at = millis();
        syslog("bench/hid_enum_ok");
#ifdef FEMTO_CDC_BRIDGE
    } else if (base == ARDUINO_USB_CDC_EVENTS &&
               id == ARDUINO_USB_CDC_LINE_STATE_EVENT) {
        const auto* event = static_cast<arduino_usb_cdc_event_data_t*>(data);
        cdc_arm_gate::on_line_state(event->line_state.dtr);
#endif
    }
}

void setup() {
    Serial.begin(115200);

    wifiInit();
    syslog("bench/boot");

    Keyboard.begin();
    SerialCDC.begin();
    USB.onEvent(onUsbEvent);
#ifdef FEMTO_CDC_BRIDGE
    SerialCDC.onEvent(onUsbEvent);
#endif

    syslog("bench/before_usb_begin");
    USB.begin();
    syslog("bench/usb_begin_returned");

#ifdef FEMTO_CDC_BRIDGE
    cdc_arm_gate::begin(FEMTO_BRIDGE_PORT, FEMTO_RESCUE_PSK_HEX,
                        FEMTO_ARM_WINDOW_MS);
#endif
    g_usb_wait_at = millis();
}

void loop() {
#ifdef FEMTO_CDC_BRIDGE
    cdc_arm_gate::tick(SerialCDC);
    const bool gate_armed = cdc_arm_gate::armed();
    if (gate_armed != g_gate_armed) {
        g_gate_armed = gate_armed;
        syslogf("bench/gate_%s dtr=%u", gate_armed ? "armed" : "disarmed",
                cdc_arm_gate::dtr() ? 1 : 0);
    }
    const bool bridge_connected = cdc_bridge::connected();
    if (bridge_connected != g_bridge_connected) {
        g_bridge_connected = bridge_connected;
        syslogf("bench/bridge_%s connects=%lu disconnects=%lu",
                bridge_connected ? "connected" : "disconnected",
                cdc_bridge::connect_count(), cdc_bridge::disconnect_count());
    }
    static bool bridge_listening = false;
    const bool listening = cdc_bridge::listening();
    if (listening != bridge_listening) {
        bridge_listening = listening;
        syslogf("bench/tls_%s port=%u",
                listening ? "listening" : "closed", FEMTO_BRIDGE_PORT);
    }
    const uint32_t now = millis();
    const uint32_t cdc_rx = cdc_bridge::cdc_rx_bytes();
    const uint32_t tcp_tx = cdc_bridge::tcp_tx_bytes();
    const uint32_t tcp_rx = cdc_bridge::tcp_rx_bytes();
    const uint32_t cdc_tx = cdc_bridge::cdc_tx_bytes();
    const bool stats_changed = cdc_rx != g_last_cdc_rx || tcp_tx != g_last_tcp_tx ||
                               tcp_rx != g_last_tcp_rx || cdc_tx != g_last_cdc_tx;
    if (stats_changed && now - g_last_bridge_stats >= 1000) {
        g_last_bridge_stats = now;
        syslogf("bench/bridge_stats cdc_rx=%lu tcp_tx=%lu tcp_rx=%lu cdc_tx=%lu cdc_avail=%d",
                cdc_rx, tcp_tx, tcp_rx, cdc_tx, SerialCDC.available());
        g_last_cdc_rx = cdc_rx;
        g_last_tcp_tx = tcp_tx;
        g_last_tcp_rx = tcp_rx;
        g_last_cdc_tx = cdc_tx;
    }
#else
    // CDC echo: anything received is sent back
    if (SerialCDC.available()) {
        uint8_t buf[64];
        int n = SerialCDC.read(buf, sizeof(buf));
        SerialCDC.write(buf, n);
    }
#endif

    // HID: send F1 every 5 s after enumeration
    if (g_usb_started) {
        uint32_t now = millis();
        if (now - g_last_f1 >= 5000) {
            Keyboard.pressRaw(HID_KEY_F1);
            Keyboard.releaseAll();
            g_last_f1 = now;
            syslogf("bench/f1_sent t=%lums", now);
        }
    }

    delay(1);
}
