"""Prepare private USB images, reusable firmware variants and offline OTA staging."""

import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

import femtokvm_config as config
from femtokvm_device import read
from femtokvm_linux import HELPERS

TOOLS = config.ROOT / "tools"
FW = config.ROOT / "firmware"
FILES = ("bootloader.bin", "partitions.bin", "boot_app0.bin", "firmware.bin")
ZERO = "esp32-s3-zero"


def digest(path):
    if not path.is_file() or not path.stat().st_size:
        raise ValueError(f"Missing or empty image: {path}")
    return hashlib.sha256(path.read_bytes()).hexdigest()


def version():
    text = (FW / "src/feature_config.h").read_text()
    match = re.search(r'^#define FEMTOK_FW_SEMVER "(\d+\.\d+\.\d+)"$', text, re.M)
    if not match:
        raise ValueError("Missing firmware semver")
    return match[1]


def variant(instance):
    name = instance["id"]
    return {"board": instance["board"], "runtime": instance["runtime"],
            "mode": instance["build_mode"], "defines": config.cpp_defines(name),
            "recipes": read(config.instance_dir(name) / "recipes.lock")["recipes"]}


def manifest(path, instance, build, selection):
    hashes = {f: digest(path / f) for f in FILES}
    return {"schema": "femtokvm.release/v1", "build_id": build,
            "version": version(), "release_id": version() + "+" + hashes["firmware.bin"][:12],
            "selection": selection, "sha256": hashes}


def inspect_release(path):
    """Check the bytes even if the checkout has moved on to a different version."""
    if ({entry.name for entry in path.iterdir()} != {*FILES, "release.json"}
            or any(entry.is_symlink() for entry in path.iterdir())):
        raise ValueError(f"Expected only four platform binaries and release.json in {path}")
    data = read(path / "release.json")
    build = data.get("build_id")
    if not isinstance(build, str) or not re.fullmatch("[a-f0-9]{7,40}", build):
        raise ValueError("Only clean release builds can be reused")
    sel = data.get("selection")
    semver = data.get("version")
    hashes = {f: digest(path / f) for f in FILES}
    if (not isinstance(sel, dict) or sel.get("mode") != "release"
            or set(sel) != {"board", "runtime", "mode", "defines", "recipes"}
            or not isinstance(sel["defines"], list) or not all(isinstance(d, str) for d in sel["defines"])
            or not isinstance(sel["recipes"], list) or not isinstance(sel["board"], str)
            or not isinstance(sel["runtime"], str)
            or not isinstance(semver, str) or not re.fullmatch(r"[0-9]+[.][0-9]+[.][0-9]+", semver)
            or data != {"schema": "femtokvm.release/v1", "build_id": build,
                        "version": semver, "release_id": semver + "+" + hashes["firmware.bin"][:12],
                        "selection": sel, "sha256": hashes}):
        raise ValueError(f"Invalid manifest or corrupt release in {path}")
    return data


def verify(path, instance):
    data = inspect_release(path)
    if data["version"] != version() or data["selection"] != variant(instance):
        raise ValueError("Wrong version, incompatible selection or corrupt release")
    return data


def pio_path():
    pio = os.getenv("PIO") or shutil.which("pio") or str(Path.home() / ".platformio/penv/bin/pio")
    if not shutil.which(pio):
        raise ValueError("PlatformIO not found. Set PIO to the executable")
    return Path(shutil.which(pio))


def build(root, instance, out, image, include_fs):
    label, board = instance["id"], instance["board"]
    pio = pio_path()
    env = dict(os.environ, FEMTOK_PROJECT=str(root), FEMTOK_INSTANCE=label,
               PLATFORMIO_BUILD_DIR=str(root / "private" / "work" / label))
    env.pop("FEMTOK_WIFI_PASS", None)
    if not include_fs:
        epoch = subprocess.check_output(["git", "show", "-s", "--format=%ct", "HEAD"],
                                        cwd=config.ROOT, text=True).strip()
        if not epoch.isdecimal():
            raise ValueError("Cannot resolve release commit timestamp")
        env["SOURCE_DATE_EPOCH"] = epoch
    work = Path(env["PLATFORMIO_BUILD_DIR"]) / board

    def compile_target(*targets):
        subprocess.run([pio, "run", "-s", "-e", board, *targets], env=env, cwd=FW, check=True)

    if image:
        data = verify(image, instance)
        for filename in FILES:
            shutil.copyfile(image / filename, out / filename)
        shutil.copyfile(image / "release.json", out / "release.json")
        verify(out, instance)
    else:
        selection = variant(instance)
        build_id = config.build_id()
        compile_target()
        if build_id != config.build_id() or selection != variant(instance):
            raise ValueError("Build inputs changed, retry")
        for filename in FILES:
            if filename != "boot_app0.bin":
                shutil.copyfile(work / filename, out / filename)
        core = Path(json.loads(subprocess.check_output(
            [pio, "system", "info", "--json-output"], env=env))["core_dir"]["value"])
        shutil.copyfile(core / "packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin",
                        out / "boot_app0.bin")
        data = manifest(out, instance, build_id, selection)
        (out / "release.json").write_text(json.dumps(data, indent=2) + "\n")
    # DevKitC currently uses default.csv, whose app slots are smaller than
    # the historic instance estimate. Check the actual pinned layout too.
    slot = 0x180000 if board == ZERO else 0x140000
    if (out / "firmware.bin").stat().st_size > slot - instance["minimum_flash_headroom_bytes"]:
        raise ValueError("Image exceeds the application slot budget")
    if include_fs:
        (work / "littlefs.bin").unlink(missing_ok=True)
        compile_target("-t", "buildfs")
        fs = work / "littlefs.bin"
        if fs.stat().st_size != (0xE0000 if board == ZERO else 0x160000):
            raise ValueError("LittleFS does not match the board layout")
        shutil.copyfile(fs, out / fs.name)
    return data


