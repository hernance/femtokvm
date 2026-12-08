#include "persist.h"
#include <Arduino.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <esp_system.h>

static Preferences g_prefs;
static const char* DURABLE = "/runs.log";
static const size_t DURABLE_CAP = 256 * 1024;   // 256 KB cap; drop-oldest if exceeded

void persist::begin() {
    g_prefs.begin("femtokvm", false);
    LittleFS.begin(true);   // format on first mount
}

uint32_t persist::next_boot_id() {
    uint32_t id = g_prefs.getUInt("boot_id", 0) + 1;
    g_prefs.putUInt("boot_id", id);
    return id;
}

uint32_t persist::next_run_id() {
    uint32_t id = g_prefs.getUInt("run_id", 0) + 1;
    g_prefs.putUInt("run_id", id);
    return id;
}

uint32_t persist::ota_seen_seq() {
    return g_prefs.getUInt("ota_seq", 0);
}

bool persist::set_ota_seen_seq(uint32_t seq) {
    // putUInt returns the bytes written (0 on failure). Surface failure so the
    // caller can audit it: a silently-lost write leaves the replay floor stale.
    return g_prefs.putUInt("ota_seq", seq) == sizeof(uint32_t);
}

uint32_t persist::ota_pending_seq() {
    return g_prefs.getUInt("ota_pend", 0);
}

bool persist::set_ota_pending_seq(uint32_t seq) {
    return g_prefs.putUInt("ota_pend", seq) == sizeof(uint32_t);
}

uint32_t persist::ota_quarantine_seq() {
    return g_prefs.getUInt("ota_qseq", 0);
}

bool persist::set_ota_quarantine_seq(uint32_t seq) {
    return g_prefs.putUInt("ota_qseq", seq) == sizeof(uint32_t);
}

const char* persist::reset_reason() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON:  return "POWERON";
        case ESP_RST_SW:       return "SW";
        case ESP_RST_PANIC:    return "PANIC";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:      return "WDT";
        case ESP_RST_BROWNOUT: return "BROWNOUT";
        case ESP_RST_DEEPSLEEP:return "DEEPSLEEP";
        default:               return "OTHER";
    }
}

bool persist::load_config(Config& out) {
    File f = LittleFS.open("/config.json", "r");
    if (!f) return false;
    String s = f.readString();
    f.close();
    return config_parse(s.c_str(), out);
}

void persist::append_durable(const char* json_line) {
    if (LittleFS.exists(DURABLE)) {
        File chk = LittleFS.open(DURABLE, "r");
        size_t sz = chk ? chk.size() : 0;
        if (chk) chk.close();
        if (sz > DURABLE_CAP) {
            // simplest drop-oldest: wipe the whole log. Logged, never silent —
            // pull the durable log before this fires if you need full history.
            Serial.printf("[persist] durable log full (%u bytes > cap), rotating (history dropped)\n",
                          (unsigned)sz);
            LittleFS.remove(DURABLE);
        }
    }
    File f = LittleFS.open(DURABLE, "a");
    if (!f) return;
    f.println(json_line);
    f.close();
}

bool persist::append_durable_selftest() {
    File f = LittleFS.open(DURABLE, "a");
    if (!f) return false;
    int n = f.println("{\"schema\":\"femtokvm.selftest/1\"}");
    f.close();
    return n > 0;
}

void persist::set_last_outcome(uint8_t outcome) {
    g_prefs.putUChar("last_outcome", outcome);
}

uint8_t persist::get_last_outcome() {
    return g_prefs.getUChar("last_outcome", 0);  // 0 = RunOutcome::NONE
}
