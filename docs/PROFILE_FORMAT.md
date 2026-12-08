# FemtoKVM Profile Format — FemtoScript

## Overview

Profiles are plain text files written in FemtoScript, the native profile language of FemtoKVM. FemtoScript is an independent format — it is not DuckyScript and does not claim compatibility with any third-party tool. The syntax is intentionally simple and readable. Anyone familiar with keyboard automation concepts will find it intuitive.

In the MVP, the profile format exists as the target shape for community sharing, even if the first firmware brings up a hardcoded F1 path before the full parser lands.

## File Naming Convention

```
<vendor>.<model>.<operation>.femto
```

Examples:
```
dell.vostro14.f1_bypass.femto
dell.optiplex755.bios_boot_order.femto
hp.proliant_dl380g7.ilo_initial.femto
```

## Profile Metadata Header

Every profile starts with a metadata block as FemtoScript comments:

```
REM FEMTOK_META_BEGIN
REM target: Dell Vostro 14 (any BIOS version)
REM operation: Bypass F1 prompt on POST error
REM author: example
REM firmware_min: 0.1.0
REM tested_on: Vostro 14-5480, BIOS A04, Linux Mint 22.3
REM candidate_score: unknown
REM FEMTOK_META_END
```

`candidate_score` is set by the community after enough run reports accumulate. Values: `excellent`, `good`, `marginal`, `bad`. Leave as `unknown` when submitting a new profile.

## FemtoKVM Extension Commands

### WAIT_FOR_HID_ENUM

```
WAIT_FOR_HID_ENUM
WAIT_FOR_HID_ENUM 45000
```

Suspends execution until the host completes USB HID enumeration. Optional timeout in ms. Default: 30000. On timeout: follows ON_TIMEOUT setting.

This should be the first command in almost every profile. Any DELAY or keystroke before this may be ignored by the host.

### WAIT_FOR_LED

```
WAIT_FOR_LED NUMLOCK ON
WAIT_FOR_LED CAPSLOCK OFF 90000
WAIT_FOR_LED SCROLLLOCK ON 5000
```

Suspends execution until the specified keyboard LED reaches the given state. Optional timeout in ms. Default: 60000.

Use NUMLOCK ON to detect OS load (most OS drivers sync LED state on HID takeover). Treat it as weak confirmation, not proof by itself.

### REPORT_EVENT

```
REPORT_EVENT bios_prompt_expected
REPORT_EVENT f1_spam_start
REPORT_EVENT os_loaded
```

Inserts a timestamped marker in the run report. Label is free text, no spaces. These labels become the vocabulary for the community to discuss timing across different hardware.

### ON_TIMEOUT

```
ON_TIMEOUT HALT
ON_TIMEOUT CONTINUE
ON_TIMEOUT RETRY
```

Sets behavior for subsequent WAIT_ commands that time out. HALT stops execution and marks the run as FAILURE. CONTINUE logs the timeout and moves to the next step. RETRY re-runs the timed-out wait, up to 3 times, and then fails the run. Default: HALT.

## Example Profile

```
REM FEMTOK_META_BEGIN
REM target: Dell Vostro 14-5480
REM operation: F1 POST error bypass
REM author: example
REM firmware_min: 0.1.0
REM tested_on: Vostro 14-5480 series
REM candidate_score: unknown
REM FEMTOK_META_END

ON_TIMEOUT HALT

REM Wait for BIOS to enumerate our keyboard
WAIT_FOR_HID_ENUM 30000
REPORT_EVENT hid_ready

REM Conservative delay after enum before BIOS accepts input
DELAY 500
REPORT_EVENT f1_spam_start

REM Spam F1 for 8 seconds to catch the POST error window
REM (timing calibrated via discovery run)
REM planned shorthand: REPEAT F1 40
DEFAULT_DELAY 200
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
DEFAULT_DELAY 0

REPORT_EVENT f1_spam_end

REM Wait for OS to load and take HID control
REM NumLock state change = weak confirmation that the OS driver initialized
ON_TIMEOUT CONTINUE
WAIT_FOR_LED NUMLOCK ON 120000
REPORT_EVENT os_loaded
```

## Bad Candidate Profile

When discovery consistently shows no viable path, a profile file documents this:

```
REM FEMTOK_META_BEGIN
REM target: Example Vendor Model X
REM operation: BIOS entry
REM candidate_score: bad
REM reason: BIOS does not enumerate USB HID before requiring input. PS/2 only.
REM FEMTOK_META_END

REM This device is a bad candidate for FemtoKVM.
REM USB HID is not available during POST on this hardware.
REM See run reports in /reports/example_vendor_model_x/ for evidence.
```

A documented bad candidate is a contribution. It saves time.

## Discovery-first expectation

Profiles should be backed by discovery logs whenever timing matters. For many devices the first useful artifact will not be a finished profile, but a report showing HID enum timing, LED behavior, and whether repeated key replay helped or failed.
