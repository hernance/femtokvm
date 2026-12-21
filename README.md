# FemtoKVM

**Screenless boot assistance and Linux LAN rescue with an ESP32-S3.**

The goal is to keep headless machines online and recover connectivity without
human presence. Unattended recovery remains experimental. The Dell Vostro
14-5480 bench validated F1 replay on warm reboot and normal poweroff, plus
manually armed LAN rescue with Linux running. Cold and fast power cycles
can block F1. Community run reports help calibrate profiles and identify
machines where a particular intervention cannot work.

## Try Linux rescue

This update is an **experimental source distribution**. It includes a terminal
wizard, a portable Linux kit and an offline host and board inventory. New
S3 Zero rescue configurations include a read-only FEMTO USB drive. The
combined USB drive and console still need physical acceptance testing.

From a Git clone on macOS or Linux with Python 3.10+, run these local checks.

```sh
tools/femtokvm --help
tools/femtokvm doctor
tools/femtokvm images
tools/femtokvm package
```

An empty image list is expected on first use. The kit goes to
`dist/femtokvm-rescue.tar.gz`. Packaging works without a board or PlatformIO.
The full diagnostic also checks Git, SSH and PlatformIO. To keep operator
records, run `tools/femtokvm init` before your first installation.
Use `tools/femtokvm new` for guided board setup. Settings default to
`~/.femtokvm`. Keep this directory and its backups private.

- [Build a local reusable image](catalog/README.md) with PlatformIO.
- [Install the helpers and open a console](docs/RUNBOOK.md#arming-the-cdc-console-bridge).
  Linux must be running. A local operator must authorize the temporary console.
- [Alta y rescate de equipos](docs/ALTA_EQUIPOS.md) and
  [inventario, préstamos y recuperación](docs/OPERACION.md) cover both paths in Spanish.

In a clean Git clone, `make test-restore` builds a real rescue image and restores
two synthetic configurations. It requires the pinned build dependencies. It
does not contact target hosts or write to USB.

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

The Vostro v0.9.0 acceptance report remains pending. The rescue wizard and
USB kit are separate from that deployment. Optional liveness reporting goes
to an operator-selected syslog destination and defaults to off.

## Contributing

You do not need to write code to contribute. Device profiles, discovery logs, run reports, BIOS/version notes, and documented bad candidates are valuable. The architecture assumes this knowledge can become a major part of the system's value, but the MVP does not assume that such a community already exists. See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

MIT, for the whole repository. See [LICENSE](LICENSE). The vendored Kconfiglib under `tools/kconfig/` keeps its own ISC license notices.
