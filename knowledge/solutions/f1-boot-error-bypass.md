---
id: f1-boot-error-bypass
problem: POST error blocks unattended boot
tier: 0
capabilities:
  - core.keystroke-engine
recipe: packages/recipes/official/dell/vostro-14-5480/f1-skip/
device_models:
  - dell/vostro-14-5480
validated: true
evidence: knowledge/devices/dell/vostro-14-5480/run-reports/
---

# f1-boot-error-bypass

The target BIOS halts at a POST error prompt (e.g. "Press F1 to continue") and waits
for a keypress. Without it the machine never boots. FemtoKVM enumerates as a USB-HID
keyboard early in POST and injects the required key, unblocking the boot without human
presence.

## Tier

**0 — blind**. There is no independent channel to confirm the host booted. The device
observes HID enumeration and replays the key within the configured window. Whether the
boot proceeded is inferred from timing and from any subsequent network activity of the
target, not confirmed by FemtoKVM itself. `boot_succeeded` is always `null` on Tier-0
hardware.

## Preconditions

- ESP32-S3 powered and connected to the target's USB port **before** the target is
  powered on (or before reset). The HID device must enumerate before the BIOS prompt
  appears.
- `config.json` in LittleFS: valid WiFi credentials so the run report is delivered.
- The correct recipe compiled into the firmware (see `recipe` above).
- Power source for the ESP that is independent of the target (power bank, USB standby,
  +5VSB rail). If the ESP is powered by the target's USB it will lose power at the same
  time as the target.

## Operator playbook

This solution is fully automated once deployed. No operator action is required at
recovery time.

1. Provision the device with the F1-skip recipe and valid `config.json`.
2. Connect ESP native USB → target USB port. Power the ESP independently.
3. Power on (or reboot) the target.
4. Confirm via the syslog sink that a run report arrived with `ENUM → KEY_F1 ×N →
   SETTLE_END`. Use `tools/femtokvm-syslog` on any machine that the ESP can reach
   over UDP, or `make watch` if the sink is the bench relay.

The device replays the key on every power cycle without further configuration.

## Known limitations

- On the Dell Vostro 14-5480 the bypass works on warm reboot and normal poweroff. It does
  **not** work cold-from-rest / after a fast poweroff: the BIOS ignores USB-HID keys at that
  POST stage. See `knowledge/devices/dell/vostro-14-5480/DEVICE.md`.
- Confirms only the substrate (reliable HID injection), not that the OS booted.
  For boot confirmation a Tier-1 or higher setup is required.
- The key and timing window are recipe-specific. The Dell Vostro 14-5480 F1-skip
  recipe is validated; other BIOS variants need their own recipe and run-report
  evidence before claiming `validated: true`.
- If the BIOS prompt appears outside the configured `f1_window_start_ms` /
  `f1_window_end_ms` window the injection misses. Calibrate from discovery-mode
  run reports.

## Device-specific notes

**Dell Vostro 14-5480 / BIOS A04 / Linux Mint 22.3**
Validated 2026-06-07 on both ESP32-S3 DevKitC-1 and Waveshare ESP32-S3-Zero.
Window: 200–8000 ms, 40× KEY_F1, 200 ms interkey. See
`knowledge/devices/dell/vostro-14-5480/DEVICE.md` and run reports
`run-0416` through `run-zero-0001`.
