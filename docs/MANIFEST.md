# FemtoKVM — Design Manifest v0.5

## Core Philosophy

FemtoKVM's objective — its genesis — is to guarantee that a remote, headless machine keeps network access and to recover it without human presence. Keystroke injection is the mechanism, not the goal. Everything else is a means in service of that objective.

The device operates blind — no video, no mouse. Blind is not a limitation, it is the design constraint that makes a $5 BOM possible and forces focus on what actually matters: getting the machine back online with reproducible input and minimal hardware.

Some remote-admin tasks genuinely need a screen. Those already have solutions (PiKVM, iDRAC, JetKVM). FemtoKVM does not compete with them. It covers the narrower class of problems where the action is already known and the operator mostly needs a cheap device to press the right keys at the right time.

**Objective vs. validation status — kept distinct on purpose.** The objective above is what the project is *for*; it is not a claim about what the current firmware *does*. The guardian is achievable with high confidence on hardware that has a recovery channel independent of the device's own WiFi (serial console, BMC/SOL, power header), and inert by construction on no-serial consumer hardware like the first target (Dell Vostro 14-5480). It is unvalidated on silicon. The open empirical question is which hardware tier makes the guardian viable AND valuable AND safe at once — not whether the project pursues it.

In this repo, `autonomous guardian` means progressively more unattended recovery loops built from repeatable interventions plus bounded confirmation signals on hardware that supports them. It does not mean general autonomous remediation across arbitrary machines.

## The Mission Statement

FemtoKVM should make predictable, repetitive, screenless interventions cheap enough that users can test them on real hardware and share the results. A failed candidate is still useful information if the failure is documented clearly.

The MVP is intentionally narrower than the vision. The vision is to discover where cheap blind interventions are enough to support progressively more autonomous recovery. The MVP only needs to validate that the blind HID substrate works on a real machine.

## Design Principles

**Minimum viable sensing.** The device extracts maximum information from the USB HID channel itself before adding any external sensors. NumLock and CapsLock state changes are rich signals available on every machine with no additional hardware.

**Community-sourced profiles.** Timing parameters and keystroke sequences vary per device. The firmware provides the execution engine. The community provides the profiles. A device with no working profile is still useful: it generates the discovery report that helps someone else build one.

**Failure is a first-class result.** A device marked as "bad candidate" in the profile database is as valuable as a working profile. It saves time. The system must make it easy to report and discover failure modes.

**Telemetry is opt-in, always.** The device logs locally by default. Submitting a run report to the central repository is an explicit user action. No silent reporting.

**FemtoScript is the native format.** FemtoScript is FemtoKVM's own profile language. It is not DuckyScript and has no legal dependency on any third-party tool. The syntax is simple enough that anyone familiar with keyboard automation can write profiles without reading the spec. If community members translate payloads from other tools, that is their contribution — not a compatibility claim by the project.

**Community is half the architecture.** The firmware is the execution engine. The community is the knowledge that makes it useful. Without community-sourced profiles and run reports, the firmware is a blank tool. The repository structure is designed to make contributing knowledge as easy as possible, independent of firmware development.

Community contribution is not an accessory to the firmware. It is the mechanism by which timing windows are calibrated, BIOS/version variance is documented, weak signals are evaluated, bad candidates are identified, and run reports become reusable profiles.

The firmware executes interventions. The community determines where they are reliable, where they are unsafe, and where they do not generalize.

The architecture assumes that community knowledge can become a major part of the system's value, but the MVP does not assume that such a community already exists. The first job is to produce reports and profile structures that make that accumulation possible.

**Sensor 20/80 principle.** Every port on a PC emits signals. Not all signals are worth reading. The community may discover empirically which two or three signals provide most of the useful information for most devices. The MVP does not assume sensing beyond USB HID enumeration and keyboard LED state.

**No cable sprawl.** The base SKU has one required cable to the host: USB for HID. UART and Power/Reset are optional future expansions, not assumptions in the MVP. A device that requires six cables to operate has failed the design brief.

**Ports are signals, not protocols.** Future sensing work may evaluate whether additional passive signals are worth the hardware cost. The MVP does not assume any sensing beyond USB HID enumeration and keyboard LED state.

## Action and Confirmation

FemtoKVM separates action from confirmation.

- **Action:** replay or spam a known key sequence.
- **Weak confirmation:** HID enumeration, keyboard LED state changes, timestamps, and local run-report events.
- **Strong confirmation:** the user confirms whether the machine actually reached the intended state.

This separation matters because a blind device should not pretend it has stronger evidence than it really does.

## Positioning

FemtoKVM is complementary to JetKVM, PiKVM, and similar solutions. Those tools assume a human is watching the remote screen. FemtoKVM automates what does not need to be watched.

## What FemtoKVM Is Not

- Not a replacement for PiKVM or JetKVM when you need video
- Not a security research tool (though the HID stack is the same)
- Not a managed service — the central profile repository is community infrastructure, not a product
- Not a product that requires proprietary hardware — any ESP32-S3 works
- Not a product that phones home — telemetry is always opt-in
- Not proof that autonomous recovery is broadly safe or feasible on arbitrary hardware
- Not merely a generic macro keyboard with no larger recovery thesis

## The Two Modes

**Discovery mode:** No profile loaded. The device executes a user-defined or ad-hoc sequence and records everything: HID enumeration timestamp, LED state changes, any detectable feedback. Output is a raw run report. Purpose: characterize a new device.

**Profile mode:** A named profile is the intended execution model once the profile runtime exists. The first MVP firmware may use a hardcoded sequence while preserving the same reporting concepts. Purpose: automate a known operation on a characterized device.

The distinction matters for the run report schema and for how the community evaluates profiles.

## Device Reputation Model

In a fuller future system, each device in the profile database may accumulate a reputation built from run reports. The MVP only collects HID-related timing and LED observations.

- HID compatibility: does the BIOS enumerate USB HID before accepting input?
- Timing predictability: variance in ms between enumeration and key acceptance window
- Observability: how many useful bounded signals does the device emit
- Replay safety: is the action idempotent and low-risk?

A device with low scores across all dimensions is a bad candidate. This emerges from data, not from manual curation.

## MVP Anchor

The MVP is intentionally narrow: Dell Vostro 14-5480 F1 POST bypass caused by CMOS battery failure. The first job is not to prove a grand recovery thesis. The first job is to prove that an already-powered ESP32-S3 can enumerate as USB HID, spam F1 with calibrated timing, and generate useful discovery logs over repeated cold boots.

If that substrate is reliable, it strengthens the broader guardian thesis. If it is not, the thesis weakens. Either way, the Vostro test is evidence about the foundation, not proof of the full vision.

## Sustainability and IP

**Hardware:** No custom PCB until the community has established what the common denominator hardware should be. The first PCB emerges from community consensus, not from the project founders. When a PCB exists, it will be published as open hardware on PCBWay or equivalent, with the project receiving a percentage of orders placed through that platform.

**Brand:** FemtoKVM is the protectable asset. The design files, firmware, and knowledge base are open. The brand certification is not. Hardware sold as FemtoKVM certified meets the project's quality and compatibility standards. Clones exist and are expected — they validate the project's success.

**License:** MIT for the whole repository (see `LICENSE`).
