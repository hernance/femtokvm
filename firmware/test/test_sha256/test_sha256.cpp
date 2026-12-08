#include <unity.h>
#include <cstring>
#include "sha256.h"

static void hashhex(const char* s, char out[65]) {
    uint8_t d[32];
    sha256(s, strlen(s), d);
    to_hex(d, 32, out);
}

// FIPS-180-4 known-answer vectors.
void test_sha256_empty(void) {
    char h[65]; hashhex("", h);
    TEST_ASSERT_EQUAL_STRING(
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", h);
}
void test_sha256_abc(void) {
    char h[65]; hashhex("abc", h);
    TEST_ASSERT_EQUAL_STRING(
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", h);
}
void test_sha256_long(void) {
    // 448-bit message that crosses the 56-byte padding boundary.
    char h[65];
    hashhex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", h);
    TEST_ASSERT_EQUAL_STRING(
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", h);
}
void test_sha256_streaming_matches_oneshot(void) {
    const char* msg = "the quick brown fox jumps over the lazy dog, twice over";
    uint8_t one[32]; sha256(msg, strlen(msg), one);
    Sha256 c; sha256_init(c);
    // feed in awkward chunks to exercise the buffering
    sha256_update(c, msg, 1);
    sha256_update(c, msg + 1, 10);
    sha256_update(c, msg + 11, strlen(msg) - 11);
    uint8_t stream[32]; sha256_final(c, stream);
    TEST_ASSERT_EQUAL_MEMORY(one, stream, 32);
}

// RFC-4231 HMAC-SHA256 vectors.
void test_hmac_rfc4231_case1(void) {
    uint8_t key[20]; memset(key, 0x0b, 20);
    uint8_t mac[32]; hmac_sha256(key, 20, "Hi There", 8, mac);
    char h[65]; to_hex(mac, 32, h);
    TEST_ASSERT_EQUAL_STRING(
        "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", h);
}
void test_hmac_rfc4231_case2(void) {
    uint8_t mac[32];
    hmac_sha256("Jefe", 4, "what do ya want for nothing?", 28, mac);
    char h[65]; to_hex(mac, 32, h);
    TEST_ASSERT_EQUAL_STRING(
        "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", h);
}
void test_hmac_long_key_is_hashed(void) {
    // RFC-4231 case 6: key of 131 bytes (> block size) must be hashed first.
    uint8_t key[131]; memset(key, 0xaa, 131);
    uint8_t mac[32];
    hmac_sha256(key, 131,
        "Test Using Larger Than Block-Size Key - Hash Key First", 54, mac);
    char h[65]; to_hex(mac, 32, h);
    TEST_ASSERT_EQUAL_STRING(
        "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54", h);
}

void test_hex_eq_digest(void) {
    uint8_t d[32]; sha256("abc", 3, d);
    TEST_ASSERT_TRUE(hex_eq_digest(
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", d));
    // uppercase tolerated
    TEST_ASSERT_TRUE(hex_eq_digest(
        "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD", d));
    // one nibble off
    TEST_ASSERT_FALSE(hex_eq_digest(
        "ca7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", d));
    // too short / malformed
    TEST_ASSERT_FALSE(hex_eq_digest("ba7816bf", d));
    TEST_ASSERT_FALSE(hex_eq_digest(nullptr, d));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_sha256_empty);
    RUN_TEST(test_sha256_abc);
    RUN_TEST(test_sha256_long);
    RUN_TEST(test_sha256_streaming_matches_oneshot);
    RUN_TEST(test_hmac_rfc4231_case1);
    RUN_TEST(test_hmac_rfc4231_case2);
    RUN_TEST(test_hmac_long_key_is_hashed);
    RUN_TEST(test_hex_eq_digest);
    return UNITY_END();
}
