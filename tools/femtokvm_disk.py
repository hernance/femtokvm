"""Build a small FAT12 volume from an allowlist of public Linux scripts only."""

from pathlib import Path
import struct
import sys

from femtokvm_linux import TOOLS

SECTOR = 512
BLOCKS = 128
START = 5  # boot + 2 FATs + 32 directory entries
RESCATE = b'''#!/bin/sh
set -eu
cd "$(dirname "$0")"
export FEMTOKVM_SYSTEMD_ROOT=/run/systemd/system
[ "$#" -gt 0 ] || set -- arm
if [ -f arm ]; then exec sh ./arm "$@"; fi
exec sh ./ARM "$@"
'''


def volume():
    files = {
        "RESCATE": RESCATE,
        "ARM": (TOOLS / "femtokvm-console-arm").read_bytes(),
        "BUILDID": (TOOLS / "femtokvm-build-id").read_bytes(),
        "INSTALL": (TOOLS / "femtokvm-install-rescue").read_bytes(),
    }
    data = bytearray(BLOCKS * SECTOR)
    label = b"FEMTO      "
    data[:11] = b"\xeb\x3c\x90FEMTOKVM"
    struct.pack_into("<HBHBHHBHHHII", data, 11, SECTOR, 1, 1, 2, 32, BLOCKS,
                     0xf8, 1, 32, 2, 0, 0)
    struct.pack_into("<BBBI11s8s", data, 36, 0x80, 0, 0x29, 0x46454d54, label, b"FAT12   ")
    data[510:512] = b"\x55\xaa"
    fat = bytearray(SECTOR)
    fat[:3] = b"\xf8\xff\xff"
    root = 3 * SECTOR
    struct.pack_into("<11sB", data, root, label, 8)
    cluster = 2
    for index, (name, payload) in enumerate(files.items(), 1):
        count = (len(payload) + SECTOR - 1) // SECTOR
        end = cluster + count
        if not count or end - 2 > BLOCKS - START:
            raise ValueError("Invalid USB rescue kit size")
        # Read-only archive, lowercase basename and a fixed 1980-01-01 timestamp.
        entry = root + index * 32
        struct.pack_into("<11sBB3xHH4xHHI", data, entry, name.encode().ljust(11),
                         0x21, 8, 33, 33, 33, cluster, len(payload))
        offset = (START + cluster - 2) * SECTOR
        data[offset:offset + len(payload)] = payload
        for c in range(cluster, end):
            value = c + 1 if c + 1 < end else 0xfff
            # Adjacent FAT12 entries share a byte, filled in ascending order.
            pos = c + c // 2
            value <<= 4 if c % 2 else 0
            fat[pos] |= value & 0xff
            fat[pos + 1] = value >> 8
        cluster = end
    data[SECTOR:root] = fat * 2
    return bytes(data)


def write_header(path):
    image = volume()
    rows = [", ".join(map(str, image[i:i + 24])) for i in range(0, len(image.rstrip(b"\0")), 24)]
    content = f"static const uint8_t rescue_image[{len(image)}] = {{\n" + ",\n".join(rows) + "\n};\n"
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text() != content:
        path.write_text(content)


if __name__ == "__main__":
    Path(sys.argv[1]).write_bytes(volume())
