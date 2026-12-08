# AGENTS.md — FemtoKVM Project Context

This is the canonical repository instruction file for all coding agents.
Tool-specific instruction files may point here and add only tool-specific behavior; they must not
duplicate or redefine shared project rules. Update shared rules here.

## What this project is

Built on ESP32-S3. No video. No mouse. No cloud dependency.

**Objective (the project's genesis).** Guarantee that a remote, headless machine keeps network
access, and recover it without human presence. Keystroke injection is the mechanism, not the goal.
This is the purpose the project exists to serve; it is not a claim about what the current firmware
already does.

**Validation status (honest).** The Dell Vostro 14-5480 has validated the blind-HID F1 substrate
on real ESP32-S3 hardware and the manually armed OS-up LAN rescue path. It has not validated the
autonomous guardian objective. On this no-serial consumer target, the full guardian loop remains
**inert by construction** because there is no independent channel to prove the host is wedged.
The open empirical question is which hardware tier makes the guardian viable, valuable and safe
at once.

In this repo, `autonomous guardian` means progressively more unattended recovery loops built from
repeatable interventions plus bounded confirmation signals on hardware that supports them. It does
not mean general autonomous remediation across arbitrary machines.

## Git and operations

Deployment and operational procedures live in `docs/RUNBOOK.md`. Read the relevant procedure
before remote Git, deployment, flashing, or hardware work. Do not copy volatile host addresses,
credentials, or machine-specific paths into this file.

## Repository structure

```
femtokvm/
├── AGENTS.md                  — this file
├── CLAUDE.md                  — Claude compatibility pointer (no independent rules)
├── README.md
├── CONTRIBUTING.md
├── Makefile                   — instance workflow entry points (init/build/flash/test-config)
├── firmware/                  — ESP32-S3 code (PlatformIO)
│   ├── src/                   — supervisor + modules (hid_kbd, hid_monitor, net, ota,
│   │                            persist, rescue_cdc, cdc_bridge, cdc_arm_gate, wol, ...)
│   ├── lib/femto_core/        — shared helpers (config parse, run report, status LED)
│   ├── test/                  — native tests (config_parse, rescue_lifecycle, ...)
│   ├── data/                  — LittleFS assets (config.example.json; live config ignored)
│   └── platformio.ini
├── packages/                  — host-side core/capability/recipe catalog
├── templates/                 — initial package selections (blank, vostro-14-5480, linux-lan-rescue, wol)
├── instances/                 — reproducible per-device selections; no secrets
├── tools/                     — instance configurator, vendored Kconfiglib, operational helpers
├── examples/                  — operator project skeleton
├── knowledge/                 — community device data (ADR-012)
│   ├── boards/                — board descriptors used by the instance tooling
│   ├── devices/               — per-device data
│   │   └── dell/
│   │       ├── vostro-14-5480/
│   │       │   ├── DEVICE.md · serial.json · profiles/ · run-reports/
│   │       └── optiplex-t11/
│   ├── recovery/              — network recovery commands per distro
│   └── solutions/             — tested solutions per device/problem
└── docs/
    ├── MANIFEST.md            — philosophy and design principles (v0.5)
    ├── ADR.md                 — architecture decisions (ADR-001 to ADR-019)
    ├── FEMTOSCRIPT.md         — language spec (v0.1)
    ├── MVP.md                 — v0.1 scope and task checklist
    ├── PROFILE_FORMAT.md      — profile format reference
    ├── PROFILE_AUTHORING.md   — discovery-first process for creating a profile
    ├── HOW_TO_SUBMIT_A_RUN_REPORT.md — capture + contribute a run report
    ├── INSTANCE_CONFIG.md     — menuconfig/package/instance workflow
    ├── RUNBOOK.md             — operational procedures (flash, deploy, rescue)
    ├── MIGRATION_v0.2.md      — v0.2 platform/project split migration notes
    └── WIRING.md              — hardware connection guide (partial: no photos or header pinouts yet)
```

## Key design decisions (summary)

See `docs/ADR.md` for full record.

- ESP32-S3 native USB HID, dual-core, WiFi
- FemtoScript: native profile format (not DuckyScript — see ADR-003). Commands: DELAY, STRING, keynames, REM, DEFAULT_DELAY + extensions: WAIT_FOR_HID_ENUM, WAIT_FOR_LED, REPORT_EVENT, ON_TIMEOUT
- Two modes: Discovery (characterize unknown device) and Profile (execute known sequence)
- Action/confirmation split: replay keys, then collect weak confirmation via HID enum, LEDs, and timestamps
- Firmware is structured as a long-running supervisor with a bounded append-only event log. The shipped state machine models the inject-and-confirm run lifecycle (BOOT→WAIT_ENUM→INJECT→SETTLE→FLUSH→IDLE); the NOMINAL→DEGRADED→RECOVERING→ESCALATING→OFFLINE supervision *shape* (ADR-014/ADR-015) is the target architecture, not yet implemented. On Tier 0 hardware only the inject-and-confirm path is exercised in v0.1.
- Run reports written to flash incrementally as JSON
- Telemetry opt-in always, no silent reporting. "Telemetry" means reporting to THIRD parties; a subsystem reporting its own state to the operator/owner's own syslog (opt-in, operator-controlled destination) is not telemetry — it is a live subsystem doing what live subsystems do. Default-on, or an undisclosed/remote/third-party destination, is prohibited.
- Bad candidate is a valid first-class result
- Community knowledge is half the project value

## Current MVP model

For the Dell Vostro 14-5480, FemtoKVM is a Tier 0 blind HID replayer. This MVP does not validate autonomous recovery in general. It validates only the substrate question: can an already-powered ESP32-S3 enumerate as USB HID early enough to replay F1 reliably and produce discovery logs good enough to calibrate a community profile?

## Editorial discipline

- The connectivity-guardian **objective** is the project's genesis and stands as its purpose. What is unvalidated is *where* the guardian is viable (which hardware tier), not *whether* the project pursues it. State the objective as objective; state validation status separately; never state the guardian as a capability the current firmware already delivers.
- Treat the Dell Vostro F1 bypass as evidence for the blind HID substrate only — not as proof of the guardian.
- Do not present the MVP as proof of broad autonomy.
- Do not degrade the project into "just a script replayer" either; the logs, profiles, heuristics, and weak confirmation model exist because the broader thesis is still live.
- Do not describe the community as generic support or optional contributions. In this repo, the community is part of the system architecture because it converts raw run reports into device knowledge, profile stability judgments, BIOS/version comparisons, and candidate exclusion rules.
- Treat negative community findings as product knowledge, not as failed adoption. A documented bad candidate is a successful output of the system.

## Open / Proposed ADRs

- ADR-007 (Open): WAIT_ implementation — leaning Option A (RTOS task suspension), not final
- ADR-008 (Open): Web interface minimum scope — defined in MVP.md tasks
- ADR-014 (tier model) and ADR-015 (audit-log + physical-ARM baseline) are ratifiable engineering constraints, not vision. They DO shape firmware architecture from day one: the long-running supervisor and its append-only event log exist; the NOMINAL→DEGRADED→RECOVERING→ESCALATING→OFFLINE ladder remains target-shape until Tier 1+ hardware validates the escalation loop. Do not build the full supervisor before the substrate is validated.
- ADR-016 (SPA control-plane concealment): future / optional, networked builds only. Does not drive MVP scope or architecture.
- ADR-017 (Proposed): three-layer doc contract (Objective / Validation-status / MVP-scope) — the anchor for how these docs separate genesis from capability. See `docs/ADR.md`.
- ADR-018 (Accepted 2026-06-08; superseded by ADR-019): serial-console (TTY) bridge over USB-CDC + WiFi tunnel — shipped as the LAN rescue console for "OS up, network down" recovery, armed by a local root script (console-ARM baseline, per ADR-015).
- ADR-019 (Accepted 2026-06-15): rescue PSK is ephemeral per-arm — supersedes ADR-018's static TLS-PSK. Generated fresh at every ARM, delivered only via the SAS-encrypted bundle (SAS hardened 40→60 bits); no persistent secret on device or operator disk. See `docs/ADR.md`.

## Current focus

**Validated on hardware (2026-06-14/15):** On the Dell Vostro 14-5480 the USB-HID F1 bypass
**WORKS on warm reboot and normal poweroff (host stays plugged in)** — the operator's ~80% case.
It does **NOT** work on **cold-from-rest / fast poweroff**: the BIOS blocks HID keystroke
*delivery* at that POST stage (confirmed hardware finding, not firmware-tunable). That cold/fast
gap is a documented limitation; the only path to it is matrix-level injection (FemtoAppendix),
**deferred until further notice**.

> Correction (2026-06-15): an earlier version of this section said to validate cold-from-rest with
> a specific build and that "warm-reboot F1 bypass is unsupported" — **both were wrong**. That build
> was never actually flashed (stale-firmware trap); warm/normal is exactly what works, cold/fast is
> what's blocked. Do not chase cold-from-rest as an immediate validation target.

**Immediate:** v0.9.0 runs on the Vostro, but its acceptance evidence is pending. Cut 0.9.1 as a
clean recorded production release of the USB-HID-only **warm/normal** scope. Acceptance is on warm reboot / normal poweroff
(record cold/fast as a known fail, do NOT read it as "cold works"). Liveness: use the
**liveness-beat to the operator's own syslog + task-WDT** design (already in the firmware)
— do NOT implement the superseded `/health` HTTP endpoint (that design exists only under the WOL
capability).

**OTA:** validated hands-off on silicon; the operator's bar — "if a firmware fails, push a new one
over the air and it runs" — is met. Bootloader auto-rollback is **INERT** with the Arduino Update
path (characterized) and **deferred**; the safety model is manual re-OTA.

**Status LED:** the "lying red" is resolved — green now means "the device did its job" (not "host
confirmed"). One unit's onboard LED has R↔G swapped (needs a 2nd S3-Zero to
generalize); trust device function / the liveness beat over this unit's LED.

Do not block on the full FemtoScript parser or the broader guardian.
See `docs/WIRING.md` before touching hardware.

## Agent CI gates (canonical: `make ci`, no hosted runner)

- Before every push, agents must run `make ci`; `pio` is required and failure blocks the push.
- Before a release, flash, or firmware/package/instance/PlatformIO change, agents must run `make verify-builds`.
- Do not bypass the repository pre-push hook with `--no-verify`; fix the gate or report its blocker.
- The gate assumes a dev machine with `make` + `pio` (~30s warm). Pushing from a machine that
  genuinely cannot run it: use `--no-verify` **and record it** in the commit message — an
  unverified push must be traceable.

## What NOT to do

- Do not add video capture
- Do not add mouse emulation
- Do not store credentials on the device
- Do not add automatic telemetry or silent reporting (reporting to THIRD parties). A subsystem emitting its own state to the operator's own syslog, opt-in and to an operator-chosen destination, is allowed — see the telemetry definition under "Key design decisions"
- Do not add cloud dependency
- Do not design a PCB before community establishes hardware consensus

## Hardware for development

- Dev: ESP32-S3 DevKitC (UART port → dev machine, USB port → target server)
- Production: Waveshare ESP32-S3 Zero
- Power during timing-isolation tests: USB power bank, not the target machine
- Installed power source: an explicit per-installation decision; the current Vostro uses target USB
- First target: Dell Vostro 14-5480 series

## Positioning

Complementary to JetKVM/PiKVM, not competitive. Those require a human watching the screen. FemtoKVM covers the cheaper screenless cases where the action is already known and the main problem is replaying it reliably.

## License

MIT for the whole repository (see `LICENSE`). Vendored Kconfiglib under `tools/kconfig/` keeps its
ISC notices.
