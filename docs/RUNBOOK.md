# FemtoKVM — Reference Deployment Runbook (bench Dell Vostro)

Operational reference for the deployed device. For design rationale see `MANIFEST.md`/`ADR.md`.

For new installations, see the [operator workflow](OPERACION.md) and
[local image catalog](../catalog/README.md). The topology and USB procedure
below document the original Dell bench setup.

## Topology (as deployed 2026-06-07)

- **Device:** Waveshare ESP32-S3-Zero (ESP32-S3FH4R2 — 4MB flash, 2MB QSPI PSRAM).
  Native USB-C → Dell Vostro 14-5480 (the target). A single cable carries HID + power.
- **Role:** Tier-0 blind-HID replayer. It enumerates as a USB-HID keyboard and replays the F1
  POST-bypass sequence. Corrected finding (2026-06-14/15): the bypass **works on warm reboot and
  normal poweroff** (host stays plugged in) and does **NOT** work on cold-from-rest / fast
  poweroff — the BIOS blocks HID keystroke *delivery* at that POST stage.
- **Release observability:** the syslog capability is compiled in and runtime default-off
  (empty `syslog_host`); it carries the opt-in liveness beat to the operator's own syslog. Validate the release
  through the USB build ID, onboard status LED, the liveness beat (when configured), and
  independent host reachability. The bench syslog path remains a development/diagnostic
  facility, not part of release acceptance.
- **Config:** `/config.json` in LittleFS, built from the deployment input
  `/opt/femtokvm/shared/vostro-14-5480-bench-01/config.json` (mode `0600`, outside Git).
  The release still needs WiFi and rescue settings; with `syslog_host` empty the syslog
  path stays silent at runtime (default-off), so legacy `syslog_*` fields are inert until
  an operator configures a destination.
- **WiFi:** lab SSID (see `config.json`). Device lease is **dynamic** DHCP. Current Zero: `192.0.2.107`,
  MAC `00:00:5e:00:53:01`. (Static lease + DNS is an intentional open follow-up.)

## Flashing / replacing the Zero

The Zero exposes **only** the native USB-Serial/JTAG (no UART bridge), so flash it from
the **Vostro** (where the native HID belongs — never the dev machine, which the F1 stream would
hit). **Correction (2026-06-10):** esptool does NOT reliably auto-enter download mode over
the USB-JTAG while the HID firmware holds the OTG — `pio run -t upload` failed repeatedly with
*"Failed to connect to ESP32-S3: No serial data received"*, even with `BOOT` held, because
pio's `--before default_reset` undoes the download state and the USB re-enumerates. The
reliable procedure is **manual download mode + `esptool --before no_reset`** — see "Flashing as
the `femtokvm` service user" below. The `~/.local/bin/pio` path below assumes an operator-owned
pio; if the toolchain is the service account's, use that flow instead.

```bash
# on the Vostro (ssh vostro)
cd ~/femtokvm/firmware
~/.local/bin/pio run -e esp32-s3-zero -t uploadfs   # LittleFS config image
~/.local/bin/pio run -e esp32-s3-zero -t upload     # bootloader + partitions + app
# hard-resets into RUN: HID enumerates, F1 replays, run-report posts to the bench syslog sink
```

> The Vostro's `~/femtokvm` is a file copy, **not** a git checkout — `git pull` does not
> work there. Re-sync manually (scp/rsync the changed files) or reclone for firmware
> changes. The `platformio.ini` was last synced by hand for the 4MB partition fix below.
> This file-copy workflow is part of the current v0.1 monorepo model, not a
> long-term requirement of FemtoKVM itself.

## Flashing as the `femtokvm` service user (hybrid deploy, validated 2026-06-10)

When build/flash runs through the locked `femtokvm` service account (its toolchain at
`/var/lib/femtokvm/.platformio` is owned by it and unreadable by the operator), two things bite:

1. **pio needs the service user's `HOME`/core dir.** `sudo -u femtokvm` keeps the caller's `HOME`,
   so pio looks for its toolchain under the wrong path and the build aborts before producing
   `firmware.bin`. Always set both:

   ```bash
   sudo -u femtokvm env HOME=/var/lib/femtokvm PLATFORMIO_CORE_DIR=/var/lib/femtokvm/.platformio \
     bash -c 'cd <tree> && make build-instance PROJECT=private/<inst> INSTANCE=<id> PIO=/var/lib/femtokvm/venv/bin/pio'
   ```

