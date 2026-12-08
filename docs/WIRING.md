# Wiring Guide — FemtoKVM MVP

Status: partial — the dev and production USB setups below were used on the bench; photos and
header pinouts are still missing (see "To be documented")

---

## Dev setup (ESP32-S3 DevKitC)

The DevKitC has two USB-C ports. This is the key advantage for development.

```
[Dev machine] ──USB-C──► [UART port on DevKitC]   ← compile, flash, serial monitor
[Target server] ◄──USB-C── [USB port on DevKitC]   ← HID emulation (keyboard)
[USB power bank] ──USB-C──► [either port]           ← power source during testing
```

Do not power the DevKitC from the target server. If the server is off, the DevKitC loses power and the timing counter resets — coupling the device boot to the server boot in an unpredictable way.

## Which port is which on the DevKitC

The ESP32-S3 DevKitC-1 has:
- `USB` port (near the top of the board): native USB, used for HID emulation → goes to target
- `UART` port (near the bottom): USB-to-serial bridge, used for flashing and debug → goes to dev machine

Verify with the Espressif DevKitC-1 pinout diagram before connecting. The silk screen labels vary by board revision.

## Production setup (Waveshare ESP32-S3 Zero)

The Zero has a single USB-C port. This port is used for HID emulation (target connection).

Power options:
- +5VSB from ATX PSU (purple wire, always-on standby) — preferred for permanent install
- USB power bank — preferred for testing
- 5V from target USB — only if target is always on before FemtoKVM needs to act

The Zero has no UART bridge: it is flashed over the same native USB port in manual download mode. See `docs/RUNBOOK.md` ("Flashing / replacing the Zero") and `tools/femtokvm-flash-zero`.

## Power/Reset header connection (optional for MVP v0.1)

Not required for the F1 bypass MVP — manual power-on is acceptable for initial testing.

When implemented: two optocouplers (PC817 or similar) connect GPIO pins on the ESP32-S3 to the Power SW and Reset SW pins on the motherboard header.

```
ESP32 GPIO → Optocoupler → Motherboard Power SW header (2-pin)
ESP32 GPIO → Optocoupler → Motherboard Reset SW header (2-pin)
```

Never connect ESP32 GPIO directly to motherboard headers without isolation. Voltage levels and ground references differ between machines.

Pinout for common header types: to be documented by community per model in `knowledge/devices/<vendor>/<model>/DEVICE.md`.

## Serial connection (optional for MVP v0.1)

Not required for F1 bypass MVP. Required for network recovery features (v0.2+).

For machines with native RS-232 (DB9):
- MAX3232 level shifter required (RS-232 is ±12V, ESP32 is 3.3V)
- Connect MAX3232 TX/RX to ESP32 UART pins

For machines with 3.3V TTL serial header (common on server motherboards):
- Direct connection to ESP32 UART pins, no level shifter needed
- Verify voltage level before connecting

For machines without native serial:
- USB-to-serial dongle on target's USB port
- Dongle appears as /dev/ttyUSBx on Linux, COM port on Windows
- No additional wiring on FemtoKVM side — serial recovery commands go through the HID channel to interact with the OS

## To be documented

- [ ] Confirmed pinout for Dell Vostro 14-5480 internal headers
- [ ] Photo of DevKitC with cables attached for first test
- [ ] ATX +5VSB tap cable construction
- [ ] Optocoupler circuit for Power/Reset
