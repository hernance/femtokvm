#pragma once

#include "feature_config.h"

#if FEMTOK_DEV_DIAGNOSTICS
#define FEMTOK_DIAGF(...) Serial.printf(__VA_ARGS__)
#define FEMTOK_DIAGLN(message) Serial.println(message)
#else
#define FEMTOK_DIAGF(...) do { } while (0)
#define FEMTOK_DIAGLN(message) do { } while (0)
#endif
