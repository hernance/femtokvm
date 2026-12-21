"""Offline catalog of reusable images. Operator secrets are resolved separately."""
import hashlib
import json
from pathlib import Path
import shutil
import sys
import tempfile

import femtokvm_build as build
import femtokvm_config as config
import femtokvm_linux as linux
from femtokvm_device import read


def kit():
    return {path.name: hashlib.sha256(path.read_bytes()).hexdigest() for path in linux.HELPERS}


def scan(root):
    images, errors = {}, []
    bundled = config.ROOT / "catalog/releases"
    index = bundled.parent / "provenance.json"
    # Source packages may omit the entire optional catalog. A populated
    # catalog still requires a matching provenance entry for every image.
    provenance = read(index) if index.exists() else {}
    for key in provenance:
        if not (bundled / key).is_dir():
            errors.append(f"Missing bundled release {key}")
    for base in (bundled, root / "releases"):
        for path in sorted(base.glob("*")):
            if path.name.startswith(".") or not path.is_dir():
                continue
            try:
                data = build.inspect_release(path)
                key = data["release_id"]
                if path.name != key:
                    raise ValueError(f"Expected directory {key} for {path}")
                if key in images and images[key]["manifest"] != data:
                    raise ValueError(f"Conflicting manifests for {key}")
                if base == bundled and (key not in provenance
                        or not provenance[key]["commit"].startswith(data["build_id"])
                        or provenance[key]["manifest_sha256"] != build.digest(path / "release.json")):
                    raise ValueError(f"Check provenance for {key}")
                images[key] = {"path": str(path), "manifest": data, "provenance": provenance.get(key)}
            except (ValueError, OSError) as exc:
                errors.append(str(exc))
    return images, errors


def checked(root):
    images, errors = scan(root)
    if errors:
        raise ValueError("\n".join(errors))
    return images


def import_image(root, path):
    data = build.inspect_release(path)
    base = root / "releases"
    dest = base / data["release_id"]
    for row in checked(root).values():
        existing = row["manifest"]
        if existing["release_id"] == data["release_id"] and existing != data:
            raise ValueError(f"Conflicting manifests for {dest.name}")
    if dest.exists():
        if build.inspect_release(dest) != data:
            raise ValueError(f"Conflicting release {dest.name}")
    else:
        base.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=base, prefix=".import-") as tmp:
            for name in (*build.FILES, "release.json"):
                shutil.copyfile(path / name, Path(tmp) / name)
            if build.inspect_release(Path(tmp)) != data:
                raise ValueError("Release changed during import")
            Path(tmp).rename(dest)
    print(dest)


def matches(images, instance):
    selection = build.variant(instance)
    version = build.version()
    return [key for key, row in images.items()
            if row["manifest"]["selection"] == selection and row["manifest"]["version"] == version]


def restore(root, instance, args):
    images = checked(root)
    keys = matches(images, instance)
    if args.release:
        keys = [k for k in keys if k == args.release]
    if not keys:
        raise ValueError("No compatible release. Check images or run release from a clean checkout")
    if len(keys) != 1:
        raise ValueError("Choose --release from " + ", ".join(keys))
    build.pio_path()
    args.image = Path(images[keys[0]]["path"])
    print("Restore", keys[0], "from", args.image)
    build.run(root, instance, args)


def show(root, args):
    entries = [r for r in checked(root).values()
               if not args.build_id or r["manifest"]["build_id"] == args.build_id]
    if args.json:
        print(json.dumps(entries, indent=2))
        return
    for entry in entries:
        data = entry["manifest"]
        sel = data["selection"]
        enabled = [d.split("=")[0].removeprefix("FEMTOK_CAP_") for d in sel["defines"]
                   if d.startswith("FEMTOK_CAP_") and d.endswith("=1")]
        if "FEMTOK_RESCUE_DISK=1" in sel["defines"]:
            enabled.append("USB_KIT")
        print(data["release_id"], data["build_id"], sel["board"],
              ",".join(enabled) or "offline", entry["path"])


