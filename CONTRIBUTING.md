# Contributing to FemtoKVM

The firmware is one half of this project. The knowledge base is the other half.

You do not need to write code to contribute. The most valuable contributions during the early stages of the project are device profiles, serial parameters, run reports, and recovery commands. If you have a server or desktop in your lab, you can contribute.

To contribute, open a pull request against [github.com/hernance/femtokvm](https://github.com/hernance/femtokvm). For questions or a report you cannot turn into files, open an issue.

---

## Types of contributions

### Device profile (.femto file)

A keystroke sequence for a specific device and operation, written in FemtoScript. See
`docs/PROFILE_FORMAT.md` for the format and `docs/PROFILE_AUTHORING.md` for the
discovery-first process of creating one. File extension: `.femto`

Where it goes: `knowledge/devices/<vendor>/<model>/profiles/`

### Serial parameters (serial.json)

The confirmed serial port parameters for a specific device: baudrate, data bits, parity, stop bits, flow control.

Where it goes: `knowledge/devices/<vendor>/<model>/serial.json`

Format:
```json
{
  "confirmed": true,
  "baudrate": 115200,
  "data_bits": 8,
  "parity": "none",
  "stop_bits": 1,
  "flow_control": "none",
  "port": "native",
  "notes": "Accessible via internal header J7, requires 3.3V TTL adapter"
}
```

### Run report

Raw output from a FemtoKVM execution. In v0.1 there is no web interface: a report ships as a
UDP syslog datagram to a collector you configure (opt-in), captured with `tools/femtokvm-syslog`.
See `docs/HOW_TO_SUBMIT_A_RUN_REPORT.md` for the full capture-and-submit flow. Even failed runs
are valuable.

Where it goes: `knowledge/devices/<vendor>/<model>/run-reports/`

### Device description (DEVICE.md)

Human-readable notes about a device: how to access headers, quirks, BIOS behavior, candidate score.

Where it goes: `knowledge/devices/<vendor>/<model>/DEVICE.md`

### Recovery commands

Shell commands to recover network connectivity on a specific Linux distribution. These are distro-specific, not device-specific.

Where it goes: `knowledge/recovery/<distro>/`

### Bad candidate report

If a device consistently fails and cannot be made to work with FemtoKVM, document why. A confirmed bad candidate with evidence saves everyone time.

Where it goes: `knowledge/devices/<vendor>/<model>/DEVICE.md` with `candidate_score: bad`

### Code (firmware and host tools)

Requirements: `make`, Python 3 and PlatformIO (`pip install platformio`).

```bash
make ci              # host tool tests + validation of every instance + native firmware unit tests
make install-hooks   # optional: run `make ci` automatically before each push
make verify-builds   # build every instance; run it when you touch firmware, packages or instances
```

Community recipes are declarative `.femto` files. Capabilities can contain C++ or privileged host
integration and are reviewed in this repository (see `docs/INSTANCE_CONFIG.md`).

---

## What makes a good contribution

- Tested on real hardware
- Includes the firmware version used
- Includes the device model and BIOS version if relevant
- Does not include credentials, IP addresses, or personal information

---

## Candidate scores

When submitting a DEVICE.md, use one of these scores based on your experience:

- `unknown` — not enough data yet
- `excellent` — works reliably, good signal observability, predictable timing
- `good` — works reliably with some timing variance
- `marginal` — works but requires careful configuration or has known limitations
- `bad` — does not work, documented reason required

Scores are not permanent. A `bad` device can become `marginal` if someone finds a workaround.
