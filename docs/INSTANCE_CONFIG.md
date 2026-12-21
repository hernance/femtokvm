# FemtoKVM instance configuration

FemtoKVM instances are assembled on the build host. Package metadata, Kconfig,
templates and validation tooling are never compiled into the ESP32-S3 firmware.

## Managed projects

Use `tools/femtokvm new` to create a managed instance. The operator project
stores the device settings, package configuration, recipe locks and a reference
to a named network. Its private files supply WiFi and optional OTA credentials.
See [the catalog](../catalog/README.md) for local builds. The reference
instances below still use the original monorepo workflow. External catalogs
remain deferred.

## Concepts

- `packages/core/` contains mandatory runtime foundations.
- `packages/capabilities/` contains reviewed firmware or host integrations.
- `packages/recipes/` contains declarative keystroke recipes.
- `templates/` provides initial package selections.
- `instances/` records the reproducible, secret-free selection for one device.
  In **v0.1**, these instance trees are stored inside the same repository as the
  platform tooling.

Community contributions are limited to declarative recipes. Capabilities can
contain privileged host integration or C++ and therefore require review in the
main repository.

## Commands

```bash
make init-instance INSTANCE=my-s3 TEMPLATE=blank MODE=release
make menuconfig INSTANCE=vostro-14-5480-bench-01
make lock-recipes INSTANCE=vostro-14-5480-bench-01
make validate-config INSTANCE=vostro-14-5480-bench-01
make build-instance INSTANCE=vostro-14-5480-bench-01
make flash-instance INSTANCE=vostro-14-5480-bench-01
```

Available initial templates are `blank`, `vostro-14-5480`,
`linux-lan-rescue` and `wol`. Initialization resolves package dependencies, writes a
secret-free instance definition and locks any selected recipes.

`menuconfig` uses the vendored Kconfiglib implementation. Required packages are
hidden and forced on. Recommended packages start enabled but remain removable.

`recipes.lock` pins each selected recipe by SHA-256. Validation fails on an
unknown command, runtime mismatch, missing dependency, development-only package
in a release build, stale hash, or exceeded storage budget.

## Operator projects (v0.2 increment 1)

Instances may live in a project tree outside this repository. Pass `PROJECT`
(Make) or `--project` (CLI) to point the resolver at it:

```bash
make validate-config PROJECT=~/my-femtokvm-project INSTANCE=my-s3
python3 tools/femtokvm_config.py validate --project ~/my-femtokvm-project --instance my-s3
```

The project declares its roots in `femtokvm-project.json`
(`schema: femtokvm.project/v1`): `instances_path` and a `catalogs` list with
explicit `trust` labels. Platform packages (core, capabilities, official
recipes) are always loaded from this repository — external trees contribute
declarative instance data only, never runtime.

In this increment only the platform **official** recipe catalog is honored; a
manifest listing a community or private catalog is rejected. See
`examples/project-skeleton/` to start a project and `docs/MIGRATION_v0.2.md` to
move existing in-repo instances out.

## Development and release

The release instance targets the S3-Zero: syslog is compiled in but runtime default-off
(empty `syslog_host`), carrying the opt-in liveness beat; verbose diagnostics stay out.
The `-s3-dev` instance targets DevKitC and includes those tools.
Capabilities are compile-time constants; disabled implementations do not create runtime
dispatch, metadata parsers, or resident objects on the S3.

`example-blank-s3-zero` demonstrates the minimum image: engine and local logs,
with no installed recipe, no automatic keystrokes, no WiFi, no LAN rescue and
no syslog.

Recipes are materialized into LittleFS. Two runtimes:

- `builtin-f1-v1` — the calibrated Vostro F1 executor (compile-time
  `pressF1()` window). Existing Vostro instances stay on this path.
- `femtoscript-v0.1` — the firmware interpreter loads `/recipe.femto` and
  executes DELAY, DEFAULT_DELAY, KEYNAMEs (F1–F12, ENTER, SPACE, SHIFT, …),
  WAIT_FOR_HID_ENUM, WAIT_FOR_LED, REPORT_EVENT, ON_TIMEOUT. STRING is parsed
  but refused at execute time unless an independent confirmation channel is
  present (ADR: no autonomous STRING into a live OS). Unknown commands are
  skipped (forward-compat). Set the instance `runtime` field to
  `femtoscript-v0.1` to match a recipe that declares that runtime.

