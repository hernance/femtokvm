# Dell Vostro 14-5480

candidate_score: viable (blind-HID substrate) - F1 POST-bypass inject validated on
real hardware 2026-06-07 on BOTH the DevKitC-1 dev board and the production Waveshare
ESP32-S3-Zero. Guardian loop inert by Tier-0 design (no independent recovery channel).

**Production status (2026-09-04): `v0.9.0` runs on the Vostro; acceptance evidence pending.**
First formal recorded release of the project library: USB-HID F1 (warm reboot + normal
poweroff) validated on silicon; LAN-rescue + OTA ship; liveness-beat opt-in (syslog,
runtime default-off); cold/fast recovery and the autonomous guardian remain unvalidated.
The operator observed warm-reboot and normal-poweroff F1 working; cold/fast is the expected
known-fail (BIOS blocks USB-HID delivery at that POST stage). No acceptance run-report is
recorded yet, so acceptance is not claimed: the next release, 0.9.1, closes it.
`deployment.json` schema v2 + preserved binaries constitute the rollback baseline.

**Superseded status (2026-06-16): PRODUCTION — FROZEN on `FemtoKVM 0.2.0`** —
the ephemeral-PSK rescue + liveness + OTA release, delivered over the air (0.1.0→0.2.0).
This was an unrecorded/legacy state (no `deployment.json`); superseded by `v0.9.0` above.

**F1 scope (corrected — supersedes the old "cold-power-on only" note):** warm reboot and normal
poweroff (host stays plugged in) WORK — the ~80% operator case. Cold-from-rest / fast-poweroff are
**BIOS-blocked** (the BIOS ignores USB-HID delivery at that POST stage; not firmware-tunable) — a
documented gap; matrix injection (FemtoAppendix) deferred.

**Honesty note (superseded by v0.9.0):** the pre-v0.9.0 state was reached via the one-time
bootstrap flash + OTA, NOT the formal release-pipeline artifact (`deployment.json`). `v0.9.0` is
the formal recorded release with preserved binaries + `deployment.json`; its acceptance evidence
is still pending (0.9.1).
Steady-state updates remain OTA only (manifest signed on the operator's release machine with
`tools/ota_sign.py`).

Bench identity verified 2026-06-07: the physical MVP target is a Dell Vostro
14-5480 with BIOS A04 running Linux Mint 22.3. Earlier docs used "14-3000" and
"bios 1.21.0" as placeholders; do not use those values for calibration reports.

This is the first archived FemtoKVM device record in the catalog.

## Validation (blind-HID substrate)

2026-06-07, ESP32-S3 **DevKitC-1 dev board**, native HID -> Vostro USB. Repeated
complete runs: the device enumerated as a USB-HID keyboard (`303a:1001`) and
replayed the F1 sequence (`ENUM -> RADIO_QUIESCE -> 40x KEY_F1 over the 200-8000ms
window -> WINDOW_END -> SETTLE_END`), with the full run report delivered over WiFi
to the bench syslog sink in a single datagram.

- Evidence: [run-reports/run-0416.json](run-reports/run-0416.json),
  [run-0419.json](run-reports/run-0419.json),
  [run-0421.json](run-reports/run-0421.json),
  [run-0425.json](run-reports/run-0425.json) (run_ids 416/419/421/425; earlier
  runs landed on an earlier bench sink). RSSI varied -46 to -87 dBm across
  runs with 0 disconnects.
- `boot_succeeded` is `null` in every report: there is **no** host-independent
  confirmation that the boot proceeded. This is expected and honest - the Vostro
  is Tier-0 (no serial/BMC/power channel), so only the *substrate* (reliable early
  HID enumeration + F1 replay + telemetry) is proven here, not the guardian loop.
- Firmware is board-agnostic (`FEMTOK_ZERO` is declared but unused), so the
  production Waveshare S3-Zero runs the same validated code.

### Production board (Waveshare ESP32-S3-Zero), 2026-06-07 → production 2026-06-11

