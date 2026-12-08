#pragma once
#include <cstdint>
#include "USBHIDKeyboard.h"

extern USBHIDKeyboard Keyboard;   // single shared HID keyboard instance (defined in hid_kbd.cpp)

namespace hid_kbd {
    void begin();      // register keyboard with USB stack; must be called before USB.begin()
    void pressF1();              // single F1 keystroke (press + release)
    void pressUsage(uint8_t hid_usage);  // one HID usage tap (press + release)
    void releaseAll();           // defensive key-up report
}
