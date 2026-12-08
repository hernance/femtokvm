#!/usr/bin/env python3
"""Send reproducible UDP syslog probes to the femtokvm collector.

Modes:
- normal: one Python sendto() call, therefore one UDP datagram.
- --wifiudp-split: emulate arduino-esp32 WiFiUDP's 1460-byte TX buffer flush.
"""

from __future__ import annotations

import argparse
import json
import socket
import time
from typing import Iterable


WIFIUDP_TX_BUFFER = 1460


def build_report(run_id: int, key_count: int, label: str) -> str:
    events = [
        [0, "ENUM"],
        [0, "RADIO_QUIESCE"],
    ]
    events.extend([250 + i * 200, "KEY_F1"] for i in range(key_count))
    events.extend(
        [
            [8001, "WINDOW_END"],
            [11002, "SETTLE_END"],
        ]
    )
    report = {
        "schema": "femtokvm.run-report/0.2",
        "device_label": label,
        "fw_version": "0.1.0+probe",
        "mode": "discovery",
        "bios_version": "vostro-14-5480-bios-A04",
        "reset_reason": "PROBE",
        "device_boot_id": 0,
        "device_uptime_at_enum_ms": 0,
        "run_id": run_id,
        "events": events,
        "led_final": {"numlock": False, "capslock": False, "scrolllock": False},
        "wifi": {"rssi_dbm": -47, "disconnects": 0},
        "boot_succeeded": None,
    }
    return json.dumps(report, separators=(",", ":"))


def chunks(buf: bytes, n: int) -> Iterable[bytes]:
    for off in range(0, len(buf), n):
        yield buf[off : off + n]


def send_frame(host: str, port: int, frame: bytes, wifiudp_split: bool) -> list[int]:
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        if wifiudp_split:
            sizes = []
            for part in chunks(frame, WIFIUDP_TX_BUFFER):
                sock.sendto(part, (host, port))
                sizes.append(len(part))
                time.sleep(0.001)
            return sizes
        sock.sendto(frame, (host, port))
        return [len(frame)]
    finally:
        sock.close()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=1514)
    parser.add_argument("--run-id", type=int, default=int(time.time()))
    parser.add_argument("--key-count", type=int, default=40)
    parser.add_argument("--label", default="vostro-14-5480-bench-01")
    parser.add_argument("--payload-bytes", type=int, default=0)
    parser.add_argument("--wifiudp-split", action="store_true")
    args = parser.parse_args()

    if args.payload_bytes:
        body = json.dumps(
            {
                "test": "syslog-udp-probe",
                "run_id": args.run_id,
                "payload": "X" * args.payload_bytes,
            },
            separators=(",", ":"),
        )
    else:
        body = build_report(args.run_id, args.key_count, args.label)

    frame = ("<134>femtokvm: " + body + "\n").encode()
    sent_sizes = send_frame(args.host, args.port, frame, args.wifiudp_split)

    print(f"run_id={args.run_id}")
    print(f"body_bytes={len(body.encode())}")
    print(f"frame_bytes={len(frame)}")
    print(f"sent_datagrams={len(sent_sizes)}")
    print("sent_sizes=" + ",".join(str(n) for n in sent_sizes))
    if len(frame) > WIFIUDP_TX_BUFFER:
        print(f"wifiudp_risk=frame exceeds {WIFIUDP_TX_BUFFER} bytes")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