2. **The upload needs manual download mode + `--before no_reset`.** `make flash-instance` (esptool
   `--before default_reset`) fails with *"No serial data received"* on the USB-native S3. Put the
   chip in download by hand (hold `BOOT`, tap `RESET` or replug the USB-C, release `BOOT`), then
   flash directly with `no_reset` so pio's reset can't undo it:

   ```bash
   D=<tree>/firmware/.pio/build/esp32-s3-zero
   BA=/var/lib/femtokvm/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin
   sudo -u femtokvm /var/lib/femtokvm/venv/bin/python3 \
     /var/lib/femtokvm/.platformio/packages/tool-esptoolpy/esptool.py \
     --chip esp32s3 --port /dev/ttyACM0 --baud 921600 --before no_reset --after hard_reset \
     write_flash -z --flash_mode dio --flash_freq 80m --flash_size 4MB \
     0x0 $D/bootloader.bin 0x8000 $D/partitions.bin 0xe000 $BA \
     0x10000 $D/firmware.bin 0x310000 $D/littlefs.bin
   ```

   The LittleFS offset `0x310000` comes from the pinned 4MB `firmware/partitions-zero-4mb.csv`.
   A Zero still on the old `default.csv` layout (LittleFS at `0x290000`, 1.25MB app slots) must get
   this full USB flash, partitions included, before any OTA of a build made after 2026-12-08: OTA
   writes only the app into the slot of the table already on the device and never migrates the
   table or LittleFS. The flash rewrites LittleFS, so pull `/runs.log` first and re-provision the
   config; NVS (OTA anti-replay counters) keeps its region and survives. The `femtokvm` user must
   be in `dialout` for the port.

   On this USB-native S3, `--after hard_reset` can leave the ROM/stub active instead of starting
   the app. If `lsusb` still reports `USB JTAG/serial debug unit`, exit with esptool's S3 watchdog
   reset:

   ```bash
   python3 ~/.platformio/packages/tool-esptoolpy/esptool.py \
     --chip esp32s3 --port /dev/ttyACM0 --before no_reset --after watchdog_reset flash_id
   ```

   This was validated on the production Zero on 2026-06-12: the device changed from the ROM
   descriptor to the FemtoKVM HID+CDC descriptor without another flash. A clean power-cycle is
   still required for release build-ID acceptance and cold-boot behavior.

