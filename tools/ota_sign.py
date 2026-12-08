#!/usr/bin/env python3
"""Produce a signed FemtoKVM OTA manifest for a firmware binary.

The device pulls this manifest (outbound GET) and verifies it with the per-device
HMAC key from its /config.json before flashing. The canonical signed string and
field set MUST match firmware/lib/femto_core/ota_manifest.cpp exactly:

    canonical = f"{seq}\\n{version}\\n{url}\\n{size}\\n{sha256_hex}"
    sig       = hex(HMAC_SHA256(key, canonical))

`seq` is a monotonic release counter — increment it for every published manifest.
The device persists the highest seq it has ever verified and rejects anything
lower as a replay.

Usage:
    ota_sign.py --bin firmware.bin --version 0.2.0 --seq 7 \\
        --url http://192.0.2.30/femtokvm/femtokvm-0.2.0.bin \\
        --key-file device-42.key            # or --key 'literal-secret'
        [--out manifest.json]

The key is a per-device secret (>= 16 bytes). Keep it off the device's flash dump
scope; treat the signing host as the trusted release machine.
"""
import argparse, hashlib, hmac, json, sys

MIN_KEY_LEN = 16  # mirrors OTA_MIN_KEY_LEN in firmware


def main() -> int:
    ap = argparse.ArgumentParser(description="Sign a FemtoKVM OTA manifest.")
    ap.add_argument("--bin", required=True, help="path to the firmware .bin")
    ap.add_argument("--version", required=True, help='e.g. "0.2.0"')
    ap.add_argument("--seq", required=True, type=int, help="monotonic release counter (>=1)")
    ap.add_argument("--url", required=True, help="URL where the device will fetch the .bin")
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--key", help="HMAC key as a literal string")
    g.add_argument("--key-file", help="file containing the HMAC key (whitespace-trimmed)")
    ap.add_argument("--out", help="write manifest here (default: stdout)")
    ap.add_argument("--build-id", required=True,
                    help="git-derived build ID baked into the firmware (e.g. abc1234); "
                         "must not be 'unknown'")
    a = ap.parse_args()

    if a.seq < 1:
        ap.error("--seq must be >= 1 (0 is reserved for 'never seen')")

    if a.build_id.strip().lower() == "unknown":
        ap.error("--build-id 'unknown' is rejected: build the firmware from a clean "
                 "git commit (femtokvm-build-id tool produces the correct value)")

    key = a.key if a.key is not None else open(a.key_file, "rb").read().decode().strip()
    if len(key.encode()) < MIN_KEY_LEN:
        ap.error(f"key must be at least {MIN_KEY_LEN} bytes (got {len(key.encode())}); "
                 "the firmware fails closed on shorter keys")

    data = open(a.bin, "rb").read()
    size = len(data)
    if size == 0:
        ap.error("firmware binary is empty")
    sha = hashlib.sha256(data).hexdigest()

    canonical = f"{a.seq}\n{a.version}\n{a.url}\n{size}\n{sha}"
    sig = hmac.new(key.encode(), canonical.encode(), hashlib.sha256).hexdigest()

    manifest = {
        "schema": "femtokvm.ota-manifest/1",
        "seq": a.seq,
        "version": a.version,
        "url": a.url,
        "size": size,
        "sha256": sha,
        "sig": sig,
        "build_id": a.build_id,
    }
    text = json.dumps(manifest, indent=2) + "\n"
    if a.out:
        open(a.out, "w").write(text)
        print(f"wrote {a.out}  (seq={a.seq} version={a.version} size={size})", file=sys.stderr)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
