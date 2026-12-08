#include "ota.h"
#include <Arduino.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <ArduinoJson.h>
#include <cstring>

#include "ota_manifest.h"
#include "sha256.h"
#include "persist.h"
#include "net.h"
#include "diag.h"
#if FEMTOK_CAP_LAN_RESCUE
#include "cdc_arm_gate.h"
#endif

// SF-4: hard cap on the untrusted manifest body read before parsing.
static const size_t   OTA_MANIFEST_MAX = 2048;
// B-3 (preemption): the OTA check runs on the supervisor's single thread, so any
// blocking HTTP delays servicing a Vostro cold-boot enum (the F1 window). The
// read loops poll should_abort() and bail fast, but the TCP/TLS connect + the
// request/response-header wait inside http.GET() are OPAQUE — not abort-pollable.
// We BOUND that opaque window with short timeouts rather than pretend it is
// interruptible. Worst-case opaque block ~= CONNECT + TIMEOUT. The OTA server is
// LAN-local so these never fire in practice; they cap the hung/slow-server case.
static const uint32_t HTTP_CONNECT_MS  = 2000;    // opaque: TCP/TLS connect
static const uint32_t HTTP_TIMEOUT_MS  = 4000;    // opaque: header wait; also read-stall bound
static const uint32_t DL_STALL_MS      = 15000;   // give up if no bytes for this long
static const size_t   FETCH_ABORTED    = SIZE_MAX; // fetch_manifest: enum pre-empted, bail clean

static const Config* g_cfg = nullptr;
static uint32_t      g_last_check = 0;
static bool          g_first_check = true;
static ota::OtaLedState g_led_state = ota::OtaLedState::IDLE;

// ---- audit (B-1/ADR-015 append-only) — secrets NEVER appear here (SF-5) ----
static void audit(const char* event, uint32_t seq, const char* version,
                  const char* detail, uint32_t now_ms) {
    JsonDocument doc;
    doc["schema"]        = "femtokvm.ota-event/1";
    doc["fw"]            = FEMTOK_FW_SEMVER;
    doc["uptime_ms"]     = now_ms;
    doc["event"]         = event;
    if (seq)     doc["seq"]     = seq;
    if (version) doc["version"] = version;   // ArduinoJson escapes manifest-controlled text
    if (detail)  doc["detail"]  = detail;
    char line[512];
    size_t n = serializeJson(doc, line, sizeof(line));
    if (n == 0 || n >= sizeof(line)) return;
    persist::append_durable(line);
    if (g_cfg)
        net::syslog_send(g_cfg->syslog_host, g_cfg->syslog_port,
                         g_cfg->syslog_enabled, line);
    FEMTOK_DIAGLN(line);
}

static bool is_armed() {
#if FEMTOK_CAP_LAN_RESCUE
    // Shared with the rescue console ARM gate: the same femtokvm-console-arm PSK
    // command (over USB CDC) arms both rescue and OTA. No GPIO needed.
    return cdc_arm_gate::armed();
#else
    // arm_gpio < 0 => gate disabled => NEVER armed => never flashes (fail-safe).
    if (!g_cfg || g_cfg->arm_gpio < 0) return false;
    int level = digitalRead(g_cfg->arm_gpio);
    return g_cfg->ota_arm_active_high ? (level == HIGH) : (level == LOW);
#endif
}

