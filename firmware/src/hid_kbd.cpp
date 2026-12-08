#include "hid_kbd.h"
#include "USB.h"
#include "USBHIDKeyboard.h"

// HID_KEY_F1 (0x3A) is the TinyUSB raw usage code, defined in
// class/hid/hid.h which is transitively included via USBHIDKeyboard.h.
// pressRaw() sends the raw HID usage directly (not the Arduino keymap value).

USBHIDKeyboard Keyboard;

void hid_kbd::begin() {
    Keyboard.begin();
}

void hid_kbd::pressF1() {
    pressUsage(HID_KEY_F1);
}

void hid_kbd::pressUsage(uint8_t hid_usage) {
    Keyboard.pressRaw(hid_usage);
    Keyboard.releaseAll();
}

void hid_kbd::releaseAll() {
    Keyboard.releaseAll();
}
