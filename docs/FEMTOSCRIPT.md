# FemtoScript Language Specification

Version: 0.1 — firmware interpreter (`femtoscript-v0.1`) executes the v0.1 command
set from `/recipe.femto`. STRING is parsed and refused at execute time without an
independent confirmation channel. Serial verbs remain v0.2. The Vostro F1 path is
still the separate `builtin-f1-v1` runtime.

---

## Design Intent

FemtoScript is a blind HID replay language with lightweight observability primitives.

The difference from a generic macro language is that it is built around the limits of a screenless USB HID device: wait for enumeration, replay keys, wait for weak signals, write a report.

A FemtoScript profile should read like a small runbook for a predictable path, not like an attempt to automate arbitrary remote administration.

---

## Scope per version

### v0.1 — MVP (what gets implemented first)

The minimum to solve the Dell Vostro F1 bypass:

```
REM             comment
DELAY           wait N milliseconds
DEFAULT_DELAY   implicit delay between commands
STRING          type a string
<KEYNAME>       single keystroke (F1, ENTER, TAB, ESC, UP, DOWN, etc.)
WAIT_FOR_HID_ENUM [timeout_ms]
WAIT_FOR_LED    <NUMLOCK|CAPSLOCK|SCROLLLOCK> <ON|OFF> [timeout_ms]
REPORT_EVENT    <label>
ON_TIMEOUT      <HALT|CONTINUE|RETRY>
```

This is enough to run a profile, detect weak confirmation, and write a useful run report.

### v0.2+ — Optional future extensions

If later hardware and evidence justify it, optional extensions may include:

```
SERIAL_SEND     <text>         send text to host serial port
SERIAL_SENDLN   <text>         send text + newline
WAIT_FOR_SERIAL <pattern> [timeout_ms]   wait for pattern in serial output
LOG             <message>      write to run report with timestamp (richer than REPORT_EVENT)
```

These commands are not part of the MVP and should not shape the first firmware milestone.

### v0.3 — Flow control

When profiles need conditional logic based on sensor feedback:

```
IF_TIMEOUT      <label>        jump if last WAIT_ timed out
IF_LED          <state> <label>
GOTO            <label>
LABEL           <name>
RETRY           [count]        retry last command N times
```

### v1.0 — Full language

Vision only, no timeline:

```
POWER_CYCLE     [hold_ms]      controlled power header action
POWER_ON
POWER_OFF
RESET
WAIT_FOR_POWER  <ON|OFF> [timeout_ms]
VAR             <name> <value>
SET             <name> <value>
PRINT           <message>      visible in web interface live log
```

---

## What FemtoScript will never have

- Video capture or screen reading
- Mouse control
- Network requests from within a profile
- Credential storage
- Loops that run indefinitely without a termination condition

---

## File format

Extension: `.femto`
Encoding: UTF-8
Line endings: LF or CRLF, both accepted

Every profile starts with a metadata header:

```
REM FEMTOK_META_BEGIN
REM target: <device description>
REM operation: <what this profile does>
REM femtoscript_version: 0.1
REM author: <optional>
REM candidate_score: <unknown|excellent|good|marginal|bad>
REM FEMTOK_META_END
```

---

## Example — Dell Vostro F1 bypass (v0.1 syntax)

```
REM FEMTOK_META_BEGIN
REM target: Dell Vostro 14-5480 series
REM operation: Bypass F1 POST error prompt
REM femtoscript_version: 0.1
REM author: example
REM candidate_score: unknown
REM FEMTOK_META_END

ON_TIMEOUT HALT

WAIT_FOR_HID_ENUM 30000
REPORT_EVENT hid_ready

DELAY 500
REPORT_EVENT f1_spam_start

DEFAULT_DELAY 200
REM planned shorthand: REPEAT F1 20
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
F1
DEFAULT_DELAY 0

REPORT_EVENT f1_spam_end

ON_TIMEOUT CONTINUE
WAIT_FOR_LED NUMLOCK ON 120000
REPORT_EVENT os_loaded
```

## Example — Optional serial extension (future, not MVP)

```
REM FEMTOK_META_BEGIN
REM target: any Linux host with serial console
REM operation: recover network via systemd
REM femtoscript_version: 0.2
REM FEMTOK_META_END

WAIT_FOR_SERIAL "login:" 60000
REPORT_EVENT login_prompt

SERIAL_SENDLN "root"
WAIT_FOR_SERIAL "#" 10000

SERIAL_SENDLN "systemctl restart NetworkManager"
WAIT_FOR_SERIAL "#" 15000
REPORT_EVENT serial_step_done
```

---

## Notes for implementors

The firmware parser (`firmware/lib/femto_core/femtoscript.cpp`) is line-oriented and forgiving: unknown commands are skipped rather than halting, to maintain forward compatibility as new commands are added. The host-side validator (`make validate-config`) is stricter and rejects a recipe that uses a command its runtime cannot run.

The first firmware milestone did not use the parser: the Vostro F1 path started as a hardcoded replay (`builtin-f1-v1`) and still runs that way. The interpreter was added afterwards for other recipes.