void ota::begin(const Config& cfg) {
    g_cfg = &cfg;

    // Rollback detection: if a pending seq was set before restart and we are NOT
    // running in PENDING_VERIFY state, the bootloader rolled us back.
    {
        const esp_partition_t* run = esp_ota_get_running_partition();
        esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
        esp_err_t rc = esp_ota_get_state_partition(run, &st);
        uint32_t pending = persist::ota_pending_seq();

        // Only check for rollback if the partition state is readable (OTA slot).
        // On a factory/single-app partition rc != ESP_OK; leave pending_seq untouched.
        if (rc == ESP_OK && pending > 0 && st != ESP_OTA_IMG_PENDING_VERIFY) {
            // A non-PENDING_VERIFY boot consumes the pending marker either way, but it
            // only means a ROLLBACK when the bootloader actually condemned a candidate
            // (esp_ota_get_last_invalid_partition() != null). With bootloader rollback
            // DISABLED, an applied image boots straight to VALID — never PENDING_VERIFY —
            // which is a successful apply, NOT a rollback. Guard against that false
            // positive so a healthy OTA does not log a scary OTA_ROLLBACK and quarantine
            // its own seq.
            if (esp_ota_get_last_invalid_partition() != nullptr) {
                persist::set_ota_quarantine_seq(pending);
                audit("OTA_ROLLBACK", pending, nullptr,
                      "bootloader rolled back candidate; seq quarantined", millis());
                g_led_state = OtaLedState::ROLLBACK;
            }
            persist::set_ota_pending_seq(0);
        }
        // If st == PENDING_VERIFY: we ARE the new candidate — supervisor handles LED.
    }

    if (!cfg.ota_enabled) return;
    if (cfg.arm_gpio >= 0) {
        // SF-3: the DISARMED state must be the pulled/driven one, so a removed
        // jumper / floating pin reads disarmed, not armed.
        pinMode(cfg.arm_gpio, cfg.ota_arm_active_high ? INPUT_PULLDOWN : INPUT_PULLUP);
    }
}

ota::OtaLedState ota::led_state() { return g_led_state; }
void ota::set_led_state(ota::OtaLedState s) { g_led_state = s; }

// Fetch the manifest body (capped). Returns length, 0 on error/oversize, or
// FETCH_ABORTED if a USB enum pre-empted us (B-3 — caller services the run).
static size_t fetch_manifest(const char* url, char* buf, size_t cap,
                             bool (*should_abort)()) {
    // Same scheme/policy gate the binary download uses (ota_url_scheme, shared).
    UrlScheme scheme = ota_url_scheme(url, g_cfg && g_cfg->ota_allow_http);
    if (scheme == UrlScheme::REJECTED) return 0;
    bool https = (scheme == UrlScheme::HTTPS);

    WiFiClient        plain;
    WiFiClientSecure  secure;
    if (https) secure.setInsecure();   // HMAC carries authenticity; TLS not pinned (homelab)

    HTTPClient http;
    bool ok = https ? http.begin(secure, url) : http.begin(plain, url);
    if (!ok) return 0;
    http.setConnectTimeout(HTTP_CONNECT_MS);   // B-3: bound the opaque connect
    http.setTimeout(HTTP_TIMEOUT_MS);

    if (should_abort && should_abort()) { http.end(); return FETCH_ABORTED; }  // before the opaque GET
    int code = http.GET();
    if (code != HTTP_CODE_OK) { http.end(); return 0; }
    int len = http.getSize();
    if (len > (int)cap) { http.end(); return 0; }                 // SF-4: oversized

    WiFiClient* s = http.getStreamPtr();
    size_t got = 0; uint32_t t0 = millis();
    while (http.connected() && got < cap) {
        if (should_abort && should_abort()) { http.end(); return FETCH_ABORTED; }  // B-3: pollable
        size_t a = s->available();
        if (a) {
            size_t want = cap - got; if (want > a) want = a;
            int r = s->readBytes(buf + got, want);
            if (r > 0) { got += r; t0 = millis(); }
        } else {
            if (len >= 0 && got >= (size_t)len) break;            // got it all
            if (millis() - t0 > HTTP_TIMEOUT_MS) break;
            delay(2);
        }
    }
    http.end();
    if (got >= cap) return 0;                                     // hit cap => oversized, reject
    buf[got] = '\0';
    return got;
}

