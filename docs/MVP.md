# MVP Scope — FemtoKVM v0.1

## Goal

Validate the core loop on a single real device: Dell Vostro F1 POST bypass.

Success criteria: FemtoKVM attached to the Vostro via USB, powered independently, waits for HID enumeration, replays F1 with calibrated timing, records timestamps plus any LED feedback, and helps the user determine whether boot was unblocked.

## Status (2026-06-15)

The core substrate is **implemented and validated on the Dell Vostro 14-5480 hardware**.
The blind-HID F1 bypass WORKS on **warm reboot / normal poweroff** (host stays plugged in)
— the operator's ~80% case. It does **NOT** work on **cold-from-rest / fast poweroff**:
the BIOS blocks HID keystroke *delivery* at that POST stage (confirmed hardware finding,
not firmware-tunable; its only path is matrix-level injection — FemtoAppendix, deferred).


The task checklist below reflects implementation status, not the warm/cold acceptance
split above: a checked box means the code exists and runs on silicon, not that every
POST stage is covered.

---

## Out of Scope for v0.1

This is the original v0.1 scope list, kept for reference. Some items were added to the firmware
afterwards and are no longer out of scope: OTA update (`firmware/src/ota.cpp`), the LAN-rescue
bootstrap portal (ADR-018/019) and the HTTP endpoint of the WoL capability (`firmware/src/wol.cpp`).
See the Status section of the README for the current state.

- Power/Reset header control (manual power-on for now)
- Serial recovery
- Network supervision / ping-based guardian behavior
- Autonomous reboot or escalation logic
- Speaker sensor
- VSync sensor
- Multi-device support
- Central repository / profile submission
- OTA firmware update (firmware is flashed over USB on the bench; LAN-only ArduinoOTA deferred to
  v0.x, hardened per ADR-015)
- Any *inbound* network service / control plane (HTTP UI, WebSocket, ArduinoOTA). The only network
  surface in v0.1 is outbound syslog (debug run-report output).
- Hub SKU

---

## Tasks

### Firmware

- [x] PlatformIO project setup for ESP32-S3 (`firmware/platformio.ini`, instance workflow)
- [x] TinyUSB HID keyboard descriptor, basic keystroke send (`hid_kbd.cpp`, raw-usage `pressRaw`)
- [x] HID enumeration detection (callback on host acceptance — `supervisor.cpp:onUsbEnum`)
- [x] NumLock / CapsLock LED state monitor (`hid_monitor.cpp`, passive Output-report capture)
- [x] Hardcoded Dell Vostro F1 replay path in firmware (`supervisor.cpp` INJECT, dual window)
- [x] Local run report writer with timestamps and key events (`run_report.cpp`,
      schema `femtokvm.run-report/0.2`, incremental append to `/runs.log`)
- [x] WiFi station connect + syslog UDP run-report shipping — **outbound debug output only**,
      opt-in via `/config.json` (no collector configured → no shipping; satisfies the
      "no silent reporting" design principle). Radio quiesced from enum through flush (`net.cpp`,
      `supervisor.cpp` quiesce/resume).
- [x] Repeated-run bench loop (always-armed supervisor; IDLE → re-enum starts a new run).
      Note: this is the *mechanism* for repeated runs, not evidence that cold-boot calibration
      was completed — cold-from-rest is BIOS-blocked (see Status), so the loop exercises the
      warm/normal path.
- [~] Validate 50-100 Vostro cold boots and tune timing — warm/normal validated on hardware;
      cold-from-rest confirmed BLOCKED at BIOS (HID delivery), not a timing problem (see Status)

### Firmware later in v0.x

- [x] FemtoScript parser (DELAY, key names, REM, DEFAULT_DELAY; STRING parsed and fail-closed)
- [x] WAIT_FOR_HID_ENUM extension
- [x] WAIT_FOR_LED extension
- [x] REPORT_EVENT extension
- [x] ON_TIMEOUT extension

### Profiles

- [ ] Discovery run on the Dell Vostro — characterize timing
- [ ] Write dell.vostro.f1_bypass.femto based on discovery data
- [ ] Add `REPEAT F1 60` shorthand to the language design
- [ ] Profile metadata schema (target device, author, firmware_min_version, notes)

### Tools

- [x] Profile validator (FemtoScript syntax check including extensions; `femtoscript-v0.1` runtime)
- [x] Run report diff tool (`tools/femtokvm-report-diff`) — compares two reports (or the last two
      in an NDJSON log), extracts timing milestones (enum→first-inject, F1 window width, press
      counts, LED changes) and prints deltas; warns on cross-device / cross-BIOS / truncated
      comparisons. Text and `--json` output. Tests: `tools/test_femtokvm_report_diff.py`.

### Documentation

- [x] Wiring guide: ESP32-S3 DevKitC to USB host — see docs/WIRING.md (placeholder, needs photos)
- [x] Profile authoring guide — see docs/PROFILE_AUTHORING.md (discovery-first process; points to
      PROFILE_FORMAT.md / FEMTOSCRIPT.md for syntax)
- [x] How to submit a run report — see docs/HOW_TO_SUBMIT_A_RUN_REPORT.md (syslog capture →
      femtokvm-syslog --out → redact → knowledge/devices/.../run-reports/)

---

## Hardware Setup for Dev

DevKitC has two USB-C ports:

- UART port → development machine (compile, flash, serial monitor)
- USB port → target server (HID emulation)

For the Vostro test, power the DevKitC from a USB power bank. Do not power it from the Vostro itself — this introduces timing coupling between the device boot and the ESP32 initialization.

---

## Definition of Done for v0.1

Steps 1-7 are **met on hardware** (bench + filmed validation 2026-06-07/15, warm reboot /
normal poweroff). Step 8 is met for the warm/normal window; cold-from-rest is a confirmed
BIOS-level block, not a timing-stability gap (see Status).

1. Flash firmware to DevKitC
2. Connect DevKitC USB port to Vostro
3. Power DevKitC from power bank
4. Boot Vostro
5. FemtoKVM detects HID enum and replays F1 for the calibrated window
6. Run report is written with HID enum, key replay, LED events, and timestamps
7. User can inspect the report and mark whether the boot succeeded
8. Timing is stable enough across repeated runs to justify a reusable Vostro profile
