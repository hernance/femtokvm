#pragma once

#include <cstdint>

namespace rescue_config {
constexpr uint16_t PORT = 2414;
constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 10000;
constexpr uint32_t ARM_WINDOW_MS = 900000;  // 15 min hard cap (rescue-grade; no -t/always-on)
// On-S3 build_blob runs PBKDF2 synchronously in the loop task (~6-7k iter/s), so the count is
// hardware-capped: 200k froze the loop >30s (tripped the task-WDT, starved USB). 20k keeps the
// arm ~2-3 s. The real bundle hardening is the 60-bit SAS (40->60 = ~1M x), not the iterations.
constexpr uint32_t PBKDF2_ITERATIONS = 20000;
}
