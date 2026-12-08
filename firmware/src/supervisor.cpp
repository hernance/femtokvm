#include "supervisor.h"
#include "Arduino.h"
#include "USB.h"
#include "feature_config.h"
#include "diag.h"
#include "hid_kbd.h"
#include <LittleFS.h>
#if FEMTOK_CAP_LAN_RESCUE
#include "rescue_cdc.h"
#endif
// USBHIDKeyboard.h (pulled in via hid_kbd.h) defines `#define KEY_F1 0xC2`,
// which collides with the EvType::KEY_F1 enumerator declared in run_report.h.
// The supervisor only injects F1 via hid_kbd::pressF1() (which uses the raw
// TinyUSB HID_KEY_F1 internally), so it never needs the KEY_F1 macro. Undef it
// before run_report.h is pulled in (transitively via hid_monitor.h / femtoscript.h).
#ifdef KEY_F1
#undef KEY_F1
#endif
#include "hid_monitor.h"
#include "femtoscript.h"
#if FEMTOK_CAP_LAN_RESCUE
#include "cdc_arm_gate.h"
#include "rescue_config.h"
#endif
#include "net.h"
#if FEMTOK_CAP_WOL
#include "wol.h"
#endif
#include "persist.h"
#include "esp_task_wdt.h"
#include "run_report.h"
#include "liveness.h"
#if FEMTOK_STATUS_LED
#include "status_led_device.h"
#endif
#if FEMTOK_CAP_OTA
#include "ota.h"
#include <esp_ota_ops.h>
#endif

static const char* FW_VERSION = FEMTOK_BUILD_ID;   // build id from the resolver (run-report fw_version)
// Task-WDT timeout. Must exceed the worst-case NON-OTA tick() (LittleFS write + radio
// resume in FLUSH). OTA is carved out below (it blocks for minutes by design), so it does
// NOT bound this value. 30 s is generous for the non-OTA path.
static constexpr uint32_t WDT_TIMEOUT_S = 30;

enum class State { BOOT, WAIT_ENUM, INJECT, SETTLE, FLUSH, IDLE };
static State    g_state = State::BOOT;
static Config   g_cfg;
static bool     g_have_cfg = false;

// Event ring lives in PSRAM on device.
static const size_t EV_CAP = 512;
static Event*    g_events = nullptr;
static RunReport g_rr;

static volatile bool     g_enumerated = false;
static volatile uint32_t g_enum_millis = 0;  // device millis() at enum (written in USB callback)
static uint32_t g_phase_start = 0;     // millis() at current phase start
static uint32_t g_last_f1 = 0;
static uint32_t g_boot_id = 0;
static bool     g_quiesced = false;        // true once this run silenced the radio (FLUSH resumes only then)
static State    g_after_flush = State::IDLE;  // where FLUSH returns: IDLE after a real run, WAIT_ENUM after NO_ENUM
static bool g_saw_led_change = false;   // any host LED change observed this run
static bool g_inject_entered = false;   // cleared per-run for INJECT entry log
static char g_fs_src[4096];
static FsProgram g_fs_prog;
static FsExec g_fs_exec;
static bool g_fs_loaded = false;

static uint32_t fs_now_ms() { return millis(); }
static bool fs_hid_ready() { return g_enumerated; }
static bool fs_led_is(Led led, bool on) {
    LedState s = hid_monitor::current();
    if (led == Led::NUMLOCK) return s.numlock == on;
    if (led == Led::CAPSLOCK) return s.capslock == on;
    if (led == Led::SCROLLLOCK) return s.scrolllock == on;
    return false;
}
static void fs_press(uint8_t usage) {
    if (!(g_have_cfg && g_cfg.f1_enabled)) return;
    hid_kbd::pressUsage(usage);
    uint32_t t = millis() - g_enum_millis;
    EvType ev = (usage == 0x3A) ? EvType::KEY_F1 : EvType::KEY_SENT;
    rr_add(g_rr, Event{t, ev, Led::NONE, false});
}
static void fs_report(const char* label) {
    uint32_t t = millis() - g_enum_millis;
    rr_add(g_rr, Event{t, EvType::REPORT_EVENT, Led::NONE, false});
    FEMTOK_DIAGF("[femtoscript] REPORT_EVENT %s\n", label ? label : "");
}

