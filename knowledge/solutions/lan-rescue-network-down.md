---
id: lan-rescue-network-down
problem: OS up but network unreachable — operator needs console access to fix it
tier: 1
capabilities:
  - core.keystroke-engine
  - capabilities.lan-rescue
recipe: ~
device_models: []
validated: true
evidence: knowledge/devices/dell/vostro-14-5480/
---

# lan-rescue-network-down

> **Superseded specifics (ADR-019, 2026-06-15):** the static per-install rescue PSK is retired.
> The PSK is now **ephemeral per-arm** — there is no `rescue_psk_hex` in `config.json`, no PSK to
> "provision," and no persistent `~/.config/femtokvm/rescue.psk` on the operator machine. Each ARM
> mints a fresh PSK delivered only via the SAS-encrypted bundle; the session code is now 12 chars
> (`xxxx-xxxx-xxxx`, 60-bit / PBKDF2 20k iterations). Where the steps below mention provisioning a static PSK,
> the cached PSK file, or `SAS=XXXX-XXXX`, treat them as superseded — every connect bootstraps
> through the bundle with the 12-char session code.

The target's OS is running but the network is broken (bad netplan config, NIC driver
issue, wrong interface name after hardware change). SSH is unavailable. FemtoKVM
exposes the target's serial console (`/dev/ttyACMx`, a `serial-getty`) through a
TLS-PSK tunnel over the ESP's WiFi connection. The operator gets an interactive shell
on the target via a single cable — no extra hardware, no cloud dependency.

## Tier

**1 — in-band console**. The ESP bridges USB-CDC (the target's getty) to a TLS 1.2
listener on the ESP's WiFi IP. The operator confirms the session visually (session
authentication string shown on both ends before the shell is released). The bridge
exists only during an explicit ARM window.

## Preconditions

**On the target (one-time setup, done while the machine is healthy):**

- A `serial-getty` enabled on the CDC ACM device:
  ```bash
  sudo systemctl enable --now serial-getty@ttyACM1.service
  # or: console=ttyACMx in /etc/default/grub + update-grub for kernel console
  ```
- `tools/femtokvm-target-install` run on the target to create the `femtokvm` service
  user and install `femtokvm-console-arm` as a root-executable in `/usr/local/sbin/`.
- The PSK file provisioned at `~/.config/femtokvm/rescue.psk` (on the operator's
  machine) or bootstrappable via the in-device bootstrap portal (see below).

**Firmware:**
- `capabilities.lan-rescue` compiled in.
- `config.json`: valid WiFi credentials + `rescue_psk_hex` set to the production PSK.

**Connectivity:**
- The ESP must be on a WiFi network the operator can reach (LAN, or VPN into the
  target's LAN). The TLS listener is on the ESP's IP, not the target's.

## Operator playbook

### Arming (from the target's local console or a helper machine on the same LAN)

```bash
# on the target (local physical access or another machine via USB-CDC tty):
sudo femtokvm-console-arm arm
# prints: FEMTOKVM OK ARMED SAS=XXXX-XXXX IP=<esp-ip> PORT=2414 EXPIRES=600
```

The ARM command opens the TLS listener for a configurable window (default 10 min).
DTR drop for 5 s or session completion disarms it automatically.

### Connecting (from the operator's machine)

```bash
# if the PSK is already installed:
tools/femtokvm-rescue-connect <esp-ip>

# if bootstrapping on a new machine (ESP serves install.sh while armed):
curl -fsSL http://<esp-ip>/install.sh | sh
```

Both paths use `openssl s_client` with TLS 1.2 / `ECDHE-PSK-AES128-CBC-SHA256`.
The session authentication string (SAS) is shown on both the ARM console and inside
the TLS session — compare them before pressing Enter to confirm.

### Once you have the shell

See `knowledge/recovery/` for distro-specific commands. Common network fixes:

**Ubuntu / Debian — NetworkManager:**
```bash
ip link show
systemctl restart NetworkManager
nmcli device status
```

**Ubuntu Server — netplan:**
```bash
cat /etc/netplan/*.yaml
sudo netplan apply
ip addr show
ping -c 3 8.8.8.8
```

**Bring interface up manually:**
```bash
ip link set <iface> up
dhclient <iface>
```

Replace `<iface>` with the actual name from `ip link show` (e.g. `enp3s0`, `eno1`).

## Client & firmware requirements (validated 2026-06-21)

- **Firmware ≥ 0.8.0 for the complete `curl|sh` path.** The installer must not use
  global `exec </dev/tty` when its shell is still reading the script from `curl`; doing so makes
  operator input become shell source. Firmware 0.8.0 keeps the pipe as the shell's stdin and
  redirects only terminal-facing `stty` and `openssl` commands to `/dev/tty`.
- **The target getty needs `TTYReset=no` and a plain serial configuration.** systemd's default
  defensive TTY reset emits cursor-position queries before the TLS client attaches. GUI terminal
  emulators answer them, and those delayed replies can be consumed as the username.
  `femtokvm-console-arm` now installs an instance-specific drop-in with `TTYReset=no`,
  `--noissue --nohints`, `TERM=dumb`, `-L`, and the resolved `ttyACM` device before arming.
- **Firmware 0.6.0 introduced the required server-side getty nudge.** Earlier builds:
  agetty prints `login:` once when the getty (re)starts, before the TLS client connects; by the
  time the bridge started that prompt was gone, and the SAS-confirm Enter is consumed by the
  firmware, not forwarded to agetty — so the operator saw the banner but never `vostro login:`.
  Fixed in `cdc_bridge.cpp::bridge_session()`, which now writes a `\n` to the getty at session
  start so agetty reprints the prompt deterministically.
- **Client must have an OpenSSL whose `s_client` supports TLS-PSK** (`ECDHE-PSK-AES128-CBC-SHA256`).
  Confirmed working: Homebrew OpenSSL 3.6.2. On macOS, inspect the interactive shell that will run
  `curl|sh`: the operator Mac resolves Homebrew OpenSSL interactively but `/usr/bin/openssl` (LibreSSL 3.3.6)
  in a non-interactive SSH shell. LibreSSL rejects this cipher with `no cipher match`; the shell's
  actual PATH therefore matters.

Evidence: firmware 0.6.0 and 0.8.0;
Dell Vostro 14-5480 / Debian 13 hardware validation on 2026-06-21.

## Known limitations

- **OS-up only.** The CDC bridge is not available pre-OS (the BIOS on the Vostro does
  not do serial redirection over CDC). For pre-OS access a hardware UART dongle wired
  to a GPIO on the ESP is the Plan B (not implemented).
- The TLS listener accepts **one session**. After the session closes the gate disarms
  and the listener disappears. Re-arm required for a second connection.
- If the ESP itself loses WiFi during the session, the bridge drops. The getty on the
  target side survives; re-arming after reconnect resumes access.
- `boot_succeeded` in run reports is still `null` (Tier-0 substrate only). The console
  access is Tier-1 operationally but the firmware's confirmation model has not changed.

## Device-specific notes

**Dell Vostro 14-5480**

- Linux Mint 22.3 / ESP32-S3 DevKitC-1: validated 2026-06-08 on `ttyACM1`.
- Debian 13 / Waveshare ESP32-S3 Zero: validated 2026-06-21 on `ttyACM0`, firmware 0.8.0, using the S3-served `curl|sh` installer from Terminal.app on the operator Mac.
