#include <unity.h>
#include "status_led.h"

void test_resolve_gpio_config_override_wins(void) {
    TEST_ASSERT_EQUAL_INT(7, status_led::resolve_gpio(7, 21));
}
void test_resolve_gpio_falls_back_to_compile_default(void) {
    TEST_ASSERT_EQUAL_INT(21, status_led::resolve_gpio(-1, 21));
}
void test_resolve_gpio_disabled_when_neither(void) {
    TEST_ASSERT_EQUAL_INT(-1, status_led::resolve_gpio(-1, -1));
}
void test_outcome_colors(void) {
    TEST_ASSERT_EQUAL_UINT8(0,   status_led::outcome_color(RunOutcome::OK).r);
    TEST_ASSERT_EQUAL_UINT8(255, status_led::outcome_color(RunOutcome::OK).g);
    TEST_ASSERT_EQUAL_UINT8(255, status_led::outcome_color(RunOutcome::FAILED).r);
    TEST_ASSERT_EQUAL_UINT8(0,   status_led::outcome_color(RunOutcome::FAILED).g);
    TEST_ASSERT_EQUAL_UINT8(255, status_led::outcome_color(RunOutcome::UNCERTAIN).r);
    TEST_ASSERT_EQUAL_UINT8(128, status_led::outcome_color(RunOutcome::UNCERTAIN).g);
    TEST_ASSERT_EQUAL_UINT8(255, status_led::outcome_color(RunOutcome::NONE).b);
}
void test_scale_halves(void) {
    LedColor c = status_led::scale(LedColor{255, 0, 0}, 128);
    TEST_ASSERT_EQUAL_UINT8(128, c.r);
    TEST_ASSERT_EQUAL_UINT8(0, c.g);
}
void test_morse_f_pattern(void) {
    // F = . . - . : ON 0-120, OFF 120-240, ON 240-360, OFF 360-480,
    // ON 480-840 (dash), OFF 840-960, ON 960-1080.
    TEST_ASSERT_TRUE(status_led::morse_f_on(10));     // dot 1
    TEST_ASSERT_FALSE(status_led::morse_f_on(180));   // gap
    TEST_ASSERT_TRUE(status_led::morse_f_on(300));    // dot 2
    TEST_ASSERT_TRUE(status_led::morse_f_on(600));    // dash
    TEST_ASSERT_TRUE(status_led::morse_f_on(1000));   // dot 4
    TEST_ASSERT_FALSE(status_led::morse_f_on(1200));  // past end
    TEST_ASSERT_EQUAL_UINT32(1080, status_led::morse_f_duration_ms());
}
void test_heartbeat_double_blink(void) {
    TEST_ASSERT_TRUE(status_led::heartbeat_on(10));    // blink 1
    TEST_ASSERT_FALSE(status_led::heartbeat_on(120));  // gap
    TEST_ASSERT_TRUE(status_led::heartbeat_on(220));   // blink 2
    TEST_ASSERT_FALSE(status_led::heartbeat_on(400));  // quiet
    TEST_ASSERT_FALSE(status_led::heartbeat_on(7000)); // quiet until period end
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_resolve_gpio_config_override_wins);
    RUN_TEST(test_resolve_gpio_falls_back_to_compile_default);
    RUN_TEST(test_resolve_gpio_disabled_when_neither);
    RUN_TEST(test_outcome_colors);
    RUN_TEST(test_scale_halves);
    RUN_TEST(test_morse_f_pattern);
    RUN_TEST(test_heartbeat_double_blink);
    return UNITY_END();
}