// SF-7: an OTA-flashed image self-validates only after it proves healthy.
static bool g_completed_real_run = false;
static bool g_image_marked_valid = false;

#if FEMTOK_CAP_OTA
struct OtaHealth {
    bool     config_ok  = false;
    bool     fs_ok      = false;
    bool     wifi_ok    = false;
    bool     soak_ok    = false;
    uint32_t soak_start = 0;
    bool     needs_proof = false;  // running image is PENDING_VERIFY: must prove health this boot
    static constexpr uint32_t SOAK_MS = 5u * 60u * 1000u;
    // usb_ok is deliberately NOT part of all(): USB enumeration proves the HOST is powered, not
    // that THIS firmware image is healthy. A WoL-only node (or a Vostro that stays off) is a
    // perfectly healthy image that never enumerates — requiring usb_ok would wedge the health
    // gate forever and, if bootloader rollback were ever enabled, revert a good image. Health =
    // config + fs + a proven WiFi uplink (OTA's own channel) + soak. (FN-1 fix, Step 5.)
    bool all() const { return config_ok && fs_ok && wifi_ok && soak_ok; }
};
static OtaHealth g_ota_health;
#endif

// Last serialized run-report, held for delivery. A real run quiesces the radio, so at
// FLUSH time WiFi has NOT re-associated yet (reconnect takes seconds) — sending syslog
// there always no-ops and the report is lost over the wire. Instead we stash it and let
// tick() send it once net::connected(). Best-effort: the durable log keeps every report;
// only the most recent pending one is retried (a new run overwrites an unsent one).
static char     g_report_buf[8192];
static bool     g_report_pending = false;
static uint32_t g_last_pending_log = 0;

#if FEMTOK_CAP_SYSLOG
// Periodic liveness-beat state (opt-in, separate from the per-run report).
static char     g_liveness_buf[384];  // headroom for a full-SHA build_id (release/PLATFORM_REF)
static uint32_t g_last_liveness = 0;
#endif

#if FEMTOK_CAP_OTA
static bool ota_should_abort() { return g_enumerated; }

// ota::maybe_check does a blocking, non-abort-pollable http.GET() + download
// loop that can hold tick() for minutes (ota.cpp:23-25,143,215). Unsubscribe
// the loop from the WDT for its duration so it cannot false-reset mid-OTA;
// OTA's own timeout/rollback handles a stuck download.
static void ota_check_unwatched(uint32_t now) {
    esp_task_wdt_delete(NULL);
    if (g_have_cfg) ota::maybe_check(now, net::connected(), ota_should_abort);
    esp_task_wdt_add(NULL);
}

