#include <unity.h>
#include <cstring>
#include "femtoscript.h"

static uint32_t g_now;
static uint8_t  g_keys[16];
static uint8_t  g_nkeys;
static char     g_reports[8][32];
static uint8_t  g_nrep;
static bool     g_hid;
static bool     g_numlock;

static uint32_t now_ms() { return g_now; }
static bool hid_ready() { return g_hid; }
static bool led_is(Led led, bool on) {
    if (led == Led::NUMLOCK) return g_numlock == on;
    return false;
}
static void press(uint8_t u) {
    if (g_nkeys < 16) g_keys[g_nkeys++] = u;
}
static void report(const char* l) {
    if (g_nrep < 8) {
        std::strncpy(g_reports[g_nrep], l ? l : "", 31);
        g_reports[g_nrep][31] = 0;
        g_nrep++;
    }
}

static FsHost host() {
    FsHost h{};
    h.now_ms = now_ms;
    h.hid_ready = hid_ready;
    h.led_is = led_is;
    h.press_usage = press;
    h.report = report;
    h.allow_string = false;
    return h;
}

static void reset_clock() {
    g_now = 0;
    g_nkeys = 0;
    g_nrep = 0;
    g_hid = true;
    g_numlock = false;
}

void test_parse_keys_and_delay() {
    const char* src =
        "REM FEMTOK_META_BEGIN\n"
        "REM operation: wake\n"
        "REM FEMTOK_META_END\n"
        "\n"
        "WAIT_FOR_HID_ENUM 1000\n"
        "REPORT_EVENT hid_ready\n"
        "DEFAULT_DELAY 50\n"
        "SPACE\n"
        "SHIFT\n";
    FsProgram p;
    char err[64] = {0};
    TEST_ASSERT_TRUE(fs_parse(src, std::strlen(src), p, err, sizeof err));
    TEST_ASSERT_EQUAL_UINT8(5, p.count);
    TEST_ASSERT_EQUAL(FsOp::WaitHidEnum, p.insns[0].op);
    TEST_ASSERT_EQUAL_UINT32(1000, p.insns[0].a);
    TEST_ASSERT_EQUAL(FsOp::ReportEvent, p.insns[1].op);
    TEST_ASSERT_EQUAL_STRING("hid_ready", p.insns[1].text);
    TEST_ASSERT_EQUAL(FsOp::DefaultDelay, p.insns[2].op);
    TEST_ASSERT_EQUAL(FsOp::Key, p.insns[3].op);
    TEST_ASSERT_EQUAL_UINT32(0x2C, p.insns[3].a);  // SPACE
    TEST_ASSERT_EQUAL(FsOp::Key, p.insns[4].op);
    TEST_ASSERT_EQUAL_UINT32(0xE1, p.insns[4].a);  // SHIFT
}

void test_unknown_command_skipped() {
    const char* src = "F1\nFUTURE_VERB 1\nENTER\n";
    FsProgram p;
    char err[64] = {0};
    TEST_ASSERT_TRUE(fs_parse(src, std::strlen(src), p, err, sizeof err));
    TEST_ASSERT_EQUAL_UINT8(2, p.count);
}

void test_exec_space_then_shift() {
    reset_clock();
    const char* src = "DEFAULT_DELAY 10\nSPACE\nSHIFT\n";
    FsProgram p;
    TEST_ASSERT_TRUE(fs_parse(src, std::strlen(src), p, nullptr, 0));
    FsExec ex;
    fs_exec_begin(ex, p);
    FsHost h = host();
    TEST_ASSERT_EQUAL(FsStatus::Running, fs_exec_tick(ex, h));  // DEFAULT_DELAY
    TEST_ASSERT_EQUAL(FsStatus::Running, fs_exec_tick(ex, h));  // SPACE + start delay
    TEST_ASSERT_EQUAL_UINT8(1, g_nkeys);
    TEST_ASSERT_EQUAL_UINT8(0x2C, g_keys[0]);
    g_now = 9;
    TEST_ASSERT_EQUAL(FsStatus::Running, fs_exec_tick(ex, h));  // still delaying
    TEST_ASSERT_EQUAL_UINT8(1, g_nkeys);
    g_now = 10;
    TEST_ASSERT_EQUAL(FsStatus::Running, fs_exec_tick(ex, h));  // delay done, next insn
    TEST_ASSERT_EQUAL(FsStatus::Running, fs_exec_tick(ex, h));  // SHIFT
    TEST_ASSERT_EQUAL_UINT8(2, g_nkeys);
    TEST_ASSERT_EQUAL_UINT8(0xE1, g_keys[1]);
    g_now = 20;
    TEST_ASSERT_EQUAL(FsStatus::Done, fs_exec_tick(ex, h));
}

void test_string_refused_without_channel() {
    reset_clock();
    const char* src = "STRING secret\n";
    FsProgram p;
    TEST_ASSERT_TRUE(fs_parse(src, std::strlen(src), p, nullptr, 0));
    FsExec ex;
    fs_exec_begin(ex, p);
    FsHost h = host();
    TEST_ASSERT_EQUAL(FsStatus::Error, fs_exec_tick(ex, h));
    TEST_ASSERT_EQUAL_UINT8(0, g_nkeys);
}

void test_wait_hid_already_ready() {
    reset_clock();
    g_hid = true;
    const char* src = "WAIT_FOR_HID_ENUM 5000\nSPACE\n";
    FsProgram p;
    TEST_ASSERT_TRUE(fs_parse(src, std::strlen(src), p, nullptr, 0));
    FsExec ex;
    fs_exec_begin(ex, p);
    FsHost h = host();
    TEST_ASSERT_EQUAL(FsStatus::Running, fs_exec_tick(ex, h));  // wait skipped
    TEST_ASSERT_EQUAL(FsStatus::Done, fs_exec_tick(ex, h));     // SPACE, no default delay
    TEST_ASSERT_EQUAL_UINT8(1, g_nkeys);
}

void test_wait_led_timeout_halts() {
    reset_clock();
    const char* src = "ON_TIMEOUT HALT\nWAIT_FOR_LED NUMLOCK ON 20\nSPACE\n";
    FsProgram p;
    TEST_ASSERT_TRUE(fs_parse(src, std::strlen(src), p, nullptr, 0));
    FsExec ex;
    fs_exec_begin(ex, p);
    FsHost h = host();
    fs_exec_tick(ex, h);  // ON_TIMEOUT
    fs_exec_tick(ex, h);  // start wait
    g_now = 20;
    TEST_ASSERT_EQUAL(FsStatus::Halted, fs_exec_tick(ex, h));
    TEST_ASSERT_EQUAL_UINT8(0, g_nkeys);
}

void test_crlf_and_f1_usage() {
    const char* src = "F1\r\nF12\r\n";
    FsProgram p;
    TEST_ASSERT_TRUE(fs_parse(src, std::strlen(src), p, nullptr, 0));
    TEST_ASSERT_EQUAL_UINT8(2, p.count);
    TEST_ASSERT_EQUAL_UINT32(0x3A, p.insns[0].a);
    TEST_ASSERT_EQUAL_UINT32(0x45, p.insns[1].a);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_parse_keys_and_delay);
    RUN_TEST(test_unknown_command_skipped);
    RUN_TEST(test_exec_space_then_shift);
    RUN_TEST(test_string_refused_without_channel);
    RUN_TEST(test_wait_hid_already_ready);
    RUN_TEST(test_wait_led_timeout_halts);
    RUN_TEST(test_crlf_and_f1_usage);
    return UNITY_END();
}
