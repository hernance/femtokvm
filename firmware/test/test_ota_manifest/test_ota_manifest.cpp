#include <unity.h>
#include <cstring>
#include <cstdio>
#include "ota_manifest.h"
#include "sha256.h"

static const char* KEY = "device-42-secret-key";   // 20 bytes, >= OTA_MIN_KEY_LEN
static const char* SHA = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";

// Build a valid manifest JSON with a correct signature for `key`, so tests can
// then tamper with individual fields and confirm verification fails.
static void make_signed_json(char* out, size_t cap,
                             uint32_t seq, const char* version, const char* url,
                             uint32_t size, const char* sha_hex,
                             const char* key) {
    char canon[512];
    int n = snprintf(canon, sizeof(canon), "%u\n%s\n%s\n%u\n%s",
                     (unsigned)seq, version, url, (unsigned)size, sha_hex);
    uint8_t mac[32];
    hmac_sha256(key, strlen(key), canon, (size_t)n, mac);
    char sig[65]; to_hex(mac, 32, sig);
    snprintf(out, cap,
        "{\"schema\":\"femtokvm.ota-manifest/1\",\"seq\":%u,\"version\":\"%s\",\"url\":\"%s\","
        "\"size\":%u,\"sha256\":\"%s\",\"sig\":\"%s\"}",
        (unsigned)seq, version, url, (unsigned)size, sha_hex, sig);
}

// ---- parsing / structural validation ----

void test_parse_valid(void) {
    char json[1024];
    make_signed_json(json, sizeof(json), 7, "0.2.0",
                     "http://192.0.2.30/femtokvm/femtokvm-0.2.0.bin",
                     1100480, SHA, KEY);
    OtaManifest m;
    TEST_ASSERT_TRUE(ota_manifest_parse(json, m));
    TEST_ASSERT_EQUAL_UINT32(7, m.seq);
    TEST_ASSERT_EQUAL_STRING("0.2.0", m.version);
    TEST_ASSERT_EQUAL_STRING("http://192.0.2.30/femtokvm/femtokvm-0.2.0.bin", m.url);
    TEST_ASSERT_EQUAL_UINT32(1100480, m.size);
    TEST_ASSERT_EQUAL_STRING(SHA, m.sha256_hex);
}

void test_parse_rejects_malformed_json(void) {
    OtaManifest m;
    TEST_ASSERT_FALSE(ota_manifest_parse("{not json", m));
}
void test_parse_rejects_wrong_schema(void) {
    char json[1024];
    snprintf(json, sizeof(json),
        "{\"schema\":\"something/9\",\"seq\":7,\"version\":\"0.2.0\",\"url\":\"http://x/y.bin\","
        "\"size\":10,\"sha256\":\"%s\",\"sig\":\"%s\"}", SHA, SHA);
    OtaManifest m;
    TEST_ASSERT_FALSE(ota_manifest_parse(json, m));
}
void test_parse_rejects_missing_seq(void) {
    char json[1024];
    snprintf(json, sizeof(json),
        "{\"schema\":\"femtokvm.ota-manifest/1\",\"version\":\"0.2.0\",\"url\":\"http://x/y.bin\","
        "\"size\":10,\"sha256\":\"%s\",\"sig\":\"%s\"}", SHA, SHA);
    OtaManifest m;
    TEST_ASSERT_FALSE(ota_manifest_parse(json, m));
}
void test_parse_rejects_zero_seq(void) {
    char json[1024];
    snprintf(json, sizeof(json),
        "{\"schema\":\"femtokvm.ota-manifest/1\",\"seq\":0,\"version\":\"0.2.0\",\"url\":\"http://x/y.bin\","
        "\"size\":10,\"sha256\":\"%s\",\"sig\":\"%s\"}", SHA, SHA);
    OtaManifest m;
    TEST_ASSERT_FALSE(ota_manifest_parse(json, m));
}
void test_parse_rejects_missing_fields(void) {
    OtaManifest m;
    TEST_ASSERT_FALSE(ota_manifest_parse(
        "{\"schema\":\"femtokvm.ota-manifest/1\",\"seq\":7,\"version\":\"0.2.0\"}", m));
}
void test_parse_rejects_short_sha(void) {
    char json[1024];
    snprintf(json, sizeof(json),
        "{\"schema\":\"femtokvm.ota-manifest/1\",\"seq\":7,\"version\":\"0.2.0\",\"url\":\"http://x/y.bin\","
        "\"size\":10,\"sha256\":\"abcd\",\"sig\":\"%s\"}", SHA);
    OtaManifest m;
    TEST_ASSERT_FALSE(ota_manifest_parse(json, m));
}
void test_parse_rejects_zero_size(void) {
    char json[1024];
    snprintf(json, sizeof(json),
        "{\"schema\":\"femtokvm.ota-manifest/1\",\"seq\":7,\"version\":\"0.2.0\",\"url\":\"http://x/y.bin\","
        "\"size\":0,\"sha256\":\"%s\",\"sig\":\"%s\"}", SHA, SHA);
    OtaManifest m;
    TEST_ASSERT_FALSE(ota_manifest_parse(json, m));
}

