# How to Submit a Run Report

A run report is the JSON a FemtoKVM writes for one execution: when the host enumerated it,
what keys it replayed, what weak confirmation it saw, and timestamps throughout. Reports —
including failed and bad-candidate ones — are the raw material the community turns into
calibrated profiles. This guide covers capturing one and contributing it.

For the exact fields and their meaning, see ADR-005 in [`ADR.md`](ADR.md) (schema
`femtokvm.run-report/0.2`). This guide is about getting a report **out of the device and
into the knowledge base**.

---

## 1. Where reports come from (there is no "export" button)

In v0.1 there is **no web interface**. A report leaves the device by one opt-in path:

- The device tries to append every report to a durable on-flash log (`/runs.log`) — best
  effort: if serialization or the write fails it is skipped, and when the log passes its
  256 KB cap the whole history is rotated (dropped). A diagnostics build also echoes the
  JSON over serial.
- If `syslog_host` is set in `config.json`, the device also ships each report as one UDP
  syslog datagram to that host (fire-and-forget: UDP does not guarantee delivery, and an
  over-large datagram is skipped). There is **no `syslog_enabled` key** — shipping is
  enabled simply by setting a non-empty `syslog_host` (empty host → nothing shipped). This
  is the "no silent reporting, no third-party telemetry" principle from
  [`MANIFEST.md`](MANIFEST.md): the destination is one **you** set.
- The default `syslog_port` is **514**; `tools/femtokvm-syslog` listens on **1514**. Set
  `"syslog_port": 1514` in `config.json` (or run the receiver with `--port 514`) so they
  match. The node also needs working WiFi and the syslog capability selected in its instance.

So "submitting" is really: capture the datagram on your own machine, then commit the JSON.

---

## 2. Capture the report on your machine

Run the receiver on the host named by `syslog_host`, then run the device scenario:

```
# listens on UDP :1514, pretty-prints each report, and appends raw NDJSON to runs.log
tools/femtokvm-syslog --out runs.log
```

Each UDP datagram is one message. `--out` appends one JSON object per line (NDJSON). Note
the log is **mixed**: the device also emits liveness beats (`femtokvm.liveness/*`) and OTA
events (`femtokvm.ota-event/*`) on the same syslog path, and the receiver may write a
non-JSON line through as-is. So do not assume the last line is a run report — filter by
schema:

```
# pull the most recent RUN REPORT specifically (not a liveness/OTA line)
grep '"femtokvm.run-report/' runs.log | tail -1 > run-0999.json
```

`tools/femtokvm-report-diff --ndjson runs.log` is safe to point at the mixed log directly:
it keeps only `femtokvm.run-report/` lines and skips liveness, OTA, and non-JSON lines. The
receiver has dependency-free fallbacks (a Python one-liner, `socat`) in its header if you
cannot run it — prefer those over `nc`/`ncat`, which do not preserve UDP message boundaries
and can fuse adjacent datagrams.

---

## 3. Name it and add capture context

Name the file by run id so it sorts and is traceable:

```
run-<run_id>.json        e.g. run-0416.json
run-zero-0001.json       for a blank/sanity run
```

The shipped report does not know how it was captured, so add a `_capture` block recording
the provenance — this is the convention used by the existing Vostro reports:

```json
"_capture": {
  "received_at": "2026-06-07T19:17:19Z",
  "src_ip": "[redacted]",
  "sink": "my-collector:1514",
  "board": "ESP32-S3 DevKitC-1 (dev)",
  "note": "blind-HID substrate evidence; cold-boot run 3 of 12"
}
```

Keep `_capture` additive — it sits alongside the firmware fields, never replaces them.

---

## 4. Redact before you commit

Run reports can carry environment detail. Before committing, strip anything sensitive:

- **IP addresses** — set `src_ip` to `"[redacted]"` (the existing reports do this).
- **No WiFi credentials** ever appear in a report, but double-check `device_label` and any
  `_capture.note` you wrote do not leak a hostname, PSK, or personal data.
- `wifi.rssi_dbm` / `wifi.disconnects` are fine — they are signal quality, not identity.

See the "does not include credentials, IP addresses, or personal information" rule in
[`CONTRIBUTING.md`](../CONTRIBUTING.md).

---

## 5. Where it goes

For the first target that is `knowledge/devices/dell/vostro-14-5480/run-reports/`:

`knowledge/devices/<vendor>/<model>/run-reports/run-<id>.json`. One file per run. Commit
**failed and bad-candidate runs too** — a report showing the window missed, or a `NO_ENUM`
(the host never enumerated us), is evidence that calibrates or rejects a candidate. (`NO_ENUM`
is only emitted when `enum_timeout_ms > 0`; an always-on WoL-style node with the timeout set
to 0 never produces it.) A documented failure is a successful output of the system, not a
non-contribution.

---

## 6. What makes a report useful

- It is backed by the real scenario on real hardware (not a bench no-op), and says so in
  `_capture.note`.
- It carries the `fw_version` and `bios_version` so timing can be correlated across builds
  and BIOS revisions. `bios_version` comes from `config.json` and defaults to `"unknown"` —
  set it (or record the real BIOS in `_capture.note`) so the report is actually correlatable.
- It comes in a **series**, not alone: repeated runs let `femtokvm-report-diff` show whether
  the timing window is stable or drifting — which is the whole point of discovery.
- It is honest about outcome. `boot_succeeded` is always `null` in the file because the
  firmware never decides success; if you know the real outcome, record it in `_capture.note`,
  not by faking a field.

Then open the contribution following [`CONTRIBUTING.md`](../CONTRIBUTING.md).