// SF-7 / Step 5: self-validate an OTA-flashed image only after it proves healthy.
// Called from BOTH IDLE and WAIT_ENUM so a node whose host never enumerates (WoL-only, or a
// powered-off target that keeps us in WAIT_ENUM) can still validate its own image (FN-1: the
// gate must advance independently of USB enumeration).
//
// SCOPE (honest): with the current Arduino `Update.end(true)` path, bootloader rollback is
// INERT and an applied image boots straight to VALID (never PENDING_VERIFY) — so needs_proof
// stays false and this gate is effectively DORMANT today. It is the prerequisite that must be
// correct BEFORE rollback is enabled: once a future apply uses
// esp_ota_set_boot_partition + the PENDING_VERIFY cycle, a fresh candidate boots PENDING_VERIFY
// and this gate is what prevents a healthy image from being reverted on a transient early reset.
static void ota_try_self_validate(uint32_t now) {
    // Nothing to do unless THIS image is the unproven candidate. A VALID (or non-rollback)
    // partition is already proven by the OTA subsystem — the IDF partition state is the latch,
    // bound to the real image, so there is no NVS seq to alias (fixes the critical heredado-latch
    // hole). g_image_marked_valid guards against repeating the work within a boot.
    if (!g_ota_health.needs_proof || g_image_marked_valid) return;

    // A proven WiFi uplink is sticky once seen (OTA's own channel).
    if (!g_ota_health.wifi_ok && net::connected()) g_ota_health.wifi_ok = true;
    if (!g_ota_health.soak_ok &&
            g_ota_health.config_ok && g_ota_health.fs_ok && g_ota_health.wifi_ok) {
        if (g_ota_health.soak_start == 0) g_ota_health.soak_start = now;
        if (now - g_ota_health.soak_start >= OtaHealth::SOAK_MS)
            g_ota_health.soak_ok = true;
    }

    // all() (config+fs+wifi+soak) is the full proof. A completed real run only short-circuits
    // the SOAK sub-wait — config/fs/wifi stay mandatory (a run can complete with an error or a
    // failed report append, so it never alone proves image health). So: config+fs+wifi are
    // ALWAYS required; only the soak component may be satisfied early by a completed run.
    bool soak_met = g_ota_health.soak_ok || g_completed_real_run;
    bool ready = g_ota_health.config_ok && g_ota_health.fs_ok &&
                 g_ota_health.wifi_ok && soak_met;
    if (!ready) return;

    // Commit order: clear the pending-seq rollback marker FIRST, then mark the image valid.
    // This picks the benign failure mode over the harmful one for the mid-write reset case:
    //  - clear-first (this order): a reset after clear / before mark means next boot sees
    //    pending==0, so ota::begin() does NOT mis-quarantine the just-proved image as a
    //    rollback (benign: at worst a REAL rollback in that window goes UN-AUDITED — we lose a
    //    log line, not the good image).
    //  - mark-first (rejected): the same reset leaves pending>0 with a now-VALID image, and
    //    ota::begin() can mis-read a stale invalid partition as a rollback of the image we just
    //    validated (harmful: quarantines a good image).
    // Residual, KNOWN limitation (dormant while rollback is inert): neither order fully closes
    // the two-write window — with rollback ENABLED, a reset between clear and mark lets IDF abort
    // this candidate (PENDING_VERIFY -> ABORTED, boots the previous image) WITHOUT this code
    // auditing it. Closing that needs a crash-safe third state that retains the candidate
    // identity until mark/clear reconcile — that belongs to the apply-path rewrite,
    // not this gate. We accept the un-audited-rollback window here
    // because losing a log line is strictly less harmful than reverting a healthy image.
    uint32_t pend = persist::ota_pending_seq();
    if (pend != 0 && !persist::set_ota_pending_seq(0)) {
        FEMTOK_DIAGLN("[supervisor] OTA self-validate: pending-seq clear failed; retry next tick");
        return;   // do not mark valid on a stale marker we could not clear
    }
    if (!ota::mark_running_image_valid()) {
        FEMTOK_DIAGLN("[supervisor] OTA self-validate: mark-valid did not confirm; will retry");
        return;   // same-boot retry; a reset here with rollback enabled is the known window above
    }
    g_ota_health.needs_proof = false;
    g_image_marked_valid = true;
    FEMTOK_DIAGLN("[supervisor] OTA running image self-validated (healthy)");
}
#endif

static void onUsbEnum(void*, esp_event_base_t base, int32_t id, void*) {
    if (base == ARDUINO_USB_EVENTS && id == ARDUINO_USB_STARTED_EVENT) {
        g_enum_millis = millis();
        g_enumerated = true;     // supervisor picks this up; no radio ops here
    }
}

static void onLed(LedState s) {
    if (g_state != State::INJECT && g_state != State::SETTLE) return;
    g_saw_led_change = true;
    uint32_t t = millis() - g_enum_millis;
    // record each changed lamp; numlock shown, extend as needed
    rr_add(g_rr, Event{t, EvType::LED_CHANGE, Led::NUMLOCK, s.numlock});
}

