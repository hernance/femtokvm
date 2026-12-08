#pragma once
#include <cstdint>

// Encode the low 60 bits of `bits60` as a 12-char lowercase-base32 SAS grouped
// "xxxx-xxxx-xxxx" into out[15] (12 chars + 2 dashes + NUL). Confusable-free alphabet.
void sas_encode(uint64_t bits60, char* out);
