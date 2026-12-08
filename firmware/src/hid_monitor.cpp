#include "hid_monitor.h"
#include "hid_kbd.h"   // extern USBHIDKeyboard Keyboard (single source for the extern)

// Passive LED Output-report capture only — never writes/toggles any LED (FW-1).
// arduino_usb_hid_keyboard_event_data_t has named bitfields:
//   uint8_t numlock:1, capslock:1, scrolllock:1, compose:1, kana:1, reserved:3
// (confirmed from framework-arduinoespressif32 USBHIDKeyboard.h)

static LedState g_state{false, false, false};
static void (*g_on_change)(LedState) = nullptr;

static void onKbEvent(void* /*arg*/, esp_event_base_t base, int32_t id, void* data) {
    if (base != ARDUINO_USB_HID_KEYBOARD_EVENTS) return;
    if (id != ARDUINO_USB_HID_KEYBOARD_LED_EVENT) return;
    auto* d = static_cast<arduino_usb_hid_keyboard_event_data_t*>(data);
    LedState s;
    s.numlock    = d->numlock;
    s.capslock   = d->capslock;
    s.scrolllock = d->scrolllock;
    g_state = s;
    if (g_on_change) g_on_change(s);
}

void hid_monitor::begin(void (*on_change)(LedState)) {
    g_on_change = on_change;
    Keyboard.onEvent(onKbEvent);
}

LedState hid_monitor::current() { return g_state; }