// Download the binary into the inactive OTA partition, verifying SHA-256 while
// streaming. set_boot_partition (Update.end(true)) runs ONLY after both the full
// hash AND the size match — the single, asserted commit point (B-2).
static bool download_and_commit(const OtaManifest& m, bool (*should_abort)(),
                                uint32_t now_ms) {
    g_led_state = ota::OtaLedState::DOWNLOADING;
    // Enforce the SAME scheme/policy on the (signed) binary URL as on the manifest
    // — a signed manifest must not smuggle an http:// binary past ota_allow_http.
    UrlScheme scheme = ota_url_scheme(m.url, g_cfg && g_cfg->ota_allow_http);
    if (scheme == UrlScheme::REJECTED) {
        audit("OTA_VERIFY_FAIL", m.seq, m.version, "binary url scheme disallowed", now_ms);
        g_led_state = ota::OtaLedState::FAILED;
        return false;
    }
    bool https = (scheme == UrlScheme::HTTPS);
    WiFiClient        plain;
    WiFiClientSecure  secure;
    if (https) secure.setInsecure();

    if (should_abort && should_abort()) {
        audit("OTA_ABORT", m.seq, m.version, "enum before download", now_ms);
        g_led_state = ota::OtaLedState::FAILED;
        return false;
    }

    HTTPClient http;
    bool ok = https ? http.begin(secure, m.url) : http.begin(plain, m.url);
    if (!ok) {
        audit("OTA_VERIFY_FAIL", m.seq, m.version, "binary begin failed", now_ms);
        g_led_state = ota::OtaLedState::FAILED;
        return false;
    }
    http.setConnectTimeout(HTTP_CONNECT_MS);   // B-3: bound the opaque connect
    http.setTimeout(HTTP_TIMEOUT_MS);
    if (http.GET() != HTTP_CODE_OK) {
        http.end();
        audit("OTA_VERIFY_FAIL", m.seq, m.version, "binary http error", now_ms);
        g_led_state = ota::OtaLedState::FAILED;
        return false;
    }

    // Update.begin enforces size <= inactive partition (B-2 pre-flight); bail clean if not.
    if (!Update.begin(m.size)) {
        http.end();
        audit("OTA_VERIFY_FAIL", m.seq, m.version, "no space / begin failed", now_ms);
        g_led_state = ota::OtaLedState::FAILED;
        return false;
    }

    WiFiClient* s = http.getStreamPtr();
    Sha256 sh; sha256_init(sh);
    uint8_t buf[1024];
    size_t remaining = m.size; uint32_t t0 = millis();
    while (remaining > 0) {
        if (should_abort && should_abort()) {                    // SF-2: enum pre-empts
            Update.abort(); http.end();
            audit("OTA_ABORT", m.seq, m.version, "enum during download", now_ms);
            g_led_state = ota::OtaLedState::FAILED;
            return false;
        }
        size_t a = s->available();
        if (a) {
            size_t want = sizeof(buf);
            if (want > remaining) want = remaining;
            if (want > a) want = a;
            int r = s->readBytes(buf, want);
            if (r > 0) {
                if (Update.write(buf, r) != (size_t)r) {
                    Update.abort(); http.end();
                    audit("OTA_VERIFY_FAIL", m.seq, m.version, "flash write error", now_ms);
                    g_led_state = ota::OtaLedState::FAILED;
                    return false;
                }
                sha256_update(sh, buf, r);
                remaining -= r; t0 = millis();
            }
        } else {
            if (millis() - t0 > DL_STALL_MS) {
                Update.abort(); http.end();
                audit("OTA_VERIFY_FAIL", m.seq, m.version, "download stalled", now_ms);
                g_led_state = ota::OtaLedState::FAILED;
                return false;
            }
            delay(2);
        }
    }
    http.end();

    uint8_t dig[32]; sha256_final(sh, dig);
    if (!hex_eq_digest(m.sha256_hex, dig)) {                      // verify BEFORE commit
        Update.abort();
        audit("OTA_VERIFY_FAIL", m.seq, m.version, "sha256 mismatch", now_ms);
        g_led_state = ota::OtaLedState::FAILED;
        return false;
    }
    // THE COMMIT POINT — only reached after full size streamed AND hash matched.
    if (!Update.end(true)) {
        audit("OTA_VERIFY_FAIL", m.seq, m.version, "commit failed", now_ms);
        g_led_state = ota::OtaLedState::FAILED;
        return false;
    }
    return true;
}

