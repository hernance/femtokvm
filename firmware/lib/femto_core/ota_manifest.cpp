#include "ota_manifest.h"
#include "sha256.h"
#include <ArduinoJson.h>
#include <cstring>
#include <cstdio>

static const char* SCHEMA = "femtokvm.ota-manifest/1";

static bool is_hex64(const char* s) {
    if (!s) return false;
    for (int i = 0; i < 64; i++) {
        char ch = s[i];
        bool ok = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
                  (ch >= 'A' && ch <= 'F');
        if (!ok) return false;
    }
    return s[64] == '\0';
}

bool ota_manifest_parse(const char* json, OtaManifest& out) {
    std::memset(&out, 0, sizeof(OtaManifest));
    JsonDocument doc;
    if (deserializeJson(doc, json)) return false;                 // malformed

    const char* schema = doc["schema"] | "";
    if (std::strcmp(schema, SCHEMA) != 0) return false;           // wrong/absent schema

    if (!doc["seq"].is<uint32_t>()) return false;
    uint32_t seq = doc["seq"] | 0u;
    if (seq == 0u) return false;                                  // seq 0 reserved (= "never seen")

    const char* version = doc["version"] | "";
    const char* url     = doc["url"]     | "";
    const char* sha     = doc["sha256"]  | "";
    const char* sig     = doc["sig"]     | "";

    if (version[0] == '\0' || url[0] == '\0') return false;       // required, non-empty
    if (std::strlen(version) >= sizeof(out.version)) return false;
    if (std::strlen(url)     >= sizeof(out.url))     return false;
    if (!is_hex64(sha) || !is_hex64(sig)) return false;          // exactly 64 hex each
    if (!doc["size"].is<uint32_t>()) return false;
    uint32_t size = doc["size"] | 0u;
    if (size == 0u) return false;                                 // zero-length image invalid

    out.seq  = seq;
    out.size = size;
    std::strncpy(out.version,    version, sizeof(out.version) - 1);
    std::strncpy(out.url,        url,     sizeof(out.url) - 1);
    std::strncpy(out.sha256_hex, sha,     sizeof(out.sha256_hex) - 1);
    std::strncpy(out.sig_hex,    sig,     sizeof(out.sig_hex) - 1);
    return true;
}

size_t ota_manifest_canonical(const OtaManifest& m, char* buf, size_t cap) {
    int n = std::snprintf(buf, cap, "%u\n%s\n%s\n%u\n%s",
                          (unsigned)m.seq, m.version, m.url,
                          (unsigned)m.size, m.sha256_hex);
    if (n < 0 || (size_t)n >= cap) return 0;                      // truncated
    return (size_t)n;
}

bool ota_manifest_verify(const OtaManifest& m, const char* hmac_key) {
    if (!hmac_key) return false;
    size_t klen = std::strlen(hmac_key);
    if (klen < OTA_MIN_KEY_LEN) return false;                    // fail-closed

    char canon[512];
    size_t clen = ota_manifest_canonical(m, canon, sizeof(canon));
    if (clen == 0) return false;

    uint8_t mac[32];
    hmac_sha256(hmac_key, klen, canon, clen, mac);
    return hex_eq_digest(m.sig_hex, mac);                        // constant-time-ish compare
}

static bool parse_ver(const char* s, uint32_t v[3]) {
    v[0] = v[1] = v[2] = 0;
    if (!s || s[0] == '\0') return false;
    int idx = 0;
    bool any_digit = false;
    const char* p = s;
    while (*p && idx < 3) {
        if (*p < '0' || *p > '9') {
            if (*p == '.') { idx++; p++; continue; }
            break;                                               // stop at suffix (e.g. "-rc1")
        }
        any_digit = true;
        v[idx] = v[idx] * 10 + (uint32_t)(*p - '0');
        p++;
    }
    return any_digit;
}

bool ota_version_is_newer(const char* current, const char* candidate) {
    uint32_t c[3], n[3];
    parse_ver(current, c);                       // unparseable current => treat as 0.0.0
    if (!parse_ver(candidate, n)) return false;  // never upgrade to garbage
    for (int i = 0; i < 3; i++) {
        if (n[i] > c[i]) return true;
        if (n[i] < c[i]) return false;
    }
    return false;                                // equal => not newer
}

OtaDecision ota_evaluate(const OtaManifest& m, const char* hmac_key,
                         const char* running_version, uint32_t seen_seq) {
    if (!hmac_key || std::strlen(hmac_key) < OTA_MIN_KEY_LEN) return OtaDecision::NO_KEY;
    if (!ota_manifest_verify(m, hmac_key))                      return OtaDecision::BAD_SIG;
    if (m.seq < seen_seq)                                       return OtaDecision::REPLAY;
    if (!ota_version_is_newer(running_version, m.version))      return OtaDecision::NOT_NEWER;
    return OtaDecision::APPLY;
}

UrlScheme ota_url_scheme(const char* url, bool allow_http) {
    if (!url)                                  return UrlScheme::REJECTED;
    if (std::strncmp(url, "https://", 8) == 0) return UrlScheme::HTTPS;
    if (std::strncmp(url, "http://", 7) != 0)  return UrlScheme::REJECTED;  // unknown scheme
    return allow_http ? UrlScheme::HTTP_OK : UrlScheme::REJECTED;
}
