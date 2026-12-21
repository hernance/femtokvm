#!/bin/sh
# Real PlatformIO LittleFS builds. Synthetic project only, no lab, SSH, USB or flash.
set -eu
cd "$(dirname "$0")/.."
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
export FEMTOK_PROJECT="$scratch/source"
fk() { tools/femtokvm --non-interactive "$@"; }
FEMTOK_WIFI_PASS=test-fixture-only fk network lab --ssid fixture-net
fk new shared --solution rescue --network lab
fk new other --from shared
# Exercise the source distribution without assuming any bundled binaries.
fk release shared
fk register alpha --instance shared
fk register beta --instance other
fk assign alpha TEST01
fk return alpha TEST01 --disarmed
fk backup "$scratch/recovered"
mv "$scratch/source" "$scratch/unavailable"
export FEMTOK_PROJECT="$scratch/recovered"
if fk restore alpha --dry-run >"$scratch/preview" 2>&1; then
    echo "A backup unexpectedly included network credentials" >&2
    exit 1
fi
grep -q 'lab.json' "$scratch/preview"
FEMTOK_WIFI_PASS=test-fixture-only fk network lab --ssid fixture-net
fk doctor
for host in beta alpha; do
    fk assign "$host" TEST01
    fk restore "$host"
    fk return "$host" TEST01 --disarmed
done
fk boards --json >"$scratch/boards.json"
fk inventory --json >"$scratch/hosts.json"
python3 - "$scratch" <<'PY'
import hashlib
import json
from pathlib import Path
import sys

scratch = Path(sys.argv[1])
root = scratch / "recovered"
snapshot = json.loads((root / "snapshot.json").read_text())
images = root / "private/builds"
assert json.loads((scratch / "boards.json").read_text())["boards"]["TEST01"]["state"] == "free"
hosts = json.loads((scratch / "hosts.json").read_text())["inventory"]
assert set(hosts) == {"alpha", "beta"} and all(not row["last_verified"] for row in hosts.values())
for name in ("shared", "other"):
    path = images / name
    manifest = json.loads((path / "release.json").read_text())
    assert manifest["release_id"] in snapshot["releases"]
    for filename, expected in manifest["sha256"].items():
        assert hashlib.sha256((path / filename).read_bytes()).hexdigest() == expected
    for filename, expected in snapshot["kit"].items():
        assert hashlib.sha256((path / "linux" / filename).read_bytes()).hexdigest() == expected
assert (images / "shared/firmware.bin").read_bytes() == (images / "other/firmware.bin").read_bytes()
assert (images / "shared/littlefs.bin").read_bytes() != (images / "other/littlefs.bin").read_bytes()
print("PASS: portable records, identical firmware, distinct filesystems and matching Linux helpers")
PY
