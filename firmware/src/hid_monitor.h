#pragma once
#include <cstdint>
#include "run_report.h"   // LedState

namespace hid_monitor {
    // Called once at boot. `on_change` is invoked from the USB task whenever
    // the host changes any LED, with the new full state.
    void begin(void (*on_change)(LedState));
    LedState current();   // last observed LED state
}
