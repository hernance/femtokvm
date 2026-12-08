#pragma once
#include <cstdint>
#include <cstddef>

// Pure (native-testable) OTA manifest parsing, authentication, and version
// comparison. No hardware/SDK deps — the device HTTP/flash layer (src/ota.cpp)
// calls into this so the security-critical decisions are unit-tested.

// Minimum HMAC key length (bytes) for OTA to be considered enabled. A shorter
// key (or empty) fails closed — OTA stays off rather than running with weak auth.
static const size_t OTA_MIN_KEY_LEN = 16;

struct OtaManifest {
    uint32_t seq;              // monotonic release counter (replay floor; B-1)
    char     version[24];
    char     url[192];
    uint32_t size;
    char     sha256_hex[65];   // 64 hex chars + NUL
    char     sig_hex[65];      // HMAC-SHA256 hex over the canonical string
};

// Parse + STRUCTURALLY validate manifest JSON. Returns false on malformed JSON,
// wrong/absent schema, missing/empty required fields, bad lengths (sha256/sig
// must be exactly 64 hex chars), zero size, zero/absent seq, or oversized
// url/version. On false, `out` is zeroed. Does NOT check the signature.
bool ota_manifest_parse(const char* json, OtaManifest& out);

// Build the canonical signed string into `buf` (seq\nversion\nurl\nsize\nsha256).
// Returns the length, or 0 if it would not fit. Exposed for tooling/tests.
size_t ota_manifest_canonical(const OtaManifest& m, char* buf, size_t cap);

// Verify the manifest signature with `hmac_key`. FAIL-CLOSED: returns false if
// `hmac_key` is null or shorter than OTA_MIN_KEY_LEN, or if the HMAC (compared
// constant-time) does not match sig_hex.
bool ota_manifest_verify(const OtaManifest& m, const char* hmac_key);

// Strict semver-ish compare of "MAJOR.MINOR.PATCH" (extra components/suffix
// ignored, missing components = 0). Returns true iff `candidate` is STRICTLY
// newer than `current`. Returns false on equal, older, or unparseable candidate
// (never upgrade to garbage; never downgrade).
bool ota_version_is_newer(const char* current, const char* candidate);

// The full security decision, pure and unit-tested (B-2: the verify decision is
// CI-tested even though flash I/O is not). Evaluated against the running firmware
// version and the persisted replay floor `seen_seq`. Order matters:
//   NO_KEY   — key null/too short (fail-closed, OTA disabled)
//   BAD_SIG  — HMAC mismatch
//   REPLAY   — m.seq < seen_seq (obsolete/replayed manifest; B-1)
//   NOT_NEWER— version not strictly newer than running (no-op)
//   APPLY    — authentic, fresh, newer: proceed to (ARM-gated) download
// Callers advance seen_seq to m.seq whenever the result is APPLY or NOT_NEWER
// (i.e. the HMAC verified and the manifest is not a replay).
enum class OtaDecision { NO_KEY, BAD_SIG, REPLAY, NOT_NEWER, APPLY };
OtaDecision ota_evaluate(const OtaManifest& m, const char* hmac_key,
                         const char* running_version, uint32_t seen_seq);

// Scheme policy for an OTA URL, enforced IDENTICALLY on the manifest URL and the
// binary URL (an audit found the binary download path skipped this, so a signed
// manifest could point an http:// binary past an `ota_allow_http=false` policy).
// `allow_http` mirrors cfg.ota_allow_http.
//   HTTPS    — https:// (always allowed)
//   HTTP_OK  — http://  and allow_http is true
//   REJECTED — unknown scheme, null, or http:// while allow_http is false
enum class UrlScheme { HTTPS, HTTP_OK, REJECTED };
UrlScheme ota_url_scheme(const char* url, bool allow_http);