def flash(path, board, port):
    pio = pio_path()
    env = dict(os.environ, PATH=str(pio.parent) + os.pathsep + os.environ["PATH"])
    if board == ZERO:
        # Use the boot_app0 paired with these exact bytes.
        env["FEMTOK_BOOT_APP0"] = str(path / "boot_app0.bin")
        subprocess.run([TOOLS / "femtokvm-flash-zero", "--build-dir", path,
                        "--port", port, "--yes"], env=env, check=True)
    else:
        subprocess.run(["esptool", "--chip", "esp32s3", "--port", port,
                        "write_flash", "0x0", "bootloader.bin", "0x8000", "partitions.bin",
                        "0xe000", "boot_app0.bin", "0x10000", "firmware.bin",
                        "0x290000", "littlefs.bin"], cwd=path, env=env, check=True)


def stage_ota(root, instance, args):
    label = instance["id"]
    settings = config.device_config(label)
    if not settings.get("ota_url"):
        raise ValueError("Configure a per-device OTA URL and key before USB provisioning")
    data = verify(args.image, instance)
    if not re.fullmatch(r"\d+\.\d+\.\d+", args.current) or (
            tuple(map(int, args.current.split("."))) >= tuple(map(int, data["version"].split(".")))):
        raise ValueError("OTA needs a strictly newer version")
    directory = root / "private" / "ota" / label
    directory.mkdir(parents=True, exist_ok=True)
    previous = max((int(p.name) for p in directory.iterdir() if p.name.isdigit()), default=0)
    if not previous < args.seq <= 0xffffffff:
        raise ValueError("Sequence must increase and fit uint32")
    url = settings["ota_url"].rsplit("/", 1)[0] + "/firmware.bin"
    if len(url.encode()) > 191:
        raise ValueError("OTA binary URL too long")
    with tempfile.TemporaryDirectory(dir=directory) as temp:
        target = Path(temp)
        binary = target / "firmware.bin"
        shutil.copyfile(args.image / binary.name, binary)
        if digest(binary) != data["sha256"][binary.name]:
            raise ValueError("Firmware changed while staging")
        subprocess.run([sys.executable, TOOLS / "ota_sign.py", "--bin", binary,
                        "--seq", str(args.seq), "--build-id", data["build_id"],
                        "--version", data["version"], "--url", url,
                        "--key-file", root / "private/keys" / (label + ".key"),
                        "--out", target / "manifest.json"], check=True)
        target.rename(directory / str(args.seq))
    print("Staged locally only:", directory / str(args.seq))


def run(root, instance, args):
    label, board = instance["id"], instance["board"]
    if args.action == "ota":
        return stage_ota(root, instance, args)
    release = args.action == "release"
    if release:
        if instance["build_mode"] != "release" or not re.fullmatch("[a-f0-9]{7,40}", config.build_id()):
            raise ValueError("Use a clean Git checkout and release mode")
    else:
        if args.image:
            verify(args.image, instance)
        if args.dry_run or args.flash:
            print("USB:", "Zero, hold BOOT and tap RESET" if board == ZERO else "DevKitC UART")
            print("Full flash replaces LittleFS. Back up /runs.log and configuration first.")
        if args.dry_run:
            print("Preview only. No compilation, flash or SSH.")
            return
        if args.flash != bool(args.port):
            raise ValueError("Writing requires both --flash and --port")
    base = root / ("releases" if release else "private/builds")
    base.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=base) as temporary:
        out = Path(temporary)
        data = build(root, instance, out, None if release else args.image, not release)
        if release:
            verify(out, instance)
            dest = base / data["release_id"]
            for existing in base.glob(data["version"] + "+*/release.json"):
                old = read(existing)
                if old["selection"] == data["selection"] and old != data:
                    raise ValueError("This variant already has different bytes at the same version")
            if dest.exists():
                verify(dest, instance)
            else:
                out.rename(dest)
        else:
            dest = base / label
            dest.mkdir(exist_ok=True)
            for filename in (*FILES, "littlefs.bin", "release.json"):
                (out / filename).replace(dest / filename)
    print("Prepared", data["release_id"], "build", data["build_id"], "in", dest)
    if release:
        return
    rescue = "capability.lan-rescue" in config.validate(label)["selected"]
    if rescue:
        kit = dest / "linux"
        kit.mkdir(exist_ok=True)
        for helper in HELPERS:
            shutil.copy(helper, kit)
        if instance.get("rescue_disk"):
            print("Offline as root with an empty /mnt: mount -r LABEL=FEMTO /mnt && sh /mnt/rescate")
        print("For a separate drive copy only", kit, "and run sh femtokvm-install-rescue as root.")
    if args.flash:
        if args.interactive and board == ZERO:
            input("Enter download mode now (hold BOOT, tap RESET, release BOOT), then press Enter: ")
        flash(dest, board, args.port)
        print("USB write finished. Device acceptance pending.")
    elif args.action == "restore":
        print("Local restore only. Use deploy with --image and explicit flash options to write USB.")
    else:
        print("No hardware touched. To write, add --flash --port DEVICE.")
    if rescue:
        print(f"Linux: tools/femtokvm rescue {label} install, then verify and arm")