void supervisor::begin() {
    Serial.begin(115200);
    FEMTOK_DIAGLN("[supervisor] boot");
    persist::begin();
    g_fs_loaded = false;
    {
        File f = LittleFS.open("/recipe.femto", "r");
        if (f) {
            size_t n = f.readBytes(g_fs_src, sizeof(g_fs_src) - 1);
            g_fs_src[n] = 0;
            f.close();
            char err[64];
            g_fs_loaded = fs_parse(g_fs_src, n, g_fs_prog, err, sizeof err);
            if (g_fs_loaded) {
                FEMTOK_DIAGF("[supervisor] recipe loaded insns=%u\n",
                             (unsigned)g_fs_prog.count);
            } else {
                FEMTOK_DIAGF("[supervisor] recipe parse failed: %s\n", err);
            }
        }
    }
    g_boot_id = persist::next_boot_id();
#if FEMTOK_CAP_OTA
    {   // Detect if WE are the new OTA candidate pending health verification.
        const esp_partition_t* run = esp_ota_get_running_partition();
        esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
        esp_err_t rc = esp_ota_get_state_partition(run, &st);
        if (rc == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
            ota::set_led_state(ota::OtaLedState::PENDING_VERIFY);
            g_ota_health.needs_proof = true;   // this image must prove health before self-validating
            FEMTOK_DIAGLN("[supervisor] OTA candidate boot: PENDING_VERIFY");
        }
        // Any OTHER readable state (VALID, or a non-rollback partition) means the running image
        // is already validated by the OTA subsystem itself — the IDF partition state IS the
        // per-image proof latch, bound to the real running image (no NVS seq-aliasing). We do
        // not re-run the soak/wifi window for it (FN-2/FN-3: a reset cannot rewind a proof the
        // bootloader already holds). needs_proof stays false -> IDLE/WAIT_ENUM skip validation.
    }
#endif
    g_have_cfg = persist::load_config(g_cfg);
    // Disable F1 injection after software-initiated resets (OTA, crash, watchdog).
    // After OTA or crash, the host may already be running Linux — injecting F1
    // during the login prompt produces spurious 'A' characters on the serial console.
    // Physical resets (POWERON, external reset pin, brownout) are safe: they imply
    // a hardware power cycle or developer action, not a running host.
    // The override is in-memory only; config.json is not modified.
    if (g_have_cfg && g_cfg.f1_enabled) {
        const char* rr = persist::reset_reason();
        bool soft = strcmp(rr, "SW") == 0 ||
                    strcmp(rr, "PANIC") == 0 ||
                    strcmp(rr, "WDT") == 0;
        if (soft) {
            g_cfg.f1_enabled = false;
            FEMTOK_DIAGLN("[supervisor] F1 disabled: software reset (OTA/crash)");
        }
    }
    FEMTOK_DIAGF("[supervisor] reset_reason=%s f1_enabled=%u\n",
                 persist::reset_reason(),
                 (g_have_cfg && g_cfg.f1_enabled) ? 1 : 0);
#if FEMTOK_CAP_OTA
    g_ota_health.config_ok = g_have_cfg;
    g_ota_health.fs_ok     = persist::append_durable_selftest();
    if (!g_ota_health.fs_ok)
        FEMTOK_DIAGLN("[supervisor] OTA fs_ok=false — LittleFS selftest failed, image cannot be marked valid");
#endif
    FEMTOK_DIAGF(
        "[supervisor] config loaded=%u device=%s syslog=%s:%u enabled=%u enum_timeout_ms=%lu\n",
        g_have_cfg ? 1 : 0,
        g_have_cfg ? g_cfg.device_label : "unconfigured",
        g_have_cfg ? g_cfg.syslog_host : "",
        g_have_cfg ? (unsigned)g_cfg.syslog_port : 0,
        (g_have_cfg && g_cfg.syslog_enabled) ? 1 : 0,
        g_have_cfg ? (unsigned long)g_cfg.enum_timeout_ms : 0);

    g_events = (Event*)ps_malloc(sizeof(Event) * EV_CAP);
    if (!g_events) g_events = (Event*)malloc(sizeof(Event) * EV_CAP);

    hid_kbd::begin();
    hid_monitor::begin(onLed);
#if FEMTOK_CAP_LAN_RESCUE
    cdc_arm_gate::begin(rescue_config::PORT, "", rescue_config::ARM_WINDOW_MS);
    rescue_cdc::begin();
#endif
    USB.productName("FemtoKVM " FEMTOK_BUILD_ID);   // local build-id readout via lsusb iProduct
    USB.onEvent(onUsbEnum);
    USB.begin();

#if FEMTOK_CAP_WIFI
    if (g_have_cfg) net::begin(g_cfg.wifi_ssid, g_cfg.wifi_pass);
#endif
#if FEMTOK_CAP_WOL
    if (g_have_cfg) wol::begin(g_cfg);
#endif
#if FEMTOK_CAP_OTA
    if (g_have_cfg) ota::begin(g_cfg);
#endif
#if FEMTOK_STATUS_LED
    {
        int cfg_gpio = g_have_cfg ? g_cfg.status_led_gpio : -1;
        uint8_t br = g_have_cfg ? g_cfg.status_led_brightness
                                : status_led::DEFAULT_BRIGHTNESS;
        bool probe = g_have_cfg ? g_cfg.status_led_probe : false;
        int gpio = status_led::resolve_gpio(cfg_gpio, FEMTOK_STATUS_LED_GPIO);
        status_led_device::begin(gpio, br, probe,
                                 (RunOutcome)persist::get_last_outcome());
    }
#endif
    // Self-recovery: a hung loop trips the task-WDT and resets. reset_reason then reads
    // "WDT" (persist.cpp), F1 stays disabled on that boot (begin() soft-reset guard), and
    // the next liveness-beat after reboot carries reset_reason=WDT so the operator sees it.
    // New IDF API (struct config). Arduino usually already initialized the TWDT, so
    // esp_task_wdt_init() may return ESP_ERR_INVALID_STATE — then reconfigure instead.
    esp_task_wdt_config_t wdt_cfg = {
        .timeout_ms = WDT_TIMEOUT_S * 1000U,
        .idle_core_mask = 0,
        .trigger_panic = true,  // reset on timeout
    };
    if (esp_task_wdt_init(&wdt_cfg) != ESP_OK) {
        esp_task_wdt_reconfigure(&wdt_cfg);
    }
    esp_task_wdt_add(NULL);                  // subscribe the loopTask (this task)
    FEMTOK_DIAGF("[supervisor] task-WDT armed timeout=%us\n", (unsigned)WDT_TIMEOUT_S);
    g_state = State::WAIT_ENUM;
    g_phase_start = millis();
    FEMTOK_DIAGLN("[supervisor] state=WAIT_ENUM");
}