The host validator only accepts commands the selected runtime can run. Do not
claim a `.femto` is executable on `builtin-f1-v1` just because the file exists.

Secrets are never stored in instance definitions. Keep real values under:

```text
/opt/femtokvm/shared/<instance-id>/config.json
```

On a prepared Linux target this file is `root:femtokvm` mode `0640`; the
deployer copies it into the release as a service-owned `0600` build input.

`f1_enabled` is an explicit runtime safety gate and defaults to `false`. Set it
to `true` only for an installation whose HID injection behavior has been
accepted. A USB re-enumeration while Linux is already running is not
distinguishable from a BIOS enumeration on Tier-0 hardware, so an enabled F1
window can type function-key escape input into a console login after a cable
reconnect. Timing fields do not implicitly enable injection.

## Status LED (optional)

The onboard WS2812 LED gives local boot/liveness feedback (and the last run's
outcome by color). It is configured per installation in `config.json`:

- `knowledge/boards/esp32-s3.json` is the build-time S3 board catalog. The
  resolver validates its schema, unique board IDs, supported PlatformIO
  environments and LED GPIO values. An instance with an unknown board is
  rejected, and PlatformIO rejects an instance whose `board` does not match
  the selected environment.
- `status_led_gpio` — explicit LED GPIO. Omit or set `-1` to use the per-board
  default from `knowledge/boards/esp32-s3.json`. Set explicitly for clones or
  ambiguous-revision boards (e.g. DevKitC-1 v1.0 GPIO48 vs v1.1 GPIO38).
- `status_led_probe` — `true` makes the firmware sweep candidate pins
  (21/38/48/18) at boot so you can see which one drives your LED, then record it.
- `status_led_brightness` — `0`–`255` (default `24`).

If no pin resolves (unknown board and no explicit `status_led_gpio`), the LED is
disabled and the device runs normally. The Waveshare ESP32-S3-Zero defaults to
GPIO21.

The catalog does **not** autodetect a physical board from its fingerprint. The
instance selects the PlatformIO board environment; fingerprint fields are
descriptive evidence for operators. Ambiguous revisions such as DevKitC-1 v1.0
versus v1.1 deliberately resolve to no LED default until the installation sets
`status_led_gpio` or runs the probe.

Heartbeat colors: green = last bypass confirmed (host LED change seen), amber = injected but
unconfirmed (normal on hosts with no LED report — not a failure), red = never enumerated, blue =
no run yet.

## Linux rescue kit

See the [operator guide](ALTA_EQUIPOS.md) for preinstallation and temporary
recovery. New Zero rescue instances enable the FEMTO drive by default.
Use `--no-usb-kit` to omit it. A missing `rescue_disk` field leaves it disabled
for older instances. DevKitC uses a separate kit. The drive is compiled into the
application independently of the private filesystem.

## Linux target deployment

The deployment flow below also belongs to the current **v0.1 monorepo model**:
the operator synchronizes a copy of this repository to the Linux target and
builds one of the in-repo instances there. This is the current documented
behavior even though the long-term direction is to deploy from an operator-owned
project tree or from a materialized release derived from that project.

Run the one-time target bootstrap as root:

```bash
sudo tools/femtokvm-target-install --operator "$USER"
```

Normal deployment runs as the locked `femtokvm` service user. Root deployment
remains available for exceptional target policies, but requires
`--allow-root` and produces an explicit privileged-mode warning.

The operator synchronizes source into `/opt/femtokvm/incoming/`, which is
group-writable by `femtokvm`. This avoids granting the service account access
to the operator's home directory. Successful deployments update
`/opt/femtokvm/releases/current`. Deployment refuses a dirty source worktree
and writes `deployment.json` with source, instance, recipe-lock, sanitized
configuration, all flashed artifact and toolchain hashes. Pass `--board-serial`
when preparing a device-specific production release. Preserve that release
directory as the rollback baseline.

Targets exposing both native CDC and a UART/JTAG bridge must pass the stable
bridge path explicitly:

```bash
femtokvm-deploy --source /opt/femtokvm/incoming/current \
  --instance vostro-14-5480-bench-01-s3-dev --flash \
  --port /dev/serial/by-id/usb-1a86_USB_Single_Serial_*-if00
```

LAN rescue is separate from normal deployment and remains an explicit operator
action:

```bash
sudo femtokvm-console-arm arm
```
