# Architecture Decision Records

---

## ADR-001: ESP32-S3 as primary MCU

**Status:** Closed

**Decision:** ESP32-S3 (Waveshare Zero for production, DevKitC for development).

**Rationale:** Native USB OTG support eliminates the need for a secondary MCU (ATmega32U4) for HID emulation. Dual-core allows USB stack on one core and sensor monitoring on the other without contention. Available locally in Argentina at acceptable price point.

**Rejected alternatives:** ESP8266 (no native USB), ESP32 original (no USB OTG), Raspberry Pi Zero (cost, complexity, boot time).

---

## ADR-002: WiFi only, no wired network

**Status:** Closed

**Decision:** WiFi is the only network interface on the Node SKU.

**Rationale:** Additional cables defeat the purpose of a compact dongle. The Hub SKU (future) may add Ethernet for rack deployments where WiFi is unreliable.

---

## ADR-003: FemtoScript as native profile format

**Status:** Closed

**Decision:** FemtoScript is FemtoKVM's own profile format. It is not DuckyScript and claims no compatibility with any third-party tool.

**Rationale:** See "FemtoScript is the native format" in `MANIFEST.md`.

**Extensions defined:**

`WAIT_FOR_HID_ENUM [timeout_ms]`
Blocks execution until USB HID enumeration completes on the host. This is t=0. Any DELAY before this is unreliable. Default timeout: 30000ms.

`WAIT_FOR_LED <NUMLOCK|CAPSLOCK|SCROLLLOCK> <ON|OFF> [timeout_ms]`
Blocks until the specified LED state is set by the host. On timeout, marks current step as FAILED in the run report and continues or halts depending on profile configuration. Default timeout: 60000ms.

`REPORT_EVENT <label>`
Inserts a timestamped marker into the run report. Labels are free-form strings. Used by the community to correlate events across different hardware.

`ON_TIMEOUT <HALT|CONTINUE|RETRY>`
Sets behavior when a WAIT_ command times out. Default: HALT.

**Open question:** Whether to implement WAIT_ as blocking with RTOS task suspension or as async state machine steps. See ADR-007.

---

## ADR-004: Two operating modes

**Status:** Closed

**Decision:** Discovery mode and Profile mode are explicit, user-selected states.

**Rationale:** Conflating them creates ambiguity in run report interpretation. A report from discovery mode is raw data. A report from profile mode is a pass/fail result. They serve different purposes in the community database.

**Mode selection:** Via web interface. No automatic mode detection. The user declares what they are doing.

---

## ADR-005: Run report schema

**Status:** Closed — schema amended (2026-10-30, see Amendment below)

**Amendment (2026-10-30): the shipped schema is `femtokvm.run-report/0.2`, documented here to match firmware.**

The "Minimum required fields" block below is the *original v0.1-design* shape. The firmware
that shipped and was validated on the Vostro emits a materially different schema, by
deliberate design evolution, not drift. The code (`firmware/lib/femto_core/run_report.cpp`,
`rr_serialize_json`) is the source of truth; `firmware/test/test_run_report` pins it. What
actually ships:

```json
{
  "schema": "femtokvm.run-report/0.2",
  "device_label": "operator string",
  "fw_version": "build-id",
  "mode": "discovery",
  "bios_version": "string",
  "reset_reason": "POWERON|SW|PANIC|WDT|...",
  "f1_enabled": true,
  "device_boot_id": 0,
  "device_uptime_at_enum_ms": 0,
  "run_id": 0,
  "events": [ [0, "ENUM"], [1200, "KEY_F1"], [2500, "LED_CHANGE", "NUMLOCK", "ON"] ],
  "led_final": { "numlock": false, "capslock": false, "scrolllock": false },
  "wifi": { "rssi_dbm": -55, "disconnects": 0 },
  "boot_succeeded": null
}
```

(`truncated` is **optional**: emitted as `"truncated": true` only when the event ring
overflowed; absent otherwise.)

Differences from the original block and *why* they changed:
- **Events are arrays `[t_ms, EV_NAME, *extra]`, not objects.** Compactness: a full Vostro
  report must fit one WiFiUDP datagram (see `test_full_vostro_report_fits_wifiudp_datagram`).
  Event names: `ENUM, RADIO_QUIESCE, KEY_F1, KEY_SENT, LED_CHANGE, WINDOW_END, SETTLE_END,
  NO_ENUM, REPORT_EVENT, TIMEOUT`.
- **`boot_succeeded` is always `null`, replacing `result: SUCCESS|...`.** The firmware never
  decides success — that is strong confirmation, which stays the operator's call (core
  MANIFEST principle). A firmware-emitted `result` would have overclaimed.
- **Boot identity fields** (`device_boot_id`, `run_id`, `device_uptime_at_enum_ms`,
  `reset_reason`) replace the single `started_at_ms`, so repeated cold-boot runs are
  distinguishable and correlatable.
