#pragma once
namespace supervisor {
    void begin();   // BOOT: init all modules
    void tick();    // called from loop(); advances the state machine
}
