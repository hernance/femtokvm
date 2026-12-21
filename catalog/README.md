# Reusable firmware

This experimental source distribution starts with an empty catalog. Make a
local image from a clean Git clone, or import a five-file directory from a
source you trust. The operator project is separate from the source checkout.
Use macOS or Linux with Git, Python 3.10+, Make and PlatformIO.

## Build a Zero rescue image

Save your operator project outside the checkout. Use an interactive terminal
to enter WiFi details. The example uses a new project and a new network name.

```sh
make verify-builds
export FEMTOK_PROJECT="$HOME/.femtokvm"
tools/femtokvm init
tools/femtokvm network site
tools/femtokvm --non-interactive new rescue-node --solution rescue --network site
tools/femtokvm release rescue-node
tools/femtokvm images --json
tools/femtokvm restore rescue-node --dry-run
tools/femtokvm restore rescue-node
```

The release directory contains `release.json`, `bootloader.bin`, `partitions.bin`,
`boot_app0.bin` and `firmware.bin`. Keep network files, device keys, logs,
receipts and the generated LittleFS image in the operator project. Restore
reuses the platform binaries and creates a private filesystem with PlatformIO.
It does not flash the board. For USB provisioning, see [the operator guide](../docs/ALTA_EQUIPOS.md).

## Import and identify an image

Run `tools/femtokvm import-image PATH` on the extracted release directory.
The CLI checks the file set, manifest and hashes. Verify the source separately.
Use `images --build-id SHA --json` to see all variants of a revision and
`restore ID --release VERSION+HASH` to select one. Restore requires the current
firmware version and matching board, compile options and recipe locks.

The read-only USB kit is compiled into the Zero rescue firmware. The separate
Linux kit comes from the checkout running `tools/femtokvm package`.
Compare the helper hashes from `doctor --json` at the corresponding revision.
See [platformio.ini](../firmware/platformio.ini) for pinned build dependencies.
Use `make test-restore` in a clean Git clone to exercise a full local build and
a two-instance restore with synthetic settings. No board or SSH target is needed.
