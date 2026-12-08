# FemtoKVM

Minimalist KVM with no Video or Mouse.

**The objective:** keep a remote, headless machine on the network — and recover it without anyone present. Keystroke injection is the mechanism, not the goal.

**Where it stands:** what works today, on real hardware, is the narrow first case. An ESP32-S3 plugged into a Dell Vostro 14-5480 presses F1 at the BIOS "Press F1" POST prompt on warm reboot and normal poweroff, and records a run report of what it did. It does not work when the laptop starts cold from rest: the BIOS ignores USB-HID keys at that POST stage. The broader objective, unattended recovery, is not yet validated on silicon; it needs hardware with a recovery channel independent of WiFi (serial, BMC, power header), which this no-serial laptop does not have. So the Vostro validates the blind-HID *substrate*, not the full guardian. Details in [Status](#status).

Run reports are not exhaust: they are meant as the input to the other half of the design, a community process that calibrates timings, identifies bad candidates, compares BIOS behavior, and turns repeated runs into reusable profiles.
For the base node and current MVP: no cloud, no proprietary hardware, just an ESP32-S3 and a USB cable.

## What it does

FemtoKVM is an ESP32-S3 device that enumerates as a USB keyboard and replays small, device-specific scripts created by the user or the community.

It is intentionally blind and screenless: no video capture, no mouse, no attempt to read the UI. The value is in handling predictable paths where seeing the screen adds little and timing matters more than interactivity.

The base loop is simple:

```
wait for HID enum
delay if needed
replay keys
record weak confirmation signals
write a run report
```

Weak confirmation means things like HID enumeration, LED state changes, and timestamps. Strong confirmation remains manual: the user decides whether the machine actually booted.

That is the current substrate. In this repo, `autonomous guardian` means progressively more unattended recovery loops built from repeatable interventions plus bounded confirmation signals on hardware that supports them. It does not mean general autonomous remediation across arbitrary machines. The Dell Vostro MVP does not prove that broader claim yet.

Video and mouse are absent by design.

## Why

- iDRAC / iLO: proprietary, expensive, requires specific server hardware
- PiKVM / JetKVM: excellent but assume a human is watching the screen
- FemtoKVM: cheaper screenless intervention for predictable cases today; broader autonomous recovery remains a thesis to validate

## Hardware

- Node (one per server): Waveshare ESP32-S3 Zero — ~$5 USD
- Dev / Lab: ESP32-S3 DevKitC — ~$15 USD
- Hub (future, rack deployments): industrial ESP32 relay module

Any ESP32-S3 works. No proprietary hardware required.

## MVP case

```
Dell Vostro 14-5480 asks for F1 on every reboot
  → ESP32-S3 is already powered
  → BIOS enumerates it as USB keyboard
  → FemtoKVM replays F1 with calibrated timing
  → run report records enum, key replay, LED events, timestamps
```

F1 is a good first profile because it is idempotent and non-destructive. If the timing is right, it should unblock unattended boot on a real machine with hardware in hand.

## Try it without hardware

Requirements: `make`, Python 3 and [PlatformIO](https://platformio.org/) (`pip install platformio`).

```bash
make ci                                               # host tool tests, validation of every instance, native firmware unit tests
make validate-config INSTANCE=example-blank-s3-zero   # resolve and validate the minimal example instance
make build-instance  INSTANCE=example-blank-s3-zero   # compile its firmware (the first run downloads the ESP32 toolchain)
```

Compare two of the run reports captured on the Vostro bench:

```bash
tools/femtokvm-report-diff \
  knowledge/devices/dell/vostro-14-5480/run-reports/run-0416.json \
  knowledge/devices/dell/vostro-14-5480/run-reports/run-0419.json
```

With hardware in hand: wiring is in [`docs/WIRING.md`](docs/WIRING.md), building and flashing an
instance in [`docs/INSTANCE_CONFIG.md`](docs/INSTANCE_CONFIG.md), and
[`docs/RUNBOOK.md`](docs/RUNBOOK.md) is the runbook of the one real deployment. Key injection is
off by default (`f1_enabled: false`) and has to be enabled explicitly per installation.

## Discovery and profiles

FemtoKVM has two useful outputs:

- a reusable profile for a known machine / issue
- a discovery report that helps calibrate or reject a candidate device

Discovery logs and run reports are not side artifacts. They are the substrate for community-maintained knowledge.

Community knowledge is not limited to successful profiles. Bad candidates, unstable BIOS versions, missing signals, and non-repeatable timing windows are first-class outputs.

The intended pipeline is: run a blind intervention, record a report, compare repeated results across devices or BIOS versions, then either publish a reusable profile or mark the machine as a bad candidate.

## Repository structure

See [`AGENTS.md`](AGENTS.md) for the canonical, current structure and agent rules. Summary:

```
femtokvm/
├── firmware/               — ESP32-S3 code (PlatformIO): supervisor + modules;
│                             lib/femto_core (shared helpers); native tests in firmware/test
├── packages/               — host-side core/capability/recipe catalog
├── templates/              — initial package selections (blank, vostro-14-5480,
│                             linux-lan-rescue, wol)
├── instances/              — reproducible per-device selections; no secrets
├── tools/                  — instance configurator, operational helpers, CI hooks
├── examples/               — operator project skeleton
├── knowledge/              — community device data (knowledge/devices,
│                             knowledge/recovery; ADR-012)
└── docs/
    ├── MANIFEST.md         — design philosophy and principles
    ├── ADR.md              — architecture decisions
    ├── FEMTOSCRIPT.md      — profile language specification
    ├── PROFILE_FORMAT.md   — profile format reference
    ├── PROFILE_AUTHORING.md — how to create a profile (discovery-first)
    ├── HOW_TO_SUBMIT_A_RUN_REPORT.md — capture + contribute a run report
    ├── INSTANCE_CONFIG.md  — menuconfig/package/instance workflow
    ├── RUNBOOK.md          — operational procedures (flash, deploy, rescue)
    ├── WIRING.md           — hardware connection guide
    ├── MIGRATION_v0.2.md   — moving instances to an operator project
    └── MVP.md              — v0.1 scope and task list
```

## CI

There is no hosted CI runner, so CI is a local, canonical
gate: **`make ci`** (python tools tests + per-instance validation + native unity
tests) must pass before every push; a repo-versioned pre-push hook
(`make install-hooks`) enforces it. **`make verify-builds`** builds every
instance and is required before a release, flash, or firmware/package/instance
change. See the "Agent CI gates" section of [`AGENTS.md`](AGENTS.md).

## Status

**Objective:** keep a remote, headless machine on the network and recover it without
human presence. Keystroke injection is the mechanism, not the goal.

**Validation status (on the Dell Vostro 14-5480):** the blind-HID F1 substrate WORKS
on **warm reboot and normal poweroff** (host stays plugged in) — the operator's ~80%
case. It does **NOT** work on cold-from-rest / fast poweroff: the BIOS blocks HID
keystroke *delivery* at that POST stage (confirmed hardware finding). That cold/fast
gap is documented; its only path is matrix-level injection (working name FemtoAppendix,
not part of this repository), deferred.
The autonomous guardian loop remains **inert by construction** on this Tier 0 target:
without an independent channel there is no way to prove the host is wedged. OTA is
validated hands-off on silicon; bootloader rollback is inert with the Arduino Update
path (characterized) and the safety model is manual re-OTA.

**MVP scope (current):** Tier 0 blind HID replayer with run reports, weak
confirmation signals (HID enum, LEDs, timestamps), discovery logs, and the
instance/package configuration workflow. The guardian ladder
(NOMINAL→DEGRADED→RECOVERING→ESCALATING→OFFLINE, ADR-014/015) is target
architecture, not implemented. LAN rescue via the serial-console bridge (ADR-018/019)
is shipped; see [`docs/RUNBOOK.md`](docs/RUNBOOK.md).

First target: Dell Vostro 14-5480 F1 POST bypass.

Instance-specific firmware is selected with a host-side `make menuconfig`
workflow. See [`docs/INSTANCE_CONFIG.md`](docs/INSTANCE_CONFIG.md). Package
metadata and templates do not run on the ESP32-S3; disabled capabilities are
compiled out, while selected recipes are stored in LittleFS.

Near-term production target: v0.9.0 runs on the Vostro, but its acceptance evidence is pending.
The next release, 0.9.1, closes it: a clean recorded production release of the USB-HID-only
**warm/normal** scope, plus the liveness design already in the firmware: a heartbeat pushed to the operator's OWN syslog
(config-gated, runtime default-off) + a main-loop task-WDT — **not** an always-on HTTP `/health`
server (that superseded design exists only under the mutually-exclusive WOL capability).

## Contributing

You do not need to write code to contribute. Device profiles, discovery logs, run reports, BIOS/version notes, and documented bad candidates are valuable. The architecture assumes this knowledge can become a major part of the system's value, but the MVP does not assume that such a community already exists. See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

MIT, for the whole repository. See [LICENSE](LICENSE). The vendored Kconfiglib under `tools/kconfig/` keeps its own ISC license notices.