def doctor(root, as_json, inventory_view):
    images, errors = scan(root)
    tools = {"python": sys.version.split()[0], "ssh": shutil.which("ssh"), "git": shutil.which("git")}
    try:
        tools["pio"] = str(build.pio_path())
    except ValueError:
        tools["pio"] = None
    errors.extend(f"Missing tool: {key}" for key, value in tools.items() if not value)
    state = "absent"
    instances = {}
    hosts, boards = {}, {}
    if (root / "femtokvm-project.json").exists():
        state = "initialized"
        try:
            config.apply_project(root)
            hosts, boards = inventory_view(root)
            snapshot = root / "snapshot.json"
            if snapshot.exists():
                metadata = read(snapshot)
                if build.digest(root / "kits/femtokvm-rescue.tar.gz") != metadata["archive_sha256"]:
                    errors.append("Backup kit checksum mismatch")
                for key in metadata["releases"]:
                    if not (root / "releases" / key).is_dir():
                        errors.append(f"Missing backup release {key}")
            for path in sorted(config.INSTANCES_DIR.iterdir()):
                if not path.is_dir() or path.name.startswith("."):
                    continue
                label = path.name
                try:
                    config.validate(label)
                    _, instance = config.load_instance(label)
                    if instance.get("managed"):
                        config.device_config(label)
                        instances[label] = matches(images, instance)
                    else:
                        instances[label] = None
                except (config.ConfigError, OSError, ValueError, KeyError, TypeError) as exc:
                    errors.append(f"{label}: {exc}")
            for key, row in hosts.items():
                if row["instance"] and row["instance"] not in instances:
                    errors.append(f"{key}: check instance {row['instance']}")
        except (config.ConfigError, OSError, ValueError, KeyError, TypeError, AttributeError) as exc:
            errors.append(str(exc))
            state = "invalid"
    report = dict(project=str(root), hosts=len(hosts), boards=len(boards), state=state, tools=tools, kit=kit(),
                  releases=list(images), instances=instances, errors=errors)
    if as_json:
        print(json.dumps(report, indent=2))
    else:
        print("Project", root, state, len(hosts), "hosts,", len(boards), "boards")
        if state == "absent":
            print("Run tools/femtokvm init to start tracking installations.")
        for key, value in tools.items():
            print(key, value or "missing")
        print("Linux kit", ", ".join(f"{k}={v[:12]}" for k, v in report["kit"].items()))
        print("Verified releases", ", ".join(images) or "none")
        for label, ids in instances.items():
            print(label, "unmanaged" if ids is None else ", ".join(ids) or "needs build")
        for error in errors:
            print("ERROR", error)
    if errors:
        raise SystemExit(1)


def backup(root, destination):
    """Copy the managed project using an allowlist, never the generated device data."""
    destination = destination.expanduser().resolve()
    if destination.exists() or root in destination.parents:
        raise ValueError("Choose a new backup directory outside the project")
    manifest = read(root / "femtokvm-project.json")
    if config.INSTANCES_DIR != root / "instances" or manifest["instances_path"] != "instances":
        raise ValueError("Backup requires the standard managed instances/ layout")
    images = checked(root)
    files = [root / "femtokvm-project.json"]
    for path in sorted(config.INSTANCES_DIR.iterdir()):
        if not path.is_dir() or path.name.startswith("."):
            continue
        _, instance = config.load_instance(path.name)
        if not instance.get("managed"):
            raise ValueError(f"Backup only covers managed instances. Check {path.name}")
        config.validate(path.name)
        files.extend(path / name for name in ("instance.json", "device.json", "recipes.lock", "packages.config"))
    files.extend(sorted((root / "receipts").glob("*.json")))
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as temporary:
        out = Path(temporary)
        (out / "instances").mkdir()
        (out / "private").mkdir(mode=0o700)
        (out / "private/.gitignore").write_text("*\n")
        for source in files:
            if source.resolve() != source:
                raise ValueError(f"Refusing linked input {source}")
            target = out / source.relative_to(root)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, target)
        for key, row in images.items():
            target = out / "releases" / key
            target.mkdir(parents=True)
            for name in (*build.FILES, "release.json"):
                shutil.copyfile(Path(row["path"]) / name, target / name)
            if build.inspect_release(target) != row["manifest"]:
                raise ValueError("Release changed during backup")
        (out / "kits").mkdir()
        archive = out / "kits/femtokvm-rescue.tar.gz"
        archive.write_bytes(linux.archive())
        metadata = dict(schema="femtokvm.snapshot/v1", platform_build=config.build_id(),
                        kit=kit(), archive_sha256=build.digest(archive), releases=list(images))
        (out / "snapshot.json").write_text(json.dumps(metadata, indent=2) + "\n")
        out.rename(destination)
    print("Portable project", destination)
    print("Back up private/networks and private/keys separately. No credentials or LittleFS copied.")
