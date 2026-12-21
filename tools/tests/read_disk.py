"""Extract the test kit by following FAT12 chains, without kernel mounts."""

from pathlib import Path
import struct
import sys


def read_files(image):
    assert len(image) == 128 * 512
    assert image[510:512] == b"\x55\xaa"
    fat = image[512:1024]
    assert fat == image[1024:1536]
    assert image[1536:1547] == b"FEMTO      "
    used = set()
    for pos in range(1568, 2560, 32):
        if not image[pos]:
            break
        assert image[pos + 11] == 0x21
        name = image[pos:pos + 11].decode().rstrip().lower()
        assert name.isalpha()
        cluster, size = struct.unpack_from("<HI", image, pos + 26)
        payload = bytearray()
        while cluster < 0xff8:
            assert 2 <= cluster <= 124 and cluster not in used
            used.add(cluster)
            offset = (cluster + 3) * 512
            payload.extend(image[offset:offset + 512])
            pair = struct.unpack_from("<H", fat, cluster * 3 // 2)[0]
            cluster = (pair >> 4) if cluster % 2 else (pair & 0xfff)
        assert len(payload) - 512 < size <= len(payload)
        yield name, payload[:size]


if __name__ == "__main__":
    for name, content in read_files(Path(sys.argv[1]).read_bytes()):
        (Path(sys.argv[2]) / name).write_bytes(content)
