#include <unity.h>
#include <cstring>
#include "config_parse.h"

static const char* FULL =
  "{\"wifi_ssid\":\"lab\",\"wifi_pass\":\"secret\","
  "\"syslog_host\":\"192.0.2.20\",\"syslog_port\":514,"
  "\"device_label\":\"vostro-bench-01\",\"bios_version\":\"1.21.0\","
  "\"f1_window_start_ms\":200,\"f1_window_end_ms\":8000,"
  "\"f1_interkey_ms\":200,\"settle_ms\":3000,\"enum_timeout_ms\":120000}";

void test_parse_full(void) {
    Config c;
    TEST_ASSERT_TRUE(config_parse(FULL, c));
    TEST_ASSERT_EQUAL_STRING("lab", c.wifi_ssid);
    TEST_ASSERT_EQUAL_STRING("192.0.2.20", c.syslog_host);
    TEST_ASSERT_EQUAL_UINT16(514, c.syslog_port);
    TEST_ASSERT_TRUE(c.syslog_enabled);
    TEST_ASSERT_FALSE(c.f1_enabled);
    TEST_ASSERT_EQUAL_UINT32(8000, c.f1_window_end_ms);
    TEST_ASSERT_EQUAL_UINT32(200, c.f1_interkey_ms);
}

void test_empty_syslog_host_disables_telemetry(void) {
    const char* j = "{\"wifi_ssid\":\"lab\",\"wifi_pass\":\"x\",\"syslog_host\":\"\","
                    "\"device_label\":\"d\",\"f1_window_start_ms\":0,"
                    "\"f1_window_end_ms\":5000,\"f1_interkey_ms\":100,"
                    "\"settle_ms\":1000,\"enum_timeout_ms\":60000}";
    Config c;
    TEST_ASSERT_TRUE(config_parse(j, c));
    TEST_ASSERT_FALSE(c.syslog_enabled);
}

void test_malformed_returns_false(void) {
    Config c;
    TEST_ASSERT_FALSE(config_parse("{not json", c));
}

void test_missing_required_returns_false(void) {
    Config c; // no wifi_ssid
    TEST_ASSERT_FALSE(config_parse("{\"wifi_pass\":\"x\"}", c));
}

void test_empty_ssid_returns_false(void) {
    Config c;
    TEST_ASSERT_FALSE(config_parse(
        "{\"wifi_ssid\":\"\",\"f1_window_end_ms\":5000}", c));
}

void test_zero_window_returns_false(void) {
    // The window is only validated when injection is armed.
    Config c;
    TEST_ASSERT_FALSE(config_parse(
        "{\"wifi_ssid\":\"lab\",\"f1_enabled\":true,\"f1_window_end_ms\":0}", c));
}

void test_missing_window_returns_false_when_f1_enabled(void) {
    Config c;
    TEST_ASSERT_FALSE(config_parse(
        "{\"wifi_ssid\":\"lab\",\"f1_enabled\":true}", c));
}

void test_window_optional_when_f1_disabled(void) {
    // WoL-only node: no HID injection, so no placeholder window is required.
    Config c;
    TEST_ASSERT_TRUE(config_parse(
        "{\"wifi_ssid\":\"lab\",\"f1_enabled\":false}", c));
    TEST_ASSERT_EQUAL_UINT32(8000u, c.f1_window_end_ms);   // default

    Config d;   // f1_enabled omitted entirely
    TEST_ASSERT_TRUE(config_parse("{\"wifi_ssid\":\"lab\"}", d));
    TEST_ASSERT_FALSE(d.f1_enabled);
    TEST_ASSERT_EQUAL_UINT32(8000u, d.f1_window_end_ms);
}

void test_f1_requires_explicit_opt_in(void) {
    Config c;
    TEST_ASSERT_TRUE(config_parse(FULL, c));
    TEST_ASSERT_FALSE(c.f1_enabled);

    const char* j =
      "{\"wifi_ssid\":\"lab\",\"f1_enabled\":true,"
      "\"f1_window_end_ms\":8000}";
    TEST_ASSERT_TRUE(config_parse(j, c));
    TEST_ASSERT_TRUE(c.f1_enabled);
}

void test_status_led_defaults_when_absent(void) {
    Config c;
    TEST_ASSERT_TRUE(config_parse(FULL, c));
    TEST_ASSERT_EQUAL_INT(-1, c.status_led_gpio);       // -1 = use compile default
    TEST_ASSERT_FALSE(c.status_led_probe);
    TEST_ASSERT_EQUAL_UINT8(24, c.status_led_brightness);
}