// ---- HMAC verification ----

void test_verify_good_sig(void) {
    char json[1024];
    make_signed_json(json, sizeof(json), 7, "0.2.0", "http://x/y.bin", 100, SHA, KEY);
    OtaManifest m;
    TEST_ASSERT_TRUE(ota_manifest_parse(json, m));
    TEST_ASSERT_TRUE(ota_manifest_verify(m, KEY));
}
void test_verify_fails_empty_key_failclosed(void) {
    char json[1024];
    make_signed_json(json, sizeof(json), 7, "0.2.0", "http://x/y.bin", 100, SHA, KEY);
    OtaManifest m; ota_manifest_parse(json, m);
    TEST_ASSERT_FALSE(ota_manifest_verify(m, ""));
    TEST_ASSERT_FALSE(ota_manifest_verify(m, nullptr));
}
void test_verify_fails_short_key_failclosed(void) {
    char json[1024];
    make_signed_json(json, sizeof(json), 7, "0.2.0", "http://x/y.bin", 100, SHA, "shortkey");
    OtaManifest m; ota_manifest_parse(json, m);
    // even with the matching short key, a sub-minimum key disables OTA (SF-6)
    TEST_ASSERT_FALSE(ota_manifest_verify(m, "shortkey"));
}
void test_verify_fails_wrong_key(void) {
    char json[1024];
    make_signed_json(json, sizeof(json), 7, "0.2.0", "http://x/y.bin", 100, SHA, KEY);
    OtaManifest m; ota_manifest_parse(json, m);
    TEST_ASSERT_FALSE(ota_manifest_verify(m, "another-wrong-key-16x"));
}
void test_verify_fails_tampered_url(void) {
    char json[1024];
    make_signed_json(json, sizeof(json), 7, "0.2.0", "http://x/y.bin", 100, SHA, KEY);
    OtaManifest m; ota_manifest_parse(json, m);
    strcpy(m.url, "http://evil/payload.bin");
    TEST_ASSERT_FALSE(ota_manifest_verify(m, KEY));
}
void test_verify_fails_tampered_size(void) {
    char json[1024];
    make_signed_json(json, sizeof(json), 7, "0.2.0", "http://x/y.bin", 100, SHA, KEY);
    OtaManifest m; ota_manifest_parse(json, m);
    m.size = 999;
    TEST_ASSERT_FALSE(ota_manifest_verify(m, KEY));
}
void test_verify_fails_tampered_sha(void) {
    char json[1024];
    make_signed_json(json, sizeof(json), 7, "0.2.0", "http://x/y.bin", 100, SHA, KEY);
    OtaManifest m; ota_manifest_parse(json, m);
    m.sha256_hex[0] = (m.sha256_hex[0] == 'a') ? 'b' : 'a';
    TEST_ASSERT_FALSE(ota_manifest_verify(m, KEY));
}
void test_verify_fails_tampered_seq(void) {
    char json[1024];
    make_signed_json(json, sizeof(json), 7, "0.2.0", "http://x/y.bin", 100, SHA, KEY);
    OtaManifest m; ota_manifest_parse(json, m);
    m.seq = 99;   // seq is signed — re-stamping it must invalidate the sig
    TEST_ASSERT_FALSE(ota_manifest_verify(m, KEY));
}

// ---- version comparison ----

void test_version_newer(void) {
    TEST_ASSERT_TRUE (ota_version_is_newer("0.1.0", "0.2.0"));
    TEST_ASSERT_TRUE (ota_version_is_newer("0.1.0", "0.1.1"));
    TEST_ASSERT_TRUE (ota_version_is_newer("0.9.9", "1.0.0"));
    TEST_ASSERT_TRUE (ota_version_is_newer("1.2.3", "1.10.0")); // numeric, not lexical
}
void test_version_not_newer(void) {
    TEST_ASSERT_FALSE(ota_version_is_newer("0.2.0", "0.2.0")); // equal
    TEST_ASSERT_FALSE(ota_version_is_newer("0.2.0", "0.1.9")); // older (downgrade)
    TEST_ASSERT_FALSE(ota_version_is_newer("1.0.0", "0.9.9"));
    TEST_ASSERT_FALSE(ota_version_is_newer("0.1.0", "garbage"));
    TEST_ASSERT_FALSE(ota_version_is_newer("0.1.0", ""));
}

// ---- the full decision (B-1 replay + B-2 verify gate, CI-tested) ----

static void make(OtaManifest& m, uint32_t seq, const char* version) {
    char json[1024];
    make_signed_json(json, sizeof(json), seq, version, "http://x/y.bin", 100, SHA, KEY);
    TEST_ASSERT_TRUE(ota_manifest_parse(json, m));
}

