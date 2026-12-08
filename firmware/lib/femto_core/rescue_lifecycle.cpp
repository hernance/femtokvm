#include "rescue_lifecycle.h"

namespace rescue_lifecycle {

ArmAction decide_arm(const ArmInputs& in) {
    if (!in.have_psk) return ArmAction::RejectNoPsk;
    if (in.armed && in.session_connected) return ArmAction::RejectSessionActive;
    return in.net_connected ? ArmAction::ArmImmediate : ArmAction::ArmDeferred;
}

bool needs_predisarm(const ArmInputs& in) {
    return in.armed && !in.session_connected;
}

bool control_reader_may_consume(bool armed) {
    return !armed;
}

}  // namespace rescue_lifecycle
