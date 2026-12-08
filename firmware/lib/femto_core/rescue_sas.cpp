#include "rescue_sas.h"

// Lowercase base32, no i/o/0/1 confusables (must be exactly 32 chars: indexed by &0x1f).
static const char BASE32[] = "abcdefghjklmnpqrstuvwxyz23456789";

void sas_encode(uint64_t bits60, char* out) {
    const uint64_t bits = bits60 & 0x0FFFFFFFFFFFFFFFull;  // 60 bits
    for (unsigned i = 0; i < 12; ++i) {
        const unsigned pos = i + (i >= 4 ? 1 : 0) + (i >= 8 ? 1 : 0);  // dashes at 4 and 9
        const unsigned shift = (11 - i) * 5;
        out[pos] = BASE32[(bits >> shift) & 0x1f];
    }
    out[4] = '-';
    out[9] = '-';
    out[14] = '\0';
}