void test_status_led_values_parsed(void) {
    const char* j =
      "{\"wifi_ssid\":\"lab\",\"f1_window_end_ms\":5000,"
      "\"status_led_gpio\":38,\"status_led_probe\":true,"
      "\"status_led_brightness\":64}";
    Config c;
    TEST_ASSERT_TRUE(config_parse(j, c));
    TEST_ASSERT_EQUAL_INT(38, c.status_led_gpio);
    TEST_ASSERT_TRUE(c.status_led_probe);
    TEST_ASSERT_EQUAL_UINT8(64, c.status_led_brightness);
}

// ---- OTA fields ----

void test_ota_defaults_off_when_absent(void) {
    Config c;
    TEST_ASSERT_TRUE(config_parse(FULL, c));   // FULL has no OTA keys
    TEST_ASSERT_FALSE(c.ota_enabled);
    TEST_ASSERT_EQUAL_STRING("", c.ota_url);
    TEST_ASSERT_EQUAL_INT32(-1, c.arm_gpio);            // gate disabled by default
    TEST_ASSERT_TRUE(c.ota_arm_active_high);
    TEST_ASSERT_TRUE(c.ota_allow_http);
    TEST_ASSERT_EQUAL_UINT32(21600000u, c.ota_check_interval_ms);
}

void test_ota_enabled_when_fully_configured(void) {
    const char* j =
      "{\"wifi_ssid\":\"lab\",\"f1_window_end_ms\":8000,"
      "\"ota_url\":\"http://192.0.2.30/fk/manifest.json\","
      "\"ota_hmac_key\":\"0123456789abcdef0123\","      // 20 bytes >= 16
      "\"ota_check_interval_ms\":3600000,\"arm_gpio\":4}";
    Config c;
    TEST_ASSERT_TRUE(config_parse(j, c));
    TEST_ASSERT_TRUE(c.ota_enabled);
    TEST_ASSERT_EQUAL_STRING("http://192.0.2.30/fk/manifest.json", c.ota_url);
    TEST_ASSERT_EQUAL_INT32(4, c.arm_gpio);
    TEST_ASSERT_EQUAL_UINT32(3600000u, c.ota_check_interval_ms);
}

void test_ota_off_when_key_too_short(void) {   // SF-6 fail-closed
    const char* j =
      "{\"wifi_ssid\":\"lab\",\"f1_window_end_ms\":8000,"
      "\"ota_url\":\"http://x/m.json\",\"ota_hmac_key\":\"short\"}";
    Config c;
    TEST_ASSERT_TRUE(config_parse(j, c));
    TEST_ASSERT_FALSE(c.ota_enabled);
}

void test_ota_off_when_url_missing(void) {
    const char* j =
      "{\"wifi_ssid\":\"lab\",\"f1_window_end_ms\":8000,"
      "\"ota_hmac_key\":\"0123456789abcdef0123\"}";
    Config c;
    TEST_ASSERT_TRUE(config_parse(j, c));
    TEST_ASSERT_FALSE(c.ota_enabled);
}

void test_ota_off_when_interval_zero(void) {
    const char* j =
      "{\"wifi_ssid\":\"lab\",\"f1_window_end_ms\":8000,"
      "\"ota_url\":\"http://x/m.json\",\"ota_hmac_key\":\"0123456789abcdef0123\","
      "\"ota_check_interval_ms\":0}";
    Config c;
    TEST_ASSERT_TRUE(config_parse(j, c));
    TEST_ASSERT_FALSE(c.ota_enabled);
}

// ---- window 2 fields ----

void test_window2_defaults_disabled_when_absent(void) {
    Config c;
    TEST_ASSERT_TRUE(config_parse(FULL, c));
    TEST_ASSERT_EQUAL_UINT32(0u, c.f1_window2_start_ms);
    TEST_ASSERT_EQUAL_UINT32(0u, c.f1_window2_end_ms);
    TEST_ASSERT_EQUAL_UINT32(1000u, c.f1_window2_interkey_ms);
}

void test_window2_parsed_when_configured(void) {
    const char* j =
      "{\"wifi_ssid\":\"lab\",\"f1_window_end_ms\":8000,"
      "\"f1_window2_start_ms\":24000,\"f1_window2_end_ms\":28000,"
      "\"f1_window2_interkey_ms\":500}";
    Config c;
    TEST_ASSERT_TRUE(config_parse(j, c));
    TEST_ASSERT_EQUAL_UINT32(24000u, c.f1_window2_start_ms);
    TEST_ASSERT_EQUAL_UINT32(28000u, c.f1_window2_end_ms);
    TEST_ASSERT_EQUAL_UINT32(500u, c.f1_window2_interkey_ms);
}

