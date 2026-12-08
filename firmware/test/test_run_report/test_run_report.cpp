#include <unity.h>
#include <cstring>
#include "run_report.h"

void test_append_in_order_and_count(void) {
    Event storage[4];
    RunReport rr;
    rr_init(rr, storage, 4);
    TEST_ASSERT_EQUAL_UINT32(0, rr.count);

    rr_add(rr, Event{0,  EvType::ENUM,          Led::NONE,    false});
    rr_add(rr, Event{0,  EvType::RADIO_QUIESCE, Led::NONE,    false});
    rr_add(rr, Event{12, EvType::KEY_F1,        Led::NONE,    false});

    TEST_ASSERT_EQUAL_UINT32(3, rr.count);
    TEST_ASSERT_FALSE(rr.truncated);
    // RADIO_QUIESCE must precede the first KEY_F1 (the auditable ordering)
    TEST_ASSERT_EQUAL(EvType::RADIO_QUIESCE, rr.events[1].ev);
    TEST_ASSERT_EQUAL(EvType::KEY_F1,        rr.events[2].ev);
}

void test_overflow_sets_truncated_and_keeps_history(void) {
    Event storage[2];
    RunReport rr;
    rr_init(rr, storage, 2);
    TEST_ASSERT_TRUE(rr_add(rr,  Event{0, EvType::ENUM,   Led::NONE, false}));
    TEST_ASSERT_TRUE(rr_add(rr,  Event{1, EvType::KEY_F1, Led::NONE, false}));
    TEST_ASSERT_FALSE(rr_add(rr, Event{2, EvType::KEY_F1, Led::NONE, false})); // full
    TEST_ASSERT_EQUAL_UINT32(2, rr.count);
    TEST_ASSERT_TRUE(rr.truncated);
    TEST_ASSERT_EQUAL(EvType::ENUM, rr.events[0].ev); // earliest preserved
}

void test_serialize_schema_and_ordering(void) {
    Event storage[8];
    RunReport rr;
    rr_init(rr, storage, 8);
    rr_set_meta(rr, "vostro-bench-01", "0.1.0+test", "vostro-bios-1.21.0",
                "POWERON", /*boot_id*/7, /*uptime*/1840, /*run_id*/42, /*f1*/true);
    rr_add(rr, Event{0,    EvType::ENUM,          Led::NONE,    false});
    rr_add(rr, Event{0,    EvType::RADIO_QUIESCE, Led::NONE,    false});
    rr_add(rr, Event{12,   EvType::KEY_F1,        Led::NONE,    false});
    rr_add(rr, Event{1450, EvType::LED_CHANGE,    Led::NUMLOCK, true});
    rr_add(rr, Event{8000, EvType::WINDOW_END,    Led::NONE,    false});
    rr.led_final = LedState{true, false, false};
    rr.wifi_rssi_dbm = -58;
    rr.wifi_disconnects = 0;

    char out[1024];
    size_t n = rr_serialize_json(rr, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);

    TEST_ASSERT_NOT_NULL(strstr(out, "\"schema\":\"femtokvm.run-report/0.2\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"events\":[[0,\"ENUM\"]"));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"bios_version\":\"vostro-bios-1.21.0\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"reset_reason\":\"POWERON\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"f1_enabled\":true"));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"run_id\":42"));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"boot_succeeded\":null"));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"RADIO_QUIESCE\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"NUMLOCK\""));
    // RADIO_QUIESCE must serialize before KEY_F1 (data proves the boundary)
    const char* q = strstr(out, "\"RADIO_QUIESCE\"");
    const char* f = strstr(out, "\"KEY_F1\"");
    TEST_ASSERT_NOT_NULL(q); TEST_ASSERT_NOT_NULL(f);
    TEST_ASSERT_TRUE(q < f);
}

void test_full_vostro_report_fits_wifiudp_datagram(void) {
    Event storage[44];
    RunReport rr;
    rr_init(rr, storage, 44);
    rr_set_meta(rr, "vostro-14-5480-bench-01", "0.1.0", "vostro-14-5480-bios-A04",
                "POWERON", /*boot_id*/26, /*uptime*/294, /*run_id*/414, /*f1*/true);
    rr_add(rr, Event{0, EvType::ENUM, Led::NONE, false});
    rr_add(rr, Event{0, EvType::RADIO_QUIESCE, Led::NONE, false});
    for (uint32_t i = 0; i < 40; ++i) {
        rr_add(rr, Event{250 + i * 200, EvType::KEY_F1, Led::NONE, false});
    }
    rr_add(rr, Event{8001, EvType::WINDOW_END, Led::NONE, false});
    rr_add(rr, Event{11002, EvType::SETTLE_END, Led::NONE, false});
    rr.led_final = LedState{false, false, false};
    rr.wifi_rssi_dbm = -47;
    rr.wifi_disconnects = 0;

    char out[2048];
    size_t n = rr_serialize_json(rr, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(1400, n + strlen("<134>femtokvm: "));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"SETTLE_END\""));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"boot_succeeded\":null"));
}

void test_f1_enabled_false_serializes(void) {
    Event storage[2];
    RunReport rr;
    rr_init(rr, storage, 2);
    rr_set_meta(rr, "d", "v", "b", "SW", 1, 0, 1, false);
    rr_add(rr, Event{0, EvType::ENUM, Led::NONE, false});
    char out[512];
    size_t n = rr_serialize_json(rr, out, sizeof(out));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr(out, "\"f1_enabled\":false"));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"reset_reason\":\"SW\""));
}

void test_serialize_overflow_returns_zero(void) {
    Event storage[2];
    RunReport rr;
    rr_init(rr, storage, 2);
    rr_set_meta(rr, "d", "v", "b", "SW", 1, 1, 1, false);
    rr_add(rr, Event{0, EvType::ENUM, Led::NONE, false});
    char tiny[16];
    TEST_ASSERT_EQUAL_UINT32(0, rr_serialize_json(rr, tiny, sizeof(tiny)));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_append_in_order_and_count);
    RUN_TEST(test_overflow_sets_truncated_and_keeps_history);
    RUN_TEST(test_serialize_schema_and_ordering);
    RUN_TEST(test_full_vostro_report_fits_wifiudp_datagram);
    RUN_TEST(test_f1_enabled_false_serializes);
    RUN_TEST(test_serialize_overflow_returns_zero);
    return UNITY_END();
}