- **`device_label` / `fw_version`** rename `device_id` / `firmware_version`.
- **Added:** `bios_version`, `f1_enabled`, `led_final`, `wifi{}`, and the optional
  `truncated` — weak confirmation + run context the original block lacked.
- **`profile` and `submitted` were dropped.** No profile-mode runtime shipped in v0.1 (`mode`
  is always `"discovery"`), and sharing is an out-of-band operator action (the report is sent
  to the operator's own syslog, opt-in), so no on-report `submitted` flag is needed.

**The storage behavior also changed from the original block.** The original "stored to flash
in real time... a power loss mid-execution produces a partial but valid report" is *not* what
ships: the supervisor builds the report in an in-RAM event ring during the run and serializes
once at `FLUSH` (`supervisor.cpp`), then appends the completed JSON as one line to a shared
durable log (`/runs.log`, `persist::append_durable`). A power loss mid-run therefore yields
*no* report for that run, not a partial one — the opposite of the original rationale. The
in-RAM ring is bounded; overflow sets the optional `truncated` flag rather than dropping the
report. Treat the original "real time / one file per execution / partial-on-power-loss" text
below as historical design intent, superseded by the append-to-log model.

The companion host tooling reads this shape: `tools/femtokvm-syslog` (pretty-printer) and
`tools/femtokvm-report-diff` (timing-delta calibration). The schema minor version (`0.2`)
is bumped when the shape changes; tooling matches the `femtokvm.run-report/` family prefix.

---

**Original decision (v0.1 design — superseded shape, kept for the record):**

**Decision:** JSON, stored to flash in real time, one file per execution.

**Rationale:** Writing to flash incrementally means a power loss mid-execution produces a partial but valid report rather than nothing. JSON is human-readable and easy to parse for the repository tooling.

**Minimum required fields:**
```json
{
  "schema_version": "1",
  "device_id": "user-defined string",
  "profile": "profile name or null for discovery",
  "mode": "discovery|profile",
  "firmware_version": "semver",
  "started_at_ms": 0,
  "events": [
    {
      "t_ms": 0,
      "type": "HID_ENUM|LED_CHANGE|KEY_SENT|REPORT_EVENT|TIMEOUT|ERROR",
      "detail": {}
    }
  ],
  "result": "SUCCESS|FAILURE|TIMEOUT|PARTIAL",
  "submitted": false
}
```

**Telemetry:** `submitted` field tracks whether the user has opted to share this report. Set to true only on explicit user action.

---

## ADR-006: Power sourcing

**Status:** Closed

**Decision:** Primary power from +5VSB (ATX pin 9, purple wire) for desktop/tower machines. USB bus power from host as fallback. External USB power bank for standalone use.

**Rationale:** +5VSB is always live when the ATX PSU is plugged in, enabling the FemtoKVM to initiate a power-on remotely. Bus power from host only works after the machine is already on.

**Implementation note:** The Node SKU (Zero) needs a simple voltage tap cable to access +5VSB. This is a community-sourced cable variant, not built into the base hardware.

---

## ADR-007: WAIT_ primitives implementation

**Status:** Open

**Question:** Should WAIT_ commands be implemented as blocking calls with RTOS task suspension, or as steps in an async state machine?

**Option A — Blocking with RTOS:**
Simpler to read in profile scripts. The interpreter task suspends while a sensor monitor task waits for the signal. Requires careful task priority assignment to avoid starving the USB stack.

**Option B — Async state machine:**
More robust under load. Each profile step is a state with entry/exit actions and transition conditions. No blocking. More complex to implement and harder to reason about in simple profiles.

**Current lean:** Option A for MVP. The ESP32-S3 dual-core makes task isolation manageable. Revisit if USB stability issues appear during testing.

---

## ADR-008: Web interface scope for MVP

**Status:** Open

**Question:** What is the minimum web interface for the MVP to be usable?

**Proposed minimum:**
- Mode selector (Discovery / Profile)
- Device label input (free text, stored in run report)
- Profile selector (load from flash)
- Execute button
- Live event log (WebSocket stream from firmware)
- Run report viewer (last N reports)
- Submit report button (opt-in telemetry)

**Out of scope for MVP:** Profile editor, OTA firmware update, multi-device management.

---

## ADR-009: First target device

**Status:** Closed

**Decision:** Dell Vostro (14-series) F1 POST bypass as first profile.

**Rationale:** Known problem, reproducible, hardware available for testing. The F1 prompt on POST error is a common Dell behavior that blocks unattended reboots. Solving this validates the core loop: HID enum → spam key → detect OS load via NumLock.

**Known unknowns:** Exact timing between power-on and F1 window varies by BIOS version and installed hardware. Discovery mode will be used first to characterize the specific unit before writing the profile.

---

## ADR-010: Sensor architecture — core vs expansion modules

**Status:** Closed

**Decision:** Two-tier sensor architecture. Core sensors built into the Node SKU. Optional sensors via expansion module connector.

**Rationale:** Every port on a PC emits potentially useful signals. Attempting to read all of them from the base hardware produces cable sprawl, increases BOM cost, and adds complexity that most users will never need. The community will discover empirically which signals matter for which devices. The hardware must not pre-decide this.

**Core sensors (always available, no extra hardware):**

- HID LED state (NumLock, CapsLock, ScrollLock) via USB HID channel — zero additional hardware, available on every device, primary signal for OS load detection.
- UART RX for host serial port (RS-232 via MAX3232 or 3.3V TTL direct) — highest information density of any available signal. GRUB outputs here. Linux kernel outputs here. Server BIOS outputs here. One wire.

**Expansion connector (4-pin I2C + power):**

Optional modules plug into a standard 4-pin header on the Node. The base firmware exposes a module API. Community builds modules as needed.

Candidate modules (not in MVP, not prioritized, documented for future reference):
- VGA tap: H-Sync + V-Sync frequency (mode detection) + DDC/I2C (driver init timestamp)
- HDMI HPD: single pin, video subsystem active or not
- ETH link detect: optical or PHY MDIO tap, carrier state only, no traffic
- SMBus reader: temperature, voltages, fan RPM from motherboard sensors
- Speaker/buzzer: POST beep code detection

**Rejected approach:** Single Node SKU with connectors for all sensors. Reasons: cable sprawl, cost, complexity, and premature optimization before community data exists.

**Hardware interface:**
```
Node base connectors:
  - USB-C (HID to host + power in)
  - 3-pin JST (Power SW, Reset SW, GND) — model-specific cable
  - 3-pin JST (UART TX/RX/GND to host serial) — optional
  - 4-pin JST (I2C expansion: SDA, SCL, 3.3V, GND)
```

**Note on Ethernet:** The host ETH port is occupied by production traffic. Injecting the FemtoKVM into that segment is unacceptable. A passive PHY link-detect tap (reading carrier state from the PHY MDIO bus or a dedicated pin) is the only acceptable ETH sensing approach and belongs in an expansion module, not the base hardware.

---

## ADR-011: Supervision loop and network recovery objective

**Status:** Closed — objective stands; mechanism amended (2026-06-06, see ADR-017)

**Amendment (2026-06-06):** This ADR's objective statement is correct and confirmed: network
connectivity guarantee is the project's genesis. Two corrections from the 2026-06-05 / 2026-06-06
adversarial debates apply to the *mechanism*, not the objective:
1. The DEGRADED trigger below ("pings a target IP from its own WiFi … detects loss of network from
   the machine's perspective") has **inverted causality** — a device on the same WiFi cannot
   distinguish "I lost WiFi" from "the host is wedged." Safe escalation requires a readable channel
   **independent of the WiFi ping path** (see ADR-014 tiering). The no-serial Dell Vostro has no
   such channel, so on that device the loop is inert by construction.
2. Nothing here is validated on silicon. The states and recovery order are documented design, not
   confirmed behavior. ADR-017 records the Objective / Validation-status / MVP-scope separation.

**Decision:** FemtoKVM primary objective is network connectivity guarantee, not keystroke injection. The supervision loop runs continuously. Recovery escalates through defined states before declaring a machine offline.

**Rationale:** Keystroke injection is the mechanism. Network recovery is the goal. This distinction changes how the firmware is structured: supervision is always running, not only when the user sends a command.

**Supervision states:**

```
NOMINAL     — machine responds on network, passive monitoring
DEGRADED    — machine not responding, notifying user, preparing recovery
RECOVERING  — executing recovery sequence via serial port
ESCALATING  — serial recovery failed, executing reboot via Power header
OFFLINE     — machine unresponsive after reboot, human intervention required
```

**Trigger for DEGRADED:** FemtoKVM pings a user-configured target IP (typically the machine's own IP or a service port) from its own WiFi connection. Non-response for N consecutive checks (configurable) triggers DEGRADED. This approach detects loss of network from the machine's perspective, not from the network's perspective.

**False positive mitigation:** User is notified on DEGRADED. Automatic recovery actions only begin after a configurable timeout (default: 5 minutes) without user intervention. User can acknowledge and abort at any point.

**Serial recovery sequence:**
1. Attempt connection with known parameters if previously discovered
2. If unknown: force reboot via Power header, capture serial output during boot to detect baudrate and parameters automatically
3. Once connected: execute distro-appropriate recovery commands from knowledge base
4. Confirm recovery by monitoring machine IP response

**Serial parameter discovery:** Baudrate, data bits, parity, stop bits, and flow control are discovered empirically during boot output capture. Parameters are stored in the device profile in the knowledge base once confirmed. This is community-sourced knowledge, not hardcoded in firmware.

**Credentials:** Not stored on the device. When serial recovery requires login, the user is prompted via the web interface. Automated recovery without credentials is limited to pre-login actions (network service restart via systemd if autologin is configured, or reboot).

**Rejected alternative:** Fully autonomous recovery including login with stored credentials. Rejected due to security implications of storing credentials on a $5 device with no secure enclave.

---

## ADR-012: Repository structure for community knowledge

**Status:** Closed

**Decision:** Repository organized to separate firmware (code) from knowledge (community data). Contributing knowledge requires no firmware development skills.

**Structure (as decided at the time; the current tree is in `AGENTS.md`):**

```
femtokvm/
├── CLAUDE.md
├── README.md
├── CONTRIBUTING.md
├── LICENSE                 — MIT
│
├── firmware/               — ESP32-S3 code
│   ├── src/
│   ├── platformio.ini
│   └── CHANGELOG.md
│
├── knowledge/              — community-sourced data
│   ├── devices/            — one directory per device
│   │   └── dell/
│   │       └── vostro-14-5480/
│   │           ├── DEVICE.md        — description, candidate score, notes
│   │           ├── serial.json      — confirmed serial parameters
│   │           ├── profiles/        — .femto sequences for this device
│   │           └── run-reports/     — empirical execution data
│   │
│   └── recovery/           — network recovery commands by distro
│       ├── ubuntu/
│       ├── debian/
│       ├── alpine/
│       └── README.md
│
├── tools/                  — profile validator, report analyzer
└── docs/                   — design documents and ADRs
```

**Rationale for separation:** A user who only wants to add serial parameters for their server model never needs to touch firmware. Lowering contribution friction is critical — community knowledge is half the project's value.

**Recovery knowledge is orthogonal to devices.** Commands to recover network on Ubuntu are the same regardless of whether the hardware is a Dell or an HP. Separating `recovery/` from `devices/` avoids duplication.

---

## ADR-013: Brand as the protectable asset

**Status:** Closed

**Decision:** FemtoKVM brand is the primary IP protection mechanism. All technical assets (firmware, hardware designs, knowledge base) are open. The brand is not.

**Rationale:** Hardware files are copyable. Firmware is forkable. A brand cannot be cloned without legal consequence. In the open hardware space, projects that survive commoditization do so through brand trust, not through technical barriers.

**Expected scenario:** If the project succeeds, manufacturers (including Chinese volume producers) will produce FemtoKVM-compatible hardware. This is a success signal, not a threat. The brand differentiates certified, community-validated hardware from uncertified clones.

**PCB timeline:** No custom PCB until community consensus establishes the common denominator hardware. First PCB design emerges from community, not founders. Published as open hardware on PCBWay or equivalent with revenue share when ready.

**License formalization:** Resolved 2026-12-07 before public release: MIT for the whole repository, chosen to favor adoption. Supersedes the earlier direction (GPL v3 firmware, CC BY-SA 4.0 knowledge base, CERN OHL-S v2 hardware designs).

---

## ADR-014: Escalation capability tiers

**Status:** Proposed (from the 2026-06-05 adversarial design review; ratification pending)

**Decision:** Destructive escalation — an ATX power-cut, or autonomous `STRING` injection into a live OS shell — is **hard-pinned OFF in firmware** for any device that lacks a CONFIRMED readable channel *independent of the WiFi ping path*. A device's capability tier is a function of the channels it actually has:

```
TIER 0  NOTIFY_ONLY    — no independent readable channel.
                         Detect + notify only. No autonomous destructive action, ever.
                         Blind, idempotent boot-key injection (e.g. F1 spam) is allowed
                         because it is non-destructive.
TIER 1  SERIAL_OBSERVED — has an independent readable channel (native UART/RS-232 console
                         via MAX3232, 3.3V TTL header, or BMC/SOL). Can positively confirm a
                         wedged state. Autonomous serial recovery + reboot allowed.
TIER 2  FULL_CONTROL   — readable channel AND power/reset header control with confirmation.
                         Full escalation loop (ADR-011) enabled.
```

Two additional gates apply before ANY destructive action regardless of tier:
1. The device must confirm its **own** WiFi/uplink is healthy (an independent reachability check), so "I lost the network" is never silently read as "the server is down".
2. A physical ARM control must have enabled the destructive tier (see ADR-015).

**Rationale:** ADR-011's trigger pings the target *from FemtoKVM's own WiFi*, then states this "detects loss of network from the machine's perspective." The adversarial review (finding SEC-1) showed the causality is inverted: a flap of the $5 device's own 2.4 GHz radio reads as "server down" and, after the 5-minute timer, can hard-cut a **healthy** production box. The supervisor's most-probable failure mode becomes destroying the asset it supervises. The only safe fix is to gate destructive action on *positive* proof the server is wedged — and that proof requires a readable channel the device may not have. Tiering makes the guarantee honest per hardware class instead of promising autonomy the hardware cannot safely deliver.

**Consequence for ADR-009 (first target):** The Dell Vostro 14-5480 is a no-serial consumer laptop, so it is **Tier 0**. The autonomous network-recovery guardian is therefore inert on it by construction; the Vostro validates only the blind boot-key injection substrate + notification. The guardian thesis must be validated separately on Tier 1/2 hardware with a real console header.

**Relationship to ADR-011:** The supervision states (NOMINAL → DEGRADED → RECOVERING → ESCALATING → OFFLINE) still stand, but RECOVERING's destructive substeps and the entire ESCALATING state are conditioned on tier ≥ 1 / ≥ 2 respectively, plus the two gates above. ADR-011 is superseded only on the point that escalation is unconditional.

**Rejected alternative:** Keep a single autonomous loop for all hardware and rely on the 5-minute user window to catch false positives. Rejected: the window does not address inverted causality (a device whose WiFi is down also cannot deliver the notification reliably), and "an admin will just disable autonomy" collapses the product to a notifier.

---

## ADR-015: Security posture for networked builds

**Status:** Proposed (from the 2026-06-05 adversarial design review; ratification pending)

**Decision:** Any build that exposes a network control plane MUST satisfy, as a hard gate before public release:

- **Per-device unique credential** on the HTTP + WebSocket interface. No shared/default password across units.
- **Origin allowlist + CSRF protection** on the control plane.
- **TLS**, or an explicitly documented mandatory management VLAN if TLS is deferred.
- **Physical ARM control** (button or jumper) required to enable any destructive tier (ADR-014). Networked compromise alone cannot arm power-cut or shell injection.
- **Append-only audit log** of every keystroke and power/reset action, in the run report.
- **Flash encryption + Secure Boot v2** fused on any build that stores a WiFi PSK.
- **Threat model** explicitly names "attacker on the same L2 segment" as in-scope.

**Rationale:** A WiFi-controllable HID injector wired into a server's USB port, optionally with power-header control, is a BadUSB / rootkit-shaped object sitting inside the host's trust boundary (findings SEC-2 / SEC-3). As currently specified the control plane is unauthenticated and the management PSK is plaintext-dumpable from a $5 device with no secure enclave by default. ADR-013 explicitly welcomes clones, which guarantees large volumes of identical default-firmware units in the field. No infosec team approves this as written, which caps the addressable market at hobbyist and contradicts the fleet-guardian framing. The chosen SKU (Waveshare ESP32-S3-Zero / ESP32-S3FH4R2) already integrates an AES accelerator, HMAC, RSA digital-signature, and Secure Boot hardware, so the posture is feasible on the existing hardware.

**MANIFEST correction:** Replace the "not a security research tool (though the HID stack is the same)" framing with an explicit threat-model section. The HID stack being identical to a BadUSB tool is precisely why a threat model is mandatory, not a disclaimer.

**MVP scope note:** The bench MVP (v0.1, no WiFi exposure, manual power-on) can defer TLS and per-device-credential provisioning, but the **physical ARM control and the audit log are baseline** — they gate the first destructive feature regardless of release stage. Extends ADR-008 (web interface scope).

**Rejected alternative:** Treat security as a post-1.0 hardening pass. Rejected: ADR-014's destructive tiers and ADR-013's clone strategy make an unauthenticated control plane an active liability from the first networked build, not a future concern.

---

## ADR-016: Control-plane concealment via Single Packet Authorization (SPA)

**Status:** Proposed — parked as a FUTURE / OPTIONAL enhancement (extends ADR-015; not in near-term scope)

**Decision:** The networked control plane (HTTP + WebSocket) defaults to **unresponsive** and is revealed only after a valid **Single Packet Authorization (SPA)** event, which opens a short, per-source-IP time window. Use SPA — a single HMAC-authenticated UDP packet — **not** classic multi-port port knocking.

Requirements:
- **HMAC-authenticated** SPA packet using the ESP32-S3 hardware HMAC module with a **per-device key burned into eFuse** — never a shared firmware constant.
- **Replay protection:** monotonic timestamp/counter + random nonce; the firmware caches recent packet digests and rejects duplicates.
- The opened window is **short** (order of 30 s, enough to start a session) and **per-source**. It gates *reachability only*; it does NOT replace the ADR-015 per-device credential / TLS that authenticate the session itself.
- **Lockout safety:** the physical ARM control (ADR-014/ADR-015) must always restore control-plane reachability. A device whose purpose is unattended recovery must never be able to lock its operator out of its own management interface.

**Rationale:** Classic port knocking is sniffable, replayable, and DoS-able by spoofing a packet into the sequence; on the same-L2 attacker that ADR-015 already places in scope, a passive sniffer captures the knock and replays it, so classic PK is theater against the exact threat we care about. SPA fixes replay/sniff via per-packet randomness + HMAC and needs only one packet. The honest benefit is **service concealment / attack-surface reduction** (the UI is not discoverable or attackable by WLAN scanners until armed) plus a cheap pre-auth gate — explicitly a defense-in-depth layer, "limited" by design. The chosen SKU already provides a hardware HMAC module keyed from eFuse, so an SPA-lite gate is implementable cheaply AND keeps the authorizing key non-extractable, which also addresses ADR-015's plaintext-PSK concern. A shared firmware-constant key would be defeated by ADR-013's clones, hence the per-device-eFuse requirement.

**Scope / non-goals:** Not a replacement for credential + TLS + physical ARM. No protection once the per-device SPA key is compromised. Does not hide the device's existence at L2. The bench MVP (v0.1, no WiFi exposure) does not need it; it applies to networked builds.

**Threat-distance note:** The same-L2 replay weakness is real and acknowledged. The *value* of concealment scales with attacker distance: against a remote or off-segment attacker (no passive sniffing) even simple concealment meaningfully raises the cost of *finding* the service, and the listener/knock can be obfuscated as a further fallback. This is why the mechanism is kept as a future option rather than discarded — low-value on a hostile LAN, non-trivial against remote discovery.

**Rejected alternatives:**
- *Classic multi-port port knocking* — sniffable/replayable on the in-scope shared-L2 segment and DoS-prone. Rejected as theater for this threat model.
- *Shared firmware-constant knock secret* — ships identically in every clone (ADR-013). Rejected.
- *SPA as the sole authentication* — it is a concealment / pre-auth layer only. Rejected as a security boundary on its own.

---

## ADR-017: Three-layer documentation contract — Objective / Validation-status / MVP-scope

**Status:** Proposed (2026-06-06)

**Context:** An earlier documentation revision reframed the docs to stop overclaiming, but in doing so it demoted the connectivity-guardian from "primary objective" to "vision / thesis, not validated capability." The founder's objection: the guardian objective is the project's genesis; a purpose is *pursued*, not *proven*, so demoting the objective because the firmware has not yet demonstrated it is a category error. An adversarial architect debate (2026-06-06, two opposed positions) found that the reframe correctly deleted *present-tense capability overclaims* but over-corrected by also burying the *organizing objective* and leaving the deep layer (agent wiki `[STABLE]` claims, this ADR set) contradicting the front docs.

**Decision:** Documentation separates three layers that must never be collapsed:

1. **Objective (genesis).** Guarantee a remote headless machine keeps network access; recover it without human presence. Keystroke injection is the mechanism. This is the project's purpose — restored and stated as such. It is NOT a claim about current firmware.
2. **Validation status (honest).** Achievable with high confidence on hardware with a recovery channel independent of the device's own WiFi (serial / BMC / power); unvalidated on silicon; inert by construction on no-serial consumer hardware (Dell Vostro). The open question is *which tier* makes the guardian viable AND valuable AND safe — not *whether* it is pursued.
3. **MVP scope.** The Vostro validates only the Tier 0 blind-HID substrate (HID enum + F1 replay + discovery logs), never the guardian.

**Architecture consequence (sub-decision: "skeleton yes, features no"):** ADR-014's tier model and ADR-015's audit-log / physical-ARM baseline shape the firmware from day one — it is structured as a long-running supervisor (state-machine *shape* + append-only log) — but v0.1 exercises only the Tier 0 path. The full supervisor is not built before the substrate is validated. This supersedes the earlier "ADR-014/015/016 should not drive MVP architecture" wording.

**Falsification path:** the guardian thesis is decided empirically by a Tier 1 console-equipped target plus the 50-100 Vostro cold-boot Discovery experiment (timing-window separability + healthy-box ping false-positive rate). Naming the device and running the experiment are roadmap items, not part of this ADR.

**Rationale:** Keeps both wins — no capability overclaim (validation status sits beside the objective) AND the objective drives design (it is not quarantined as "vision"). FemtoKVM's differentiator (action/weak-confirmation/strong-confirmation split, Discovery logs, bad-candidate-as-result, community calibration) survives independent of whether the guardian is yet validated.

**Rejected alternatives:**
- *Keep that reframe as is* (guardian = vision only) — demotes the genesis objective on the wrong grounds (unproven ≠ abandoned); over-corrects.
- *Revert the reframe entirely* — reintroduces present-tense capability overclaims the reframe rightly removed.
- *Quarantine the guardian to a single "Research Thesis" section and strip it from all operational surfaces* — honest but surrenders the objective as a design driver; rejected in favor of the three-layer separation.

---

## ADR-018: Serial-console (TTY) bridge over USB-CDC + WiFi tunnel — in-band Tier-1 recovery channel

**Status: Superseded by ADR-019 (2026-06-15).**

**Status:** Accepted (2026-06-08)

**Context:** The validated MVP is a Tier-0 *blind* HID replayer: it can type F1 but cannot see or interact with the host. The founder named the concrete pain it should solve: a desktop/workstation that is **powered and the OS is up, but the network is down** — a bad netplan/NetworkManager change, or a NIC swap that renamed the interface. Fixing the NIC "blind" by typing a memorized sequence is brittle; what is wanted is a real interactive console reachable *over the FemtoKVM's own WiFi*, independent of the host's broken network — "even if it is just emulating a TTY." This is exactly the **Tier-1 console-equipped target** that ADR-017's falsification path requires, applied to recovery rather than experiment.

**Decision (Proposed):**

1. **Mechanism — composite USB, no extra hardware.** The ESP32-S3 native USB (TinyUSB, already `ARDUINO_USB_MODE=0`) enumerates as a **composite HID + CDC-ACM** device over the *same single cable* already used for HID. The CDC interface appears on the host as `/dev/ttyACMx`; the firmware bridges that CDC stream to/from a WiFi endpoint. No USB-TTL dongle, no GPIO-UART wiring, no target serial port. This is the "emulate a TTY" path.
2. **Target prep (one-time).** The host runs a serial getty / kernel console on that CDC port (`serial-getty@ttyACMx`, optionally `console=ttyACMx`). This is the only host-side modification, and it is software-only.
3. **Security — console-ARM baseline (consistent with ADR-015).** Remote serial access is **disabled by default**. It is enabled only by running a **root script locally from the console** on the target ("arm"). Until armed locally, no remote login is reachable. This is deliberately the weaker-but-shippable posture for now; a stronger gesture (reboot + physical button to unlock, MikroTik-style) is a future option, not a v1 requirement.
4. **Transport.** During a short local-ARM maintenance window, the S3 exposes a single-session
   **TLS-PSK** endpoint directly on its WiFi interface. The operator connects directly to the S3;
   A bench relay is not required. Plaintext Telnet/raw TCP is not a deployment mode.
5. **Scope precondition — OS-up only.** This covers network-layer recovery while the kernel is alive enough to run the getty. It is **not** pre-OS access: the Vostro's consumer BIOS has no serial console redirection, so POST/BIOS/GRUB remain out of scope on Tier-0-BIOS hardware.

**Consequences:** Moves a prepared target from Tier 0 (blind) to **Tier 1 (in-band interactive console)** — the guardian gains a real *see + act* channel, not just blind F1, and the project gets a Tier-1 target to exercise the supervision loop and the ADR-017 falsification experiment. Cost: a firmware change (composite descriptor + bridge task) and a departure from the "zero target modification" property (now a one-time software arm + getty).

**Validated implementation decisions (2026-06-08):**
- CDC enumerates continuously, but the TCP bridge starts disarmed. The local root helper opens the
  stable `/dev/serial/by-id` path, sends `FEMTOKVM ARM 1`, requires
  an authenticated `FEMTOKVM OK ARMED SAS=... IP=... PORT=... EXPIRES=...` response, then starts
  `serial-getty@ttyACMx`.
- DTR high maintains the armed state. DTR low for 5 seconds stops the bridge and clears its pending
  buffers. The firmware does not parse control commands while armed, so console bytes cannot be
  mistaken for an arm command.
- Hardware bench passed composite enumeration, periodic F1, no TCP connection while disarmed,
  bidirectional CDC↔TCP after arm, and automatic disarm after the CDC descriptor closed.
- The initial dial-out TCP bridge through a bench relay validated transport behavior but is superseded for
  deployment by direct TLS-PSK. The direct listener must exist only while armed, allow one client,
  enforce a short expiry, and close immediately on disarm.
- The direct endpoint uses TLS 1.2 ECDHE-PSK. ARM generates a fresh 40-bit human-readable session
  code (`XXXX-XXXX`) derived with HMAC-SHA-256 from the PSK, fresh randomness, and the chip ID.
  The local helper prints it; after TLS authentication the S3 displays the same code and requires a
  visual comparison plus a single Enter keypress before any CDC/getty bytes are released. This
  binds the operator-visible ARM event to the TLS session and detects wrong-device/wrong-session
  connections.
- During the ARM window the S3 also serves a tiny HTTP bootstrap on `:80`. `install.sh` downloads
  `rescue.psk.enc`, prompts for the session code locally, decrypts the PSK with `openssl`, writes
  `~/.config/femtokvm/rescue.psk`, and launches the TLS client on a clean machine. The encrypted
  bundle is derived from the session code and the PSK stored in LittleFS as `rescue_psk_hex`; the
  plaintext PSK never leaves the operator machine in clear.
- Handshake time is limited to 10 seconds, session-code confirmation to 30 seconds, and the ARM
  window to 10 minutes. One confirmed session consumes the ARM and closes the listener.

**Risks / open questions:**
- An armed serial getty is a remote root console; local ARM gating plus authenticated TLS are
  mandatory, and PSK provisioning must respect the public-repo constraint.
- Requires the host OS to be alive (a kernel panic gives console output only if `console=` is set, not a shell).
- PSK provisioning is per-install and manual: the secret is generated during provisioning, stored
  off-repo on the operator machine at `~/.config/femtokvm/rescue.psk`, and kept mode `0600`.
  Rotation is manual and only happens when provisioning a device or replacing a compromised key.
- Endpoint discovery and the exact ARM-window duration are now operationally defined by the helper
  and the 10-minute default in firmware. A short window reduces exposure but is not a substitute
  for TLS authentication.
- The installer and helper invoke `openssl s_client -psk`, which exposes the PSK in that process's
  arguments while connected. The operator machine is therefore inside the trusted recovery
  boundary; a future dedicated client should load the key without placing it in `argv`.
- The session code is not a second secret: a client that already possesses the PSK receives it
  inside the authenticated TLS channel. Its purpose is explicit session/device confirmation, not
  recovery from PSK compromise.

**Rejected / deferred alternatives:**
- *USB-TTL dongle on the host wired to an ESP GPIO UART* — works and isolates serial from the HID device, but adds hardware + wiring; kept as **plan B** only if composite-CDC interferes with HID on a given BIOS.
- *Always-on remote serial access* — rejected on security grounds; the console-arm baseline exists precisely to avoid a standing remote root console.
- *Expose the bridge port raw on the LAN* — rejected; the direct endpoint must use TLS-PSK.
- *bench relay* — validated as a bench transport and remains a possible fallback, but rejected as
  a deployment requirement because LAN rescue should not depend on a third machine.

**Relation:** extends ADR-014 (escalation tiers) and ADR-015 (security posture / physical-ARM baseline); provides the Tier-1 console target named in ADR-017's falsification path. Does not change MVP v0.1 scope — it is the first proposed *post-substrate* capability.

---

## ADR-019: Rescue PSK is ephemeral per-arm (supersedes ADR-018)

**Status:** Accepted (2026-06-15)

**Context:** ADR-018 shipped the LAN rescue console with a *static, per-install* TLS-PSK: a secret
generated at provisioning, stored in LittleFS as `rescue_psk_hex`, and cached off-repo on the
operator machine at `~/.config/femtokvm/rescue.psk`. That static secret was never load-bearing for
security. The encrypted bundle (`rescue.psk.enc`, served over HTTP `:80`) and the rescue console
(TLS-PSK `:2414`) are reachable over the **same** S3 WiFi: anyone who can use the PSK can also fetch
the bundle, and anyone who cannot reach the S3 over WiFi cannot reach the console either. So the
static PSK never let an operator *skip* the bundle. Its only real benefit was a cross-arm cached
reconnect — a minor UX convenience — bought at the cost of a persistent stored secret, which in
practice became a real git-leak hazard.

**Decision:** Retire the static PSK. The rescue TLS-PSK is now **generated fresh at every ARM**
(`esp_fill_random` in `finish_arm`), never stored, and delivered only through the SAS-encrypted
bundle. `rescue_psk_hex` is removed from config entirely. The device-side and operator-side / install.sh
PSK caches are **window-scoped** — no persistent `~/.config/femtokvm/rescue.psk` file is written.
This reopens and supersedes the founder's ADR-018 ruling.

**Consequence:** With no static key, the SAS-encrypted bundle becomes the **sole PSK channel every
session**. The SAS was previously the dominant accepted residual (a same-L2 attacker pulls the
bundle and brute-forces the SAS offline), so it is hardened: **40→60 bits** (`xxxx-xxxx-xxxx`,
12 base32 chars) and **PBKDF2 10k→20k**. (Hardware bench 2026-06-15: the on-S3 PBKDF2 runs
synchronously in the loop task at ~6-7k iter/s, so the count is HARDWARE-CAPPED — 200k froze the loop
>30 s and tripped the task-WDT. Settled at 20k, ~2-3 s arm, with the task-WDT carved out around
`build_blob`. The iteration bump is thus minor; the **40→60-bit SAS** — ~1M× more brute-force work —
is the real hardening.) Net effect: no persistent secret on the device or the
operator machine, and a cracked bundle is worthless after the ≤15-min ARM window closes.

**Validated on silicon 2026-06-15:** two arms produced distinct 12-char SAS + distinct 32-byte PSK;
the mbedtls bundle decrypted with `openssl enc -d -pbkdf2 -iter 20000`; no WDT reset. Delivered to
the bench device, then a 0.1.0→0.2.0 update self-applied **over the air** (OTA), proving the
ephemeral-PSK firmware ships without further download-mode flashing.

**Honest framing:** this is a *compensated* improvement, not unconditionally "strictly stronger."
It trades the static model's persistence-of-value for per-session bundle exposure, and that trade
is made net-positive by the SAS hardening. The win is the elimination of a persistent stored secret
(and its leak surface) plus per-session expiry of any cracked material.