First bench flash 2026-06-07 from the Vostro over native USB-Serial/JTAG. First boot
reproduced the full substrate: [run-zero-0001.json](run-reports/run-zero-0001.json)
- `ENUM` at 788ms -> 40x `KEY_F1` -> `WINDOW_END` -> `SETTLE_END`, config loaded,
delivered to the bench syslog sink (bench-only; that sink is now decommissioned).

Production flash 2026-06-11: release `20260611T224954Z-3911`,
via esptool `--before no_reset --after hard_reset` from the Vostro. Syslog compiled
out in production instance; telemetry via `tools/femtokvm-syslog` when needed.

- Board MAC, board serial and DHCP address redacted (lab-internal identifiers —
  CONTRIBUTING.md forbids IPs/personal info in device data; redacted 2026-08-25).
- Distinct from the dev board (its own MAC and DHCP lease).
- HW confirmed: `Embedded PSRAM 2MB (AP_3v3)`, `qio_qspi` memory type correct.
- Partition-table fix required: pinned `board_build.partitions = default.csv` and
  `board_upload.flash_size = 4MB` for `esp32-s3-zero` env (default 8MB table places
  LittleFS at `0x670000`, past the Zero's 4MB flash).

## Known behavior

Displays an F1 prompt on POST when it detects a non-critical error (CMOS battery low, chassis intrusion alert, fan speed warning, unrecognized AC adapter). Blocks unattended reboots entirely - waits indefinitely for F1.

Audible F1-prompt signal, real hardware, 2026-06-07: at the F1 prompt the Vostro emits loud beeps, typically three, from the onboard speaker/buzzer. This is useful as a host-independent confirmation signal because it does not depend on USB-HID enumeration or LED state.

USB power/enumeration timing, real hardware 2026-06-10 (historical observation, **superseded** by
the corrected F1 scope at the top of this file: warm reboot and normal poweroff work, cold-from-rest
does not): a **warm reboot** with the S3-Zero on the target's USB did NOT trigger the F1 bypass, but a full **power-off -> power-on** did. Interpretation: on a warm reboot the Vostro does not re-power / re-enumerate that USB port early enough (or at all) for the S3 to present HID during the F1 window, whereas a cold boot does. Operational implication: the recovery path is validated for cold boots only; warm reboots may silently fail to re-arm the injector. Record port choice and warm-vs-cold behavior per installation.

Cold-from-rest timing variant, observed 2026-06-12: after AC reconnect plus a multi-minute wait
before power-on, the S3 appeared to enumerate around 15-16 seconds and the BIOS requested F1 around
24-25 seconds. The production `200-8000 ms` enum-relative window missed that prompt. A development
LittleFS config with a continuous `200-14000 ms` window was flashed on 2026-06-12; validation of the
same cold-from-rest scenario is pending. No durable `runs.log` existed in the read-back LittleFS
image, so these timings remain operator-observed rather than run-report anchored.

Console interference incident, 2026-06-12: reconnecting the S3 while Linux was already running
started the same enum-relative F1 stream intended for POST. On the serial login this appeared as
repeated `A` input until the injection window ended, making the console temporarily unusable. The
extended window also failed the cold-from-rest bypass. Operational decision: this installation
sets `f1_enabled=false`; cold-from-rest F1 bypass is unsupported until a signal independent of USB
enumeration can gate injection.

## Serial port

Native serial: not present on consumer Vostro models.
USB-serial dongle: viable via any available USB port.
Internal header: unknown, needs investigation.

## Headers

Power SW / Reset SW: standard 2-pin headers on motherboard. Location varies by sub-model.

## BIOS

Vendor: Dell
Known bench version: A04
USB HID enumeration: expected early in POST - Dell consumer BIOS historically reliable.

## Notes

- Run discovery mode before executing any profile
- F1 window appears approximately 4-8 seconds after power-on, varying by installed hardware
- NumLock state change expected as OS load confirmation

## Profiles

- [profiles/f1_bypass.femto](profiles/f1_bypass.femto) - bypass F1 POST error (draft, not calibrated)
