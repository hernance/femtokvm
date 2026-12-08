#include <unity.h>
#include "rescue_lifecycle.h"

using rescue_lifecycle::ArmAction;
using rescue_lifecycle::ArmInputs;

void test_reject_no_psk(void) {
    ArmInputs in{false, false, false, true};
    TEST_ASSERT_EQUAL(ArmAction::RejectNoPsk, rescue_lifecycle::decide_arm(in));
}
void test_arm_immediate_when_disarmed_net_up(void) {
    ArmInputs in{true, false, false, true};
    TEST_ASSERT_EQUAL(ArmAction::ArmImmediate, rescue_lifecycle::decide_arm(in));
    TEST_ASSERT_FALSE(rescue_lifecycle::needs_predisarm(in));
}
void test_arm_deferred_when_net_down(void) {
    ArmInputs in{true, false, false, false};
    TEST_ASSERT_EQUAL(ArmAction::ArmDeferred, rescue_lifecycle::decide_arm(in));
}
void test_reject_session_active(void) {
    ArmInputs in{true, true, true, true};
    TEST_ASSERT_EQUAL(ArmAction::RejectSessionActive, rescue_lifecycle::decide_arm(in));
}
void test_rearm_when_armed_not_connected(void) {
    ArmInputs in{true, true, false, true};
    TEST_ASSERT_EQUAL(ArmAction::ArmImmediate, rescue_lifecycle::decide_arm(in));
    TEST_ASSERT_TRUE(rescue_lifecycle::needs_predisarm(in));
}
void test_rearm_deferred_when_armed_not_connected_net_down(void) {
    ArmInputs in{true, true, false, false};
    TEST_ASSERT_EQUAL(ArmAction::ArmDeferred, rescue_lifecycle::decide_arm(in));
    TEST_ASSERT_TRUE(rescue_lifecycle::needs_predisarm(in));
}
void test_control_reader_only_owns_disarmed_cdc(void) {
    TEST_ASSERT_TRUE(rescue_lifecycle::control_reader_may_consume(false));
    TEST_ASSERT_FALSE(rescue_lifecycle::control_reader_may_consume(true));
}

void setUp(void) {}
void tearDown(void) {}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_reject_no_psk);
    RUN_TEST(test_arm_immediate_when_disarmed_net_up);
    RUN_TEST(test_arm_deferred_when_net_down);
    RUN_TEST(test_reject_session_active);
    RUN_TEST(test_rearm_when_armed_not_connected);
    RUN_TEST(test_rearm_deferred_when_armed_not_connected_net_down);
    RUN_TEST(test_control_reader_only_owns_disarmed_cdc);
    return UNITY_END();
}