This was the first end-to-end **v0.2 hybrid deploy** of an operator `private/` project to a target:
git on the dev machine → `rsync` to `/opt/femtokvm/incoming/...` (the Vostro can't reach the git server) → build +
flash as `femtokvm`. The status-LED firmware flashed and ran (RGB self-test → Morse "F" → green
heartbeat = last run OK). Board identity was confirmed by the USB `serial` (= MAC `00005E005301`),
not the `iProduct` string `"ESP32-S3-DevKitC-1-N8 (8 MB, No PSRAM)"`, which is only a descriptor
artifact of building on the `esp32-s3-devkitc-1` base.

## Critical: the 4MB partition pin

The `esp32-s3-zero` env uses `esp32-s3-devkitc-1` as its base board, whose default
**8MB** partition table places LittleFS at `0x670000` — past the Zero's real 4MB flash,
so `uploadfs` fails with *"will not fit in 4194304 bytes"*. The env therefore pins:

```ini
board_build.flash_size   = 4MB
board_build.partitions   = partitions-zero-4mb.csv   ; app0/app1 1.5MB + 896KB filesystem
board_upload.flash_size  = 4MB           ; bootloader header matches the chip
```

Keep these whenever touching the env. (`board_build.flash_size` alone is **not** enough —
it does not change the partition offsets.)

## Verifying a release deployment

```bash
# On the Vostro after a cold power-cycle of the S3:
tools/femtokvm-build-id

# Independently confirm that the host completed boot:
ssh vostro true
```

The production acceptance gate (corrected 2026-06-14/15) is on **warm reboot and normal
poweroff** (host stays plugged in), using the exact recorded release artifacts; cold-from-rest /
fast poweroff is a **documented known fail** (BIOS blocks HID delivery at that POST stage — do
not read a cold pass as possible, and do not gate promotion on it). Each cycle must show the
expected onboard LED state and independent host reachability. Development builds may also emit
`ENUM → 40× KEY_F1 → WINDOW_END → SETTLE_END` run reports via the config-gated syslog path.

`femtokvm-deploy` writes `deployment.json` schema v2 into the preserved release directory. It
records the source/build ID, instance and lock hashes, sanitized config hash, binary hashes and
PlatformIO package inventory. Include `--board-serial 00005E005301` for this installation. Flash
from that release without rebuilding, then retain it as the rollback baseline.

Do not pass `--flash` for the S3-Zero. The deployer rejects that combination because PlatformIO's
default reset path is unreliable on this native-USB board. Build the recorded release first, then
flash its recorded artifacts with the manual `esptool --before no_reset` procedure above.

Corrected finding (2026-06-14/15): warm reboot and normal poweroff **are** this installation's
supported production contract; cold-from-rest / fast poweroff is the documented fail (the BIOS
blocks HID keystroke delivery there — only matrix-level injection could cover it, deferred).
Automatic reboots caused by crashes should be treated as potential F1-reboot loops for the
host, not as a firmware concern; keep a physical recovery procedure for maintenance.

## Reading the build ID on a device

Each firmware build bakes its build ID (the platform short-sha it was built from) into the USB
product string. Read it locally on the host the S3 is plugged into — no network, no tty:

```bash
lsusb -d 303a: -v | grep -E "iProduct|iSerial"   # iProduct: "FemtoKVM <id>", iSerial: MAC
# or:
cat /sys/bus/usb/devices/*/product               # for the 303a device
tools/femtokvm-build-id                           # -> build=<id> board=<MAC>
```

Read it **after a cold power-cycle** of the S3 (unplug/replug the USB-C): the app's composite
descriptor (carrying `FemtoKVM <id>`) only takes the USB PHY on a clean boot. After an
esptool/warm reset the host instead shows the ROM `iProduct = "USB JTAG/serial debug unit"`
(validated 2026-06-10).

The same build ID is the run-report `fw_version`. The ID is the platform `git rev-parse --short
HEAD` when built in a clean git checkout. A build with worktree changes is labeled
`<sha>-dirty`, so it cannot silently claim to equal the clean commit. On a no-git target build it
falls back to the project manifest's `platform_ref`; `femtokvm-deploy` transports the archived
source SHA through `FEMTOK_PLATFORM_REF` for its no-git release tree. Keep a manually managed
`platform_ref` in sync with the rsync'd tree — otherwise the reported ID names a different commit
than what was flashed. If the resolver can find none of these sources, it prints a build-time
warning and bakes `unknown`.

Look up candidates with `tools/femtokvm images --build-id SHA --json`. Compare the
selection, recipe locks and hashes. Several variants may share a build ID. Use
`tools/femtokvm status HOST --json` to inspect dated USB evidence and assignments.
A build ID by itself cannot prove which unit is connected or who logged in.

## Arming the CDC console bridge

ADR-018's console bridge is disabled by default. Use `tools/femtokvm install HOST...`
from the operator machine before an outage. It only installs the helpers. Alternatively,
extract the archive from `tools/femtokvm package` and run `sh femtokvm-install-rescue`
as root. See the [operator guide](ALTA_EQUIPOS.md) for distro checks and VM USB ownership.
On the prepared target use root, sudo or doas to run these commands as appropriate:

```bash
sudo femtokvm-console-arm status
sudo femtokvm-console-arm arm
sudo femtokvm-console-arm disarm
```

`arm` first displays a security notice and requires explicit confirmation. LAN Rescue is a
limited-security recovery mechanism, not a hardened remote-access service: its 15-minute window
reduces exposure but does not make a hostile or uncontrolled network safe. Cancel and wait for a
controlled environment if the network cannot be trusted. Non-interactive automation may pass
`arm --yes` only when the operator has already accepted that risk; the notice is still printed.

For a target without the helpers, new S3 Zero rescue builds expose a read-only FEMTO drive.
With a free mount point, run `mount -r LABEL=FEMTO /mnt && sh /mnt/rescate` as root.
Use `sh /mnt/rescate disarm` to close it, optionally `sh /mnt/install` to install the helpers,
then `umount /mnt`. This path uses a runtime systemd drop-in under /run when applicable.
On existing boards verify the drive is present first. Keep a separate kit for DevKitC.

The helper matches ttyACM ports by USB vendor and product in sysfs, independent of
interface order or udev symlinks. It sends the local ARM handshake and waits for an ACK.
Alpine uses one BusyBox getty tracked by PID and process start time in /run.
On systemd targets the helper starts the matching `serial-getty@ttyACMx.service`.
Before starting that instance it installs an instance-specific systemd drop-in with `TTYReset=no`
and a plain `agetty` configuration. This is required because systemd's defensive TTY reset emits
cursor queries before a TLS client exists; delayed terminal-emulator replies otherwise enter the
serial login stream as username bytes.
If ARM fails after stopping an active getty, the helper restores that previous active state before
returning an error. A getty that was already inactive remains inactive.
After the firmware acknowledges ARM, it no longer parses the CDC control stream: all bytes,
including getty output produced before the TLS client connects, belong to the console bridge.
To replace an abandoned armed wait, run `disarm` and then `arm`; do not send a second ARM command
into the armed getty stream.
Stopping the getty drops DTR; after five seconds the firmware closes the rescue endpoint and
clears pending console bytes.

Successful ARM output includes:

```text
endpoint: 192.0.2.161:2414 (expires in 900s)
session code: abcd-2345-efgh
```

On a machine with no FemtoKVM tooling installed, bootstrap it with the S3 itself:

```bash
curl -fsSL http://192.0.2.161/install.sh | sh
```

The installer prompts for the 12-character session code (`xxxx-xxxx-xxxx`) shown on the arm
console, downloads the encrypted PSK bundle from the S3, decrypts it locally, and opens the TLS-PSK
console. It only needs `curl` and `openssl`. As of ADR-019 the PSK is **ephemeral per-arm** and
**window-scoped**: the installer no longer writes a persistent `~/.config/femtokvm/rescue.psk` file.
Each ARM mints a fresh PSK, so each session bootstraps through the encrypted bundle — there is no
cached PSK to reuse on a later arm.

The TLS endpoint displays the same session code. Compare it with the local ARM output and press
Enter. Only then does the serial getty banner and login prompt appear. The endpoint uses TLS 1.2
ECDHE-PSK, accepts one confirmed session, and closes when that session ends or the ARM window
expires. `tools/femtokvm-rescue-connect` disables local terminal echo while it runs so the Vostro
password is not shown as you type it.

PSK convention (ADR-019 — ephemeral per-arm):

- Generated fresh at every ARM (`esp_fill_random` in `finish_arm`); never stored in config and never
  checked into Git. There is **no** `rescue_psk_hex` in `config.json` and **no** persistent
  `~/.config/femtokvm/rescue.psk` file — operator and install.sh caches are window-scoped only.
- Delivered solely through the SAS-encrypted bundle, which the S3 serves as `install.sh` plus an
  encrypted `rescue.psk.enc` only while armed. The session code is 12 base32 chars
  (`xxxx-xxxx-xxxx`, 60 bits, PBKDF2 20k iterations — see ADR-019).
- A cracked bundle is worthless once the ARM window closes — there is no cross-arm value to protect.

The helper rejects symlinks, extra lines, wrong ownership, and broader permissions. Both the
installer and helper currently pass the PSK to `openssl s_client` through `-psk`; a same-host
process allowed to inspect command lines can read it while the rescue session is active. Treat the
operator machine as part of the trusted recovery boundary.

Set `FEMTOKVM_TTY=/dev/serial/by-id/...` when more than one matching ESP32-S3 CDC device is
connected. The raw bench-relay `:2414` listener used during bench validation is not a deployment
configuration. ADR-018 step 4 replaces it with a direct, single-session TLS-PSK endpoint on the
S3 that exists only during the ARM maintenance window.

For operator confidence, `tools/femtokvm-console-arm status` reports whether the matching
`serial-getty@ttyACMx.service` is active for the connected device.

### Two session-code checks (why both) + recovery

The session code (SAS) is checked at two points, on purpose — they protect different paths and
are **not** redundant:

- **Bootstrap (`curl install.sh`) types the code to *decrypt* the PSK bundle.** The bundle ships
  encrypted; without the code (shown only on the local arm console) a network sniffer cannot
  recover the PSK. This is inherent to bootstrapping a machine that has no PSK yet.
- **The TLS console then shows the code again for a compare + Enter (`confirm_sas`).** This is the
  per-session liveness / anti-MITM check.

**As of ADR-019 the PSK is ephemeral per-arm** — minted fresh on each ARM and never persisted — so
every session bootstraps through the encrypted bundle and performs the full code ceremony. There is
no cached `~/.config/femtokvm/rescue.psk` to reuse and no per-install `rescue_psk_hex` to write by
hand; the old "one-time ceremony, then reconnect from cache" shortcut no longer applies.

**If `curl install.sh | sh` hangs or a session is interrupted:** the firmware now self-recovers
from a dead/abandoned TLS session — a vanished peer is detected by TCP keepalive within ~35 s,
after which the device disarms and is re-armable. For an immediate recovery, run `sudo
femtokvm-console-arm disarm` (drops DTR; the firmware force-closes the bridge even mid-spin), then
`arm` again for a fresh code and window. `openssl`/connect now fail loud via a
bounded preflight instead of blocking silently. **To take over a session that is currently live,
run `disarm` then `arm`** — a bare `arm` during a live session cannot reach the firmware (the
bridge owns the CDC) and reports a "no reply" timeout; `disarm` cleanly ends the session first. A *separate*, deeper USB-CDC-descriptor stuck (the
warm-vs-cold-boot quirk) can still require a cold power-cycle; that residual is out of scope for
the socket-level fix.

## Private OTA preparation for managed Linux rescue nodes

Provision a unique key for this board under `$FEMTOK_PROJECT/private/keys/NAME.key`
before the initial USB flash. Use the same operator project for all steps. For a new
test node with a saved WiFi network, generate the key once. Never replace a deployed
key without reprovisioning LittleFS.

```sh
export FEMTOK_PROJECT="$HOME/.femtokvm"
mkdir -p "$FEMTOK_PROJECT/private/keys"
(umask 077 && set -C && openssl rand -hex 24 > "$FEMTOK_PROJECT/private/keys/bench1.key") &&
  tools/femtokvm --non-interactive new bench1 --solution rescue --network lab \
    --host linux-bench --ota-url http://SERVER:8080/bench1/manifest.json
```

Replace SERVER with an operator-controlled LAN address. Flash by USB first to provision
the board, key, URL and 60-second check interval. For older Zero boards also check the
partition migration above. Reusing a firmware image never copies another device's key.

For a **newer** clean release built with `tools/femtokvm release bench1`, set IMAGE to its
directory. Supply the actual running version and a sequence above the highest ever signed for
that device. The CLI can check only the sequences in this local staging directory.

```sh
tools/femtokvm ota bench1 --image "$IMAGE" --current 0.8.0 --seq 7
```

This stages `private/ota/bench1/7/{firmware.bin,manifest.json}` locally. It does not publish,
arm, flash or establish acceptance. Keep the staging history. To test on the bench, serve
only the two files under the configured path on the operator's LAN server. Make the binary
available before the manifest. With an empty document root dedicated to this board, for
example, copy the two files into its bench1 subdirectory and run
`python3 -m http.server 8080 --bind SERVER --directory WEBROOT` in the foreground.
Never serve the project directory. Stop the temporary server after testing.

Use the local `sudo femtokvm-console-arm arm` or `tools/femtokvm rescue bench1 arm`
on a prepared node. The helper starts the serial getty which holds DTR. This also opens
the rescue window. A pending update can restart the board during that window. Do not
run an interactive rescue at the same time. An existing node using the firmware default
six-hour poll may miss a 15-minute ARM. Arming does not trigger an immediate poll.

Check the new USB build ID against release.json after reboot and test the console again.
A staged image or an OTA_APPLY event alone does not confirm success. Keep production
promotion manual after bench acceptance. Automatic rollback is inert. If the device still
polls, sign a corrected newer build at a higher sequence. Otherwise recover by USB.
