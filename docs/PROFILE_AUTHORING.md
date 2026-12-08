# Profile Authoring Guide

How to go from "I have a device that needs a known keystroke sequence" to a reusable
FemtoKVM profile backed by evidence. This guide is about the **process**; for the file
syntax see [`PROFILE_FORMAT.md`](PROFILE_FORMAT.md) and the language spec
[`FEMTOSCRIPT.md`](FEMTOSCRIPT.md).

The order matters: **discovery first, profile second.** A profile written without
discovery logs is a guess. FemtoKVM is blind, so timing is the whole game, and timing is
measured, not assumed.

---

## 0. Before you start

You need:
- The target device, powered and reachable, with the ESP32-S3 wired as USB HID (see
  [`WIRING.md`](WIRING.md)). Power the ESP32 from a **separate** source (USB power bank),
  not the target, so the device boot and the ESP32 boot are not timing-coupled.
- A machine on the same LAN running the run-report receiver (see
  [`HOW_TO_SUBMIT_A_RUN_REPORT.md`](HOW_TO_SUBMIT_A_RUN_REPORT.md)) so you can capture what
  each run actually did.
- `config.json` on the device with a `syslog_host` set (shipping is enabled by a non-empty
  host — there is no `syslog_enabled` key), `syslog_port: 1514` to match the receiver, and
  the syslog capability selected in the instance. With no host set nothing is shipped — the
  "no silent reporting" principle in [`MANIFEST.md`](MANIFEST.md).

A profile is only as good as the discovery runs behind it. Expect your first artifact to
be a pile of run reports, not a finished `.femto`.

---

## 1. Discovery — characterize the device

Goal: find the timing window where the device accepts the keystroke you need.

**Important: a run report records when FemtoKVM *tried* to inject, not when the host
*accepted* a key.** The device is blind — it cannot see whether a keystroke landed. So the
report (and the diff below) characterize your *injection* window, and weak signals like a
NumLock flip hint at acceptance, but the real proof that a key entered the host's accept
window is **external observation** (the machine actually got past the prompt). Vary the
timing across runs and watch the real outcome; the reports tell you what you did, the
outcome tells you whether it worked.

1. Run the device through the real scenario repeatedly (e.g. reboot the Vostro so it hits
   the `Press F1` prompt), capturing a run report each time, and note the real outcome of
   each.
2. Read each report's events. The milestones that matter:
   - `ENUM` at t=0 — when the host accepted the ESP32 as a USB keyboard. Everything is
     measured from here; anything before enum is unreliable.
   - the first keystroke event (`KEY_F1`, `KEY_SENT`) through `WINDOW_END` — your injection
     span.
   - `LED_CHANGE` / `led_final` — weak confirmation the OS driver took over (e.g. NumLock
     flipped). Treat it as a hint, never as proof.
3. Compare runs with [`tools/femtokvm-report-diff`](../tools/femtokvm-report-diff): it
   extracts `enum -> first inject`, the injection-window width (first key → `WINDOW_END`),
   and press counts, and prints the deltas between two runs. This shows whether what the
   *device did* was stable across boots; correlate that with the outcomes you recorded to
   find the timing that actually works. (If a report is `truncated`, its counts may be
   incomplete — the event ring overflowed.)

```
# compare the last two runs in a captured NDJSON log
tools/femtokvm-report-diff --ndjson runs.log

# or two specific report files
tools/femtokvm-report-diff run-a.json run-b.json
```

If the window moves wildly run-to-run, that is itself a finding — the device may be a
`marginal` or `bad` candidate. Record it; see §5.

---

## 2. Decide: good candidate, or bad candidate?

A **good candidate** has: the host enumerates USB HID *before* it needs the keystroke, and
the accept-window is repeatable enough that a fixed timing hits it reliably.

A **bad candidate** fails one of those — e.g. the BIOS only takes PS/2 during POST, or
never enumerates USB HID early enough. A related but distinct failure is the documented
Vostro **cold-from-rest** case: there the ESP32 *does* enumerate in time, but the BIOS
ignores HID key **delivery** at that POST stage — so keys are sent into a window that looks
open from the device's side but the host drops them. Either way the result is the same for
you: no reliable path. A bad candidate is a **first-class result**: document it and stop.
You just saved the next person the same hours. Jump to §5.

