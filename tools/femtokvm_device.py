"""Resolve operator data for a single managed instance. No PlatformIO imports."""

import ipaddress
import json
import re
from pathlib import Path
from urllib.parse import urlsplit


def name(value):
    if not isinstance(value, str) or not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_-]{0,30}", value):
        raise ValueError("Use 1–31 letters, digits, '-' or '_' starting with a letter or digit")
    return value


def read(path):
    try:
        obj = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise ValueError(f"Cannot read {path}: {exc}") from exc
    if not isinstance(obj, dict):
        raise ValueError(f"Expected a JSON object in {path}")
    return obj


def field(value, label, limit, minimum=1):
    if (not isinstance(value, str) or not minimum <= len(value.encode()) <= limit
            or any(ord(x) < 32 for x in value)):
        raise ValueError(f"Invalid {label} ({minimum}–{limit} bytes)")
    return value


def network(root, alias):
    data = read(root / "private" / "networks" / (name(alias) + ".json"))
    ssid = field(data.get("wifi_ssid"), "WiFi SSID", 32)
    password = field(data.get("wifi_pass"), "WiFi password", 63, 0)
    if ssid in ("YOUR_WIFI", "YOUR_LAN_SSID") or password in ("YOUR_PASS", "YOUR_WIFI_PASSWORD"):
        raise ValueError("Replace WiFi example values")
    return {"wifi_ssid": ssid, "wifi_pass": password}


def resolve(root: Path, instance, selected, device):
    """Build an allowlisted config matching the firmware's fixed-size buffers."""
    label = name(instance["id"])
    if device.get("id") != label:
        raise ValueError("device.json belongs to another instance")
    cfg = dict(device_label=label, bios_version="unknown", f1_enabled=False,
               syslog_host="", syslog_port=1514, enum_timeout_ms=120000)
    if "capability.wifi" in selected:
        cfg.update(network(root, device.get("network")))
    else:
        # config_parse requires a nonempty SSID even when WiFi is compiled out.
        cfg.update(wifi_ssid="offline", wifi_pass="")
    if device.get("syslog"):
        if "capability.syslog" not in selected:
            raise ValueError("Syslog is not selected")
        cfg["syslog_host"] = field(device["syslog"], "syslog host", 39)
        cfg["liveness_interval_ms"] = 300000
    if "capability.wol" in selected:
        mac = device.get("mac") or ""
        if (not re.fullmatch(r"(?:[0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}", mac)
                or int(mac[:2], 16) & 1 or mac == "00:00:00:00:00:00"):
            raise ValueError("WoL needs a unicast MAC, e.g. --mac 02:00:00:00:00:01")
        broadcast = ipaddress.IPv4Address(device.get("broadcast") or "255.255.255.255")
        cfg.update(wol_target_mac=mac.upper(), wol_broadcast_ip=str(broadcast),
                   enum_timeout_ms=0, wol_port=9, wol_retries=3, wol_interval_ms=250)
    recipes = [p for p in selected if p.startswith("recipe.")]
    if len(recipes) > 1:
        raise ValueError("Select only one HID recipe")
    if device.get("enable_keys"):
        if not recipes or device["enable_keys"] is not True:
            raise ValueError("Key injection requires an explicit recipe and opt-in")
        cfg.update(f1_enabled=True, f1_window_start_ms=200, f1_window_end_ms=8000,
                   f1_interkey_ms=200, settle_ms=3000)
    if device.get("ota_url"):
        if "capability.lan-rescue" not in selected:
            raise ValueError("Managed OTA requires the LAN rescue ARM gate")
        url = field(device["ota_url"], "OTA manifest URL", 191)
        parsed = urlsplit(url)
        if (parsed.scheme != "http" or not parsed.hostname or parsed.username is not None
                or not parsed.path.endswith("/manifest.json") or parsed.query or parsed.fragment):
            raise ValueError("Use http://HOST[:PORT]/DEVICE/manifest.json on the operator LAN")
        key = (root / "private" / "keys" / (label + ".key")).read_text().strip()
        cfg.update(ota_url=url, ota_hmac_key=field(key, "OTA key", 64, 16),
                   ota_check_interval_ms=60000)
    return cfg
