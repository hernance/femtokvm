#pragma once

namespace rescue_lifecycle {

enum class ArmAction {
    RejectNoPsk,
    RejectSessionActive,
    ArmImmediate,   // arm/re-arm now (WiFi already up)
    ArmDeferred,    // arm/re-arm after WiFi connects
};

struct ArmInputs {
    bool have_psk;
    bool armed;
    bool session_connected;
    bool net_connected;
};

// Decide what an ARM request should do. A live session (armed && session_connected) is
// protected: re-arm is rejected so the operator's console is not yanked. An armed-but-not-live
// state is treated as a re-arm (see needs_predisarm).
ArmAction decide_arm(const ArmInputs& in);

// True when the caller must disarm the previous (non-live) armed state before (re)arming.
bool needs_predisarm(const ArmInputs& in);

// The shared CDC carries gate commands only while disarmed. Once armed, every
// byte belongs to the getty/bridge, including the interval before TLS connects.
bool control_reader_may_consume(bool armed);

}  // namespace rescue_lifecycle