---

## 3. Write the profile

Once discovery shows a stable window, write the `.femto` using the measured numbers:

1. Start from the metadata header and the structure in
   [`PROFILE_FORMAT.md`](PROFILE_FORMAT.md). Set `candidate_score: unknown` — the community
   sets the real score once reports accumulate; do not grade your own profile.
2. Lead with `WAIT_FOR_HID_ENUM`. (Note: the supervisor sets t=0 at the actual enumeration
   event and only starts the interpreter *after* enum — so `WAIT_FOR_HID_ENUM` gates the
   script on that event, it does not itself define t=0, and a `DELAY` placed before it still
   runs post-enum. Lead with it anyway: it makes the profile portable and self-documenting,
   and keeps the intent explicit rather than relying on the supervisor's start timing.)
3. Use the discovery timing for the delays and the injection span. Mark the window you
   measured in a `REM` so the next editor knows where the numbers came from.
4. Bracket the action with `REPORT_EVENT` markers (e.g. `f1_spam_start` / `f1_spam_end`).
   **Caveat:** in the current firmware the event *type* `REPORT_EVENT` is written to the run
   report but the **label string is not serialized** — the label shows up only in the serial
   diagnostic output. So use labels for your own reasoning / diagnostics; do not expect to
   read them back out of the JSON report (yet).
5. Collect weak confirmation at the end. `ON_TIMEOUT` is stateful and starts at `HALT`, so
   set `ON_TIMEOUT CONTINUE` **before** the `WAIT_FOR_LED` if you do not want a missing LED
   change to fail the whole run. Never let the profile *claim* success — strong confirmation
   is the operator's call.

Validate the syntax before you ship it:

```
# validates the recipes SELECTED BY an instance (not an arbitrary file): checks each
# command name against the allowed set. It does NOT validate arguments (a malformed
# DELAY can pass), and dropping a .femto into knowledge/devices/.../profiles/ does NOT
# make it an executable recipe — it must be packaged, selected, and materialized into
# the instance first (see docs/INSTANCE_CONFIG.md).
make validate-config INSTANCE=<your-instance>
```

> Note on the current firmware: the shipped Vostro path is a hardcoded F1 runtime
> (`builtin-f1-v1`), tuned by the `f1_window_*` config fields, not by a `.femto`. The
> general interpreter (`femtoscript-v0.1`) runs a `/recipe.femto` for non-Vostro recipes.
> Two gotchas there: key emission is still gated by `f1_enabled` (a syntactically valid
> recipe injects nothing if `f1_enabled` is false), and `STRING` passes validation but is
> **refused at execute time** (no independent confirmation channel in v0.1) — it halts the
> script. Either way the authoring process is the same: discovery calibrates the numbers,
> whether they land in config fields or in a `.femto`.

---

## 4. Test on real hardware

Re-run the full scenario with the profile in place and capture run reports exactly as in
discovery. Confirm:
- the action lands inside the window you measured,
- the run reports look the way you expect,
- the outcome is what you wanted (you, the operator, decide this — the firmware does not).

Run it enough times to trust the timing across the variance you saw in discovery. One
success is luck; a stable series is a profile.

---

## 5. Publish (or document the bad candidate)

- Working profile: `knowledge/devices/<vendor>/<model>/profiles/<vendor>.<model>.<op>.femto`
- Bad candidate: a `.femto` stub and/or a `DEVICE.md` with `candidate_score: bad` and the
  reason, plus the run reports that prove it. See the bad-candidate example in
  [`PROFILE_FORMAT.md`](PROFILE_FORMAT.md).
- Always include the run reports that back the profile — see
  [`HOW_TO_SUBMIT_A_RUN_REPORT.md`](HOW_TO_SUBMIT_A_RUN_REPORT.md). A profile without
  evidence is a guess; a profile with discovery logs is knowledge.

See [`CONTRIBUTING.md`](../CONTRIBUTING.md) for where each file type goes and the
candidate-score vocabulary. Do not include WiFi credentials, IPs, or personal data in
anything you publish.
