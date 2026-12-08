#include <unity.h>
#include <cstring>
#include "liveness.h"

void test_serialize_schema_and_fields(void) {
    LivenessBeat b{};
    b.device_label  = "vostro-14-5480-bench-01";
    b.build_id      = "a7739af";
    b.reset_reason  = "WDT";
    b.boot_id       = 26;
    b.uptime_ms     = 1840000;
    b.last_outcome  = 1;            // OK
    b.wifi_rssi_dbm = -58;

    char out[512];
    size_t n = liveness_serialize_json(b, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr(out, "\"schema\":\"femtokvm.liveness/0.1\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"device_label\":\"vostro-14-5480-bench-01\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"build_id\":\"a7739af\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"reset_reason\":\"WDT\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"boot_id\":26"));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"uptime_ms\":1840000"));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"last_outcome\":\"OK\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"wifi_rssi_dbm\":-58"));
}

void test_outcome_names(void) {
    LivenessBeat b{};
    b.device_label = "d"; b.build_id = "v"; b.reset_reason = "POWERON";
    char out[512];
    b.last_outcome = 3;  liveness_serialize_json(b, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"last_outcome\":\"FAILED\""));
    b.last_outcome = 2;  liveness_serialize_json(b, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"last_outcome\":\"UNCERTAIN\""));
    b.last_outcome = 0;  liveness_serialize_json(b, out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"last_outcome\":\"NONE\""));
}

void test_fits_syslog_budget(void) {
    LivenessBeat b{};
    b.device_label  = "vostro-14-5480-bench-01";
    b.build_id      = "a7739af-dirty";
    b.reset_reason  = "POWERON";
    b.boot_id       = 4294967295u;
    b.uptime_ms     = 4294967295u;
    b.last_outcome  = 2;
    b.wifi_rssi_dbm = -128;
    char out[512];
    size_t n = liveness_serialize_json(b, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(1400, n + strlen("<134>femtokvm: "));
}

void test_overflow_returns_zero(void) {
    LivenessBeat b{};
    b.device_label = "d"; b.build_id = "v"; b.reset_reason = "SW";
    char tiny[16];
    TEST_ASSERT_EQUAL_UINT32(0, liveness_serialize_json(b, tiny, sizeof(tiny)));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_serialize_schema_and_fields);
    RUN_TEST(test_outcome_names);
    RUN_TEST(test_fits_syslog_budget);
    RUN_TEST(test_overflow_returns_zero);
    return UNITY_END();
}