void ota::maybe_check(uint32_t now_ms, bool wifi_connected, bool (*should_abort)()) {
    if (!g_cfg || !g_cfg->ota_enabled || !wifi_connected) return;
    if (should_abort && should_abort()) return;  // B-3: an enum is pending — don't start OTA

    // SF-1: rollover-safe interval gate; check once promptly after first connect.
    if (!g_first_check && (uint32_t)(now_ms - g_last_check) < g_cfg->ota_check_interval_ms)
        return;
    g_first_check = false;
    g_last_check  = now_ms;

    char mbuf[OTA_MANIFEST_MAX + 1];
    size_t mlen = fetch_manifest(g_cfg->ota_url, mbuf, OTA_MANIFEST_MAX, should_abort);
    if (mlen == FETCH_ABORTED) { audit("OTA_ABORT", 0, nullptr, "enum during manifest fetch", now_ms); return; }
    if (mlen == 0) { audit("OTA_CHECK", 0, nullptr, "no/oversized manifest", now_ms); return; }

    OtaManifest m;
    if (!ota_manifest_parse(mbuf, m)) {
        audit("OTA_VERIFY_FAIL", 0, nullptr, "manifest parse", now_ms);
        return;
    }

    OtaDecision d = ota_evaluate(m, g_cfg->ota_hmac_key, FEMTOK_FW_SEMVER,
                                 persist::ota_seen_seq());
    switch (d) {
        case OtaDecision::NO_KEY:
            audit("OTA_VERIFY_FAIL", m.seq, m.version, "no/short key", now_ms); return;
        case OtaDecision::BAD_SIG:
            audit("OTA_VERIFY_FAIL", m.seq, m.version, "bad signature", now_ms); return;
        case OtaDecision::REPLAY:
            audit("OTA_VERIFY_FAIL", m.seq, m.version, "replay (seq below floor)", now_ms); return;
        case OtaDecision::NOT_NEWER:
            // Authentic + fresh: advance the replay floor even though we won't flash.
            if (!persist::set_ota_seen_seq(m.seq))
                audit("OTA_SEQ_PERSIST_FAIL", m.seq, m.version, "replay floor write failed", now_ms);
            audit("OTA_CHECK", m.seq, m.version, "up to date", now_ms);
            return;
        case OtaDecision::APPLY:
            if (m.seq == persist::ota_quarantine_seq()) {
                persist::set_ota_seen_seq(m.seq);  // advance floor past condemned seq
                audit("OTA_QUARANTINE", m.seq, m.version,
                      "seq quarantined after rollback; operator must publish higher seq", now_ms);
                return;
            }
            break;
    }

    // APPLY: authentic, fresh, newer. Advance floor first (retry-safe, B-1). If the
    // write is lost we proceed (the version gate still blocks re-applying this image
    // once it boots) but audit it — a stale floor weakens replay defense-in-depth.
    if (!persist::set_ota_seen_seq(m.seq))
        audit("OTA_SEQ_PERSIST_FAIL", m.seq, m.version, "replay floor write failed", now_ms);

    if (!is_armed()) {                                            // ADR-015 physical gate
        audit("OTA_BLOCKED_DISARMED", m.seq, m.version, "update available; arm to apply", now_ms);
        return;
    }
    audit("OTA_AVAILABLE", m.seq, m.version, "armed; downloading", now_ms);

    if (download_and_commit(m, should_abort, now_ms)) {
        audit("OTA_APPLY", m.seq, m.version, "verified; rebooting", now_ms);
        persist::set_ota_pending_seq(m.seq);   // detect rollback on next boot
        delay(250);          // let the audit datagram flush before reboot
        ESP.restart();
    }
    // on failure the running image is untouched; retried next interval.
}

bool ota::mark_running_image_valid() {
    const esp_partition_t* run = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    esp_err_t rc = esp_ota_get_state_partition(run, &st);
    if (rc != ESP_OK) {
        // State unreadable (e.g. factory/single-app partition): we cannot assert a
        // validated state, so report failure and let the caller retry rather than
        // falsely treat the image as proven.
        FEMTOK_DIAGLN("[ota] mark-valid: partition state unreadable");
        return false;
    }
    if (st == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_err_t mrc = esp_ota_mark_app_valid_cancel_rollback();
        if (mrc != ESP_OK) {
            FEMTOK_DIAGLN("[ota] mark-valid: cancel-rollback failed");
            return false;
        }
        FEMTOK_DIAGLN("[ota] running image marked valid (rollback cancelled)");
        return true;
    }
    if (st == ESP_OTA_IMG_VALID) {
        return true;   // already validated by the OTA subsystem — nothing to cancel
    }
    // UNDEFINED / NEW / ABORTED / INVALID: not a state we can treat as a proven, non-rollback
    // image. Report failure so the caller retries rather than falsely asserting validity.
    FEMTOK_DIAGF("[ota] mark-valid: unexpected partition state %d, not asserting valid\n", (int)st);
    return false;
}
