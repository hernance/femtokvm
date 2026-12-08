#pragma once

// PlatformIO's host-side instance generator defines these for normal builds.
// Defaults preserve the current validated production feature set for direct
// compiler use outside PlatformIO.
#ifndef FEMTOK_CORE_KEYSTROKE_ENGINE
#define FEMTOK_CORE_KEYSTROKE_ENGINE 1
#endif

#ifndef FEMTOK_CORE_LOCAL_LOGS
#define FEMTOK_CORE_LOCAL_LOGS 1
#endif

#ifndef FEMTOK_CAP_LAN_RESCUE
#define FEMTOK_CAP_LAN_RESCUE 1
#endif

#ifndef FEMTOK_CAP_WIFI
#define FEMTOK_CAP_WIFI 1
#endif

#ifndef FEMTOK_CAP_SYSLOG
#define FEMTOK_CAP_SYSLOG 0
#endif

#ifndef FEMTOK_CAP_OTA
#define FEMTOK_CAP_OTA 1
#endif

#ifndef FEMTOK_CAP_WOL
#define FEMTOK_CAP_WOL 0
#endif

#ifndef FEMTOK_DEV_DIAGNOSTICS
#define FEMTOK_DEV_DIAGNOSTICS 0
#endif

#ifndef FEMTOK_RECIPE_DELL_VOSTRO_14_5480_F1_SKIP
#define FEMTOK_RECIPE_DELL_VOSTRO_14_5480_F1_SKIP 1
#endif

#ifndef FEMTOK_RECIPE_GENERIC_HID_WAKE
#define FEMTOK_RECIPE_GENERIC_HID_WAKE 0
#endif

#ifndef FEMTOK_BUILD_MODE_DEV
#define FEMTOK_BUILD_MODE_DEV 0
#endif

#ifndef FEMTOK_STATUS_LED
#define FEMTOK_STATUS_LED 1
#endif

#ifndef FEMTOK_STATUS_LED_GPIO
#define FEMTOK_STATUS_LED_GPIO -1
#endif

#ifndef FEMTOK_BUILD_ID
#define FEMTOK_BUILD_ID "unknown"
#endif

#ifndef FEMTOK_FW_SEMVER
#define FEMTOK_FW_SEMVER "0.9.0"
#endif

#if !FEMTOK_CORE_KEYSTROKE_ENGINE
#error "The keystroke engine is mandatory"
#endif

#if !FEMTOK_CORE_LOCAL_LOGS
#error "Local structured logs are mandatory"
#endif
