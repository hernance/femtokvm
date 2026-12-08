#pragma once
#include <cstdint>
#include <cstddef>

// Self-contained SHA-256 + HMAC-SHA256. No hardware/SDK dependency on purpose:
// the manifest-authentication path must be identical on the native test env and
// on the device, so it cannot lean on mbedTLS (device-only). Streaming API so the
// device can hash a ~1 MB firmware image incrementally while flashing it.

struct Sha256 {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t  buf[64];
    size_t   buflen;
};

void   sha256_init(Sha256& c);
void   sha256_update(Sha256& c, const void* data, size_t len);
void   sha256_final(Sha256& c, uint8_t out[32]);

// One-shot convenience: hash `data`/`len` into `out` (32 bytes).
void   sha256(const void* data, size_t len, uint8_t out[32]);

// HMAC-SHA256(key, msg) -> out (32 bytes).
void   hmac_sha256(const void* key, size_t key_len,
                   const void* msg, size_t msg_len, uint8_t out[32]);

// Lowercase hex of `len` bytes into `out` (needs 2*len+1 chars incl NUL).
void   to_hex(const uint8_t* bytes, size_t len, char* out);

// Constant-time-ish compare of a 32-byte digest against a 64-char lowercase hex
// string. Returns true on match. Tolerant of uppercase hex in the string.
bool   hex_eq_digest(const char* hex, const uint8_t digest[32]);