void test_liveness_interval_parsed(void) {
    // present => parsed; absent => 0 (off)
    Config c;
    const char* with = "{\"wifi_ssid\":\"x\",\"f1_window_end_ms\":8000,"
                       "\"liveness_interval_ms\":300000}";
    TEST_ASSERT_TRUE(config_parse(with, c));
    TEST_ASSERT_EQUAL_UINT32(300000u, c.liveness_interval_ms);

    Config d;
    const char* without = "{\"wifi_ssid\":\"x\",\"f1_window_end_ms\":8000}";
    TEST_ASSERT_TRUE(config_parse(without, d));
    TEST_ASSERT_EQUAL_UINT32(0u, d.liveness_interval_ms);
}

void test_config_without_rescue_psk(void) {
    // a config with NO rescue_psk_hex must still parse fine (field is gone)
    Config c;
    TEST_ASSERT_TRUE(config_parse("{\"wifi_ssid\":\"x\",\"f1_window_end_ms\":8000}", c));
    // a config that still CONTAINS the old key must also parse (extra keys ignored)
    Config d;
    TEST_ASSERT_TRUE(config_parse("{\"wifi_ssid\":\"x\",\"f1_window_end_ms\":8000,\"rescue_psk_hex\":\"deadbeef\"}", d));
}

void test_wol_defaults_and_validation(void) {
    Config c;
    TEST_ASSERT_TRUE(config_parse(FULL, c));
    TEST_ASSERT_FALSE(c.wol_enabled);
    TEST_ASSERT_EQUAL_UINT16(9, c.wol_port);
    TEST_ASSERT_EQUAL_UINT8(3, c.wol_retries);
    TEST_ASSERT_EQUAL_UINT16(250, c.wol_interval_ms);

    const char* j =
      "{\"wifi_ssid\":\"x\",\"f1_window_end_ms\":8000,"
      "\"wol_target_mac\":\"AA:BB:CC:DD:EE:FF\"}";
    TEST_ASSERT_TRUE(config_parse(j, c));
    TEST_ASSERT_TRUE(c.wol_enabled);

    const char* invalid_mac =
      "{\"wifi_ssid\":\"x\",\"f1_window_end_ms\":8000,"
      "\"wol_target_mac\":\"short\"}";
    TEST_ASSERT_TRUE(config_parse(invalid_mac, c));
    TEST_ASSERT_FALSE(c.wol_enabled);
}

void test_wol_burst_clamped_high(void) {
    // Unbounded values would block the loop past the 30 s task-WDT.
    const char* j =
      "{\"wifi_ssid\":\"x\",\"wol_target_mac\":\"AA:BB:CC:DD:EE:FF\","
      "\"wol_retries\":255,\"wol_interval_ms\":65535}";
    Config c;
    TEST_ASSERT_TRUE(config_parse(j, c));
    TEST_ASSERT_EQUAL_UINT8(10, c.wol_retries);
    TEST_ASSERT_EQUAL_UINT16(2000, c.wol_interval_ms);
}

void test_wol_burst_clamped_low(void) {
    const char* j =
      "{\"wifi_ssid\":\"x\",\"wol_target_mac\":\"AA:BB:CC:DD:EE:FF\","
      "\"wol_retries\":0,\"wol_interval_ms\":1}";
    Config c;
    TEST_ASSERT_TRUE(config_parse(j, c));
    TEST_ASSERT_EQUAL_UINT8(1, c.wol_retries);
    TEST_ASSERT_EQUAL_UINT16(50, c.wol_interval_ms);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_missing_window_returns_false_when_f1_enabled);
    RUN_TEST(test_window_optional_when_f1_disabled);
    RUN_TEST(test_wol_burst_clamped_high);
    RUN_TEST(test_wol_burst_clamped_low);
    RUN_TEST(test_config_without_rescue_psk);
    RUN_TEST(test_wol_defaults_and_validation);
    RUN_TEST(test_parse_full);
    RUN_TEST(test_empty_syslog_host_disables_telemetry);
    RUN_TEST(test_malformed_returns_false);
    RUN_TEST(test_missing_required_returns_false);
    RUN_TEST(test_empty_ssid_returns_false);
    RUN_TEST(test_zero_window_returns_false);
    RUN_TEST(test_f1_requires_explicit_opt_in);
    RUN_TEST(test_status_led_defaults_when_absent);
    RUN_TEST(test_status_led_values_parsed);
    RUN_TEST(test_ota_defaults_off_when_absent);
    RUN_TEST(test_ota_enabled_when_fully_configured);
    RUN_TEST(test_ota_off_when_key_too_short);
    RUN_TEST(test_ota_off_when_url_missing);
    RUN_TEST(test_ota_off_when_interval_zero);
    RUN_TEST(test_window2_defaults_disabled_when_absent);
    RUN_TEST(test_window2_parsed_when_configured);
    RUN_TEST(test_liveness_interval_parsed);
    return UNITY_END();
}