static void start_run() {
    // A host may have re-enumerated after an interrupted report. Always begin
    // from an explicit all-keys-up state before deciding whether to inject.
    hid_kbd::releaseAll();
    g_saw_led_change = false;
    g_inject_entered = false;
    uint32_t run_id = persist::next_run_id();
    rr_init(g_rr, g_events, EV_CAP);
    rr_set_meta(g_rr, g_have_cfg ? g_cfg.device_label : "unconfigured",
                FW_VERSION, g_have_cfg ? g_cfg.bios_version : "unknown",
                persist::reset_reason(), g_boot_id,
                g_enum_millis /* uptime at enum */, run_id,
                g_have_cfg && g_cfg.f1_enabled);
    rr_add(g_rr, Event{0, EvType::ENUM, Led::NONE, false});
    g_rr.wifi_rssi_dbm = net::rssi();   // sample while radio is still up (pre-quiesce)
    FEMTOK_DIAGF("[supervisor] start_run run_id=%lu rssi=%ld net=%s\n",
                 (unsigned long)run_id, (long)g_rr.wifi_rssi_dbm,
                 net::status_name());
#if FEMTOK_RECIPE_DELL_VOSTRO_14_5480_F1_SKIP
    // FIRST action after enum, before any F1: silence the radio. Done here in the
    // supervisor (not the USB mount callback) on purpose — quiesce() may block ~10ms on
    // WiFi.disconnect, which is unsafe in the callback context right after mount.
    net::quiesce();
    g_quiesced = true;
    rr_add(g_rr, Event{0, EvType::RADIO_QUIESCE, Led::NONE, false});
#endif
    g_after_flush = State::IDLE;        // a real run ends back in IDLE
}