void test_evaluate_apply(void) {
    OtaManifest m; make(m, 7, "0.2.0");
    TEST_ASSERT_EQUAL(OtaDecision::APPLY, ota_evaluate(m, KEY, "0.1.0", /*seen_seq*/5));
}
void test_evaluate_no_key(void) {
    OtaManifest m; make(m, 7, "0.2.0");
    TEST_ASSERT_EQUAL(OtaDecision::NO_KEY, ota_evaluate(m, "", "0.1.0", 0));
    TEST_ASSERT_EQUAL(OtaDecision::NO_KEY, ota_evaluate(m, nullptr, "0.1.0", 0));
    TEST_ASSERT_EQUAL(OtaDecision::NO_KEY, ota_evaluate(m, "tooshort", "0.1.0", 0));
}
void test_evaluate_bad_sig(void) {
    OtaManifest m; make(m, 7, "0.2.0");
    m.size = 1; // tamper after signing
    TEST_ASSERT_EQUAL(OtaDecision::BAD_SIG, ota_evaluate(m, KEY, "0.1.0", 0));
}
void test_evaluate_replay(void) {
    // B-1: a validly-signed but OBSOLETE manifest (seq below the floor) is rejected
    // even though its version is newer than the running firmware.
    OtaManifest m; make(m, 5, "0.2.0");
    TEST_ASSERT_EQUAL(OtaDecision::REPLAY, ota_evaluate(m, KEY, "0.1.0", /*seen_seq*/8));
}
void test_evaluate_replay_boundary(void) {
    // seq == seen_seq is allowed (retry-safe: '<' not '<=').
    OtaManifest m; make(m, 8, "0.2.0");
    TEST_ASSERT_EQUAL(OtaDecision::APPLY, ota_evaluate(m, KEY, "0.1.0", /*seen_seq*/8));
}
void test_evaluate_not_newer(void) {
    OtaManifest m; make(m, 9, "0.2.0");
    TEST_ASSERT_EQUAL(OtaDecision::NOT_NEWER, ota_evaluate(m, KEY, "0.2.0", /*seen_seq*/5));
}

// ---- url scheme policy (enforced on BOTH manifest and binary URLs) ----

void test_scheme_https_always_ok(void) {
    TEST_ASSERT_EQUAL(UrlScheme::HTTPS, ota_url_scheme("https://h/x.bin", /*allow_http*/false));
    TEST_ASSERT_EQUAL(UrlScheme::HTTPS, ota_url_scheme("https://h/x.bin", /*allow_http*/true));
}
void test_scheme_http_gated_by_policy(void) {
    TEST_ASSERT_EQUAL(UrlScheme::HTTP_OK,  ota_url_scheme("http://h/x.bin", /*allow_http*/true));
    TEST_ASSERT_EQUAL(UrlScheme::REJECTED, ota_url_scheme("http://h/x.bin", /*allow_http*/false));
}
void test_scheme_unknown_and_null_rejected(void) {
    TEST_ASSERT_EQUAL(UrlScheme::REJECTED, ota_url_scheme("ftp://h/x.bin", /*allow_http*/true));
    TEST_ASSERT_EQUAL(UrlScheme::REJECTED, ota_url_scheme("httpx://h",     /*allow_http*/true));
    TEST_ASSERT_EQUAL(UrlScheme::REJECTED, ota_url_scheme(nullptr,         /*allow_http*/true));
    TEST_ASSERT_EQUAL(UrlScheme::REJECTED, ota_url_scheme("",              /*allow_http*/true));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_parse_valid);
    RUN_TEST(test_parse_rejects_malformed_json);
    RUN_TEST(test_parse_rejects_wrong_schema);
    RUN_TEST(test_parse_rejects_missing_seq);
    RUN_TEST(test_parse_rejects_zero_seq);
    RUN_TEST(test_parse_rejects_missing_fields);
    RUN_TEST(test_parse_rejects_short_sha);
    RUN_TEST(test_parse_rejects_zero_size);
    RUN_TEST(test_verify_good_sig);
    RUN_TEST(test_verify_fails_empty_key_failclosed);
    RUN_TEST(test_verify_fails_short_key_failclosed);
    RUN_TEST(test_verify_fails_wrong_key);
    RUN_TEST(test_verify_fails_tampered_url);
    RUN_TEST(test_verify_fails_tampered_size);
    RUN_TEST(test_verify_fails_tampered_sha);
    RUN_TEST(test_verify_fails_tampered_seq);
    RUN_TEST(test_version_newer);
    RUN_TEST(test_version_not_newer);
    RUN_TEST(test_evaluate_apply);
    RUN_TEST(test_evaluate_no_key);
    RUN_TEST(test_evaluate_bad_sig);
    RUN_TEST(test_evaluate_replay);
    RUN_TEST(test_evaluate_replay_boundary);
    RUN_TEST(test_evaluate_not_newer);
    RUN_TEST(test_scheme_https_always_ok);
    RUN_TEST(test_scheme_http_gated_by_policy);
    RUN_TEST(test_scheme_unknown_and_null_rejected);
    return UNITY_END();
}