void supervisor::tick() {
    uint32_t now = millis();
    esp_task_wdt_reset();   // feed the loop watchdog every tick

#if FEMTOK_STATUS_LED
    status_led_device::tick();
#if FEMTOK_CAP_OTA
    status_led_device::set_ota_state(ota::led_state());
#endif
#endif

#if FEMTOK_CAP_LAN_RESCUE
    rescue_cdc::tick();
#endif
#if FEMTOK_CAP_WOL
    wol::tick();
#endif

    // Deliver a run-report that was held while the radio was down. Post-quiesce reconnect
    // takes seconds, so this fires a few loop iterations after FLUSH once WiFi is back.
    if (g_report_pending && g_have_cfg) {
        if (net::connected()) {
            FEMTOK_DIAGF("[supervisor] pending report send net=%s\n",
                         net::status_name());
            if (net::syslog_send(g_cfg.syslog_host, g_cfg.syslog_port,
                                 g_cfg.syslog_enabled, g_report_buf)) {
                g_report_pending = false;
                FEMTOK_DIAGLN("[supervisor] pending report sent");
            } else {
                FEMTOK_DIAGLN(
                    "[supervisor] pending report send failed, will retry");
            }
        } else if (now - g_last_pending_log >= 1000) {
            FEMTOK_DIAGF(
                "[supervisor] pending report waiting: !connected net=%s\n",
                net::status_name());
            g_last_pending_log = now;
        }
    }

#if FEMTOK_CAP_SYSLOG
    // Periodic liveness-beat: a compact "I'm alive" pushed to the operator's OWN syslog
    // even when there are no runs, so absence-of-beat = dead/hung (operator's log tooling
    // alerts; not our job). Gated on net::connected(), which is false during a run's radio
    // quiesce — so a beat that comes due mid-run is naturally deferred to the next time the
    // radio is back, no separate buffering needed.
    if (g_have_cfg && g_cfg.syslog_enabled && g_cfg.liveness_interval_ms > 0 &&
            now - g_last_liveness >= g_cfg.liveness_interval_ms) {
        if (net::connected()) {
            LivenessBeat b{};
            b.device_label  = g_cfg.device_label;
            b.build_id      = FW_VERSION;
            b.reset_reason  = persist::reset_reason();
            b.boot_id       = g_boot_id;
            b.uptime_ms     = now;
            b.last_outcome  = persist::get_last_outcome();
            b.wifi_rssi_dbm = net::rssi();
            size_t n = liveness_serialize_json(b, g_liveness_buf, sizeof(g_liveness_buf));
            if (n > 0 && net::syslog_send(g_cfg.syslog_host, g_cfg.syslog_port,
                                          g_cfg.syslog_enabled, g_liveness_buf)) {
                g_last_liveness = now;
                FEMTOK_DIAGF("[supervisor] liveness-beat sent bytes=%u\n", (unsigned)n);
            }
            // send failed => g_last_liveness unchanged => retried next ticks
        }
        // not connected => leave g_last_liveness; retry once the radio is back
    }
#endif

    switch (g_state) {
        case State::WAIT_ENUM:
            if (g_enumerated) {
                start_run();
                g_last_f1 = 0;
                g_state = State::INJECT;
            // enum_timeout_ms == 0 => NO_ENUM timeout disabled (same "0 = off" pattern as
            // liveness_interval_ms). A WoL-only node never enumerates USB: without this it
            // would loop NO_ENUM -> FLUSH -> WAIT_ENUM every 120 s forever, burning a /runs.log
            // report and an NVS run_id on each pass.
            } else if (g_have_cfg && g_cfg.enum_timeout_ms > 0 &&
                       now - g_phase_start > g_cfg.enum_timeout_ms) {
                uint32_t run_id = persist::next_run_id();
                rr_init(g_rr, g_events, EV_CAP);
                rr_set_meta(g_rr, g_cfg.device_label, FW_VERSION, g_cfg.bios_version,
                            persist::reset_reason(), g_boot_id, 0 /* no enum occurred */,
                            run_id, g_cfg.f1_enabled);
                rr_add(g_rr, Event{0, EvType::NO_ENUM, Led::NONE, false});
                g_rr.wifi_rssi_dbm = net::rssi();   // radio still up (we only quiesce on enum)
                FEMTOK_DIAGF("[supervisor] no_enum timeout rssi=%ld net=%s\n",
                             (long)g_rr.wifi_rssi_dbm, net::status_name());
                g_after_flush = State::WAIT_ENUM;   // re-arm the NO_ENUM timeout (separate from the syslog liveness-beat)
                g_state = State::FLUSH;
            }
#if FEMTOK_CAP_OTA
            // A host that never enumerates stays in WAIT_ENUM, so self-validation must run here
            // too (FN-1: validate independently of USB enum). The OTA *check* stays gated to the
            // always-on class (enum_timeout==0) as before.
            ota_try_self_validate(now);
            if (g_have_cfg && g_cfg.enum_timeout_ms == 0) ota_check_unwatched(now);
#endif
            break;

        case State::INJECT: {
            uint32_t t = now - g_enum_millis;
#if FEMTOK_RECIPE_DELL_VOSTRO_14_5480_F1_SKIP
            if (!g_inject_entered) {
                g_inject_entered = true;
                FEMTOK_DIAGF("[supervisor] INJECT f1=%u win=%lu-%lu@%lu ms\n",
                             g_cfg.f1_enabled ? 1 : 0,
                             (unsigned long)g_cfg.f1_window_start_ms,
                             (unsigned long)g_cfg.f1_window_end_ms,
                             (unsigned long)g_cfg.f1_interkey_ms);
            }
            if (g_cfg.f1_enabled &&
                    t >= g_cfg.f1_window_start_ms && t <= g_cfg.f1_window_end_ms) {
                if (now - g_last_f1 >= g_cfg.f1_interkey_ms) {
                    hid_kbd::pressF1();
                    rr_add(g_rr, Event{t, EvType::KEY_F1, Led::NONE, false});
                    FEMTOK_DIAGF("[supervisor] F1 t=%lu ms\n", (unsigned long)t);
                    g_last_f1 = now;
                }
            }
            if (g_cfg.f1_enabled && g_cfg.f1_window2_end_ms > 0 &&
                    t >= g_cfg.f1_window2_start_ms && t <= g_cfg.f1_window2_end_ms) {
                if (now - g_last_f1 >= g_cfg.f1_window2_interkey_ms) {
                    hid_kbd::pressF1();
                    rr_add(g_rr, Event{t, EvType::KEY_F1, Led::NONE, false});
                    g_last_f1 = now;
                }
            }
            {
                uint32_t inject_end = g_cfg.f1_window_end_ms;
                if (g_cfg.f1_window2_end_ms > inject_end) inject_end = g_cfg.f1_window2_end_ms;
                if (!g_cfg.f1_enabled || t > inject_end) {
                    hid_kbd::releaseAll();
                    rr_add(g_rr, Event{t, EvType::WINDOW_END, Led::NONE, false});
                    g_phase_start = now;
                    g_state = State::SETTLE;
                }
            }
#else
            if (g_fs_loaded) {
                if (!g_inject_entered) {
                    g_inject_entered = true;
                    fs_exec_begin(g_fs_exec, g_fs_prog);
                    FEMTOK_DIAGF("[supervisor] INJECT femtoscript insns=%u hid=%u\n",
                                 (unsigned)g_fs_prog.count,
                                 (g_have_cfg && g_cfg.f1_enabled) ? 1 : 0);
                }
                FsHost h{};
                h.now_ms = fs_now_ms;
                h.hid_ready = fs_hid_ready;
                h.led_is = fs_led_is;
                h.press_usage = fs_press;
                h.report = fs_report;
                h.allow_string = false;
                FsStatus st = fs_exec_tick(g_fs_exec, h);
                if (st != FsStatus::Running) {
                    hid_kbd::releaseAll();
                    rr_add(g_rr, Event{t, EvType::WINDOW_END, Led::NONE, false});
                    if (st == FsStatus::Halted || st == FsStatus::Error)
                        rr_add(g_rr, Event{t, EvType::TIMEOUT, Led::NONE, false});
                    g_phase_start = now;
                    g_state = State::SETTLE;
                }
            } else {
                rr_add(g_rr, Event{t, EvType::WINDOW_END, Led::NONE, false});
                g_phase_start = now;
                g_state = State::SETTLE;
            }
#endif
            break;
        }

        case State::SETTLE:
            if (now - g_phase_start > g_cfg.settle_ms) {
                rr_add(g_rr, Event{now - g_enum_millis, EvType::SETTLE_END, Led::NONE, false});
                g_state = State::FLUSH;
            }
            break;

        case State::FLUSH: {
            g_rr.led_final = hid_monitor::current();
            if (g_quiesced) {
                FEMTOK_DIAGLN("[supervisor] flush: resume radio");
                net::resume();
                g_quiesced = false;
            }  // only resume if this run quiesced
            g_rr.wifi_disconnects = net::disconnect_count();
            size_t n = rr_serialize_json(g_rr, g_report_buf, sizeof(g_report_buf));
            if (n > 0) {
                persist::append_durable(g_report_buf);
#if FEMTOK_DEV_DIAGNOSTICS
                Serial.println(g_report_buf);
#endif
                // Hold for delivery: the radio just resumed and is not associated yet, so
                // sending now would no-op. tick() ships it once net::connected().
                g_report_pending =
                    FEMTOK_CAP_SYSLOG && g_have_cfg && g_cfg.syslog_enabled;
                g_last_pending_log = 0;
                FEMTOK_DIAGF(
                    "[supervisor] report pending=%u bytes=%u net=%s next_state=%s\n",
                    g_report_pending ? 1 : 0, (unsigned)n,
                    net::status_name(),
                    g_after_flush == State::IDLE ? "IDLE" : "WAIT_ENUM");
            }
#if FEMTOK_STATUS_LED
            {
                // The LED reflects whether the device did its job, not whether we
                // caught a (weak, usually-absent) NumLock echo. A run that enumerated
                // and injected as configured = OK (green). Only NO_ENUM — the host
                // never enumerated us, so we could not inject at all — is FAILED (red).
                // The NumLock weak-confirmation still lives in the run report
                // (LED_CHANGE events + led_final), never in the alarm LED color.
                RunOutcome oc =
                    (g_after_flush == State::WAIT_ENUM) ? RunOutcome::FAILED  // NO_ENUM
                                                        : RunOutcome::OK;
                persist::set_last_outcome((uint8_t)oc);
                status_led_device::set_outcome(oc);
            }
#endif
            g_enumerated = false;
            g_phase_start = now;          // re-arms the WAIT_ENUM timeout if we return there
            if (g_after_flush == State::IDLE) g_completed_real_run = true;
            g_state = g_after_flush;      // IDLE after a real run; WAIT_ENUM after NO_ENUM
            break;
        }

        case State::IDLE:
            // WiFi serviced by the stack; wait for the next Vostro cold boot.
            if (g_enumerated) { start_run(); g_last_f1 = 0; g_state = State::INJECT; }
#if FEMTOK_CAP_OTA
            ota_try_self_validate(now);
            ota_check_unwatched(now);
#endif
            break;

        case State::BOOT: break; // unreachable after begin()
    }
}
