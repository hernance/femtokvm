#!/usr/bin/env python3
"""Host-side FemtoKVM package selection and instance materialization."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path


if __package__:
    from . import femtokvm_device as device
else:
    import femtokvm_device as device

ACTIVE_PROJECT = None
ROOT = Path(__file__).resolve().parents[1]
PACKAGES_DIR = ROOT / "packages"
TEMPLATES_DIR = ROOT / "templates"
INSTANCES_DIR = ROOT / "instances"
GENERATED_DIR = ROOT / "firmware" / ".generated"
FIRMWARE_DATA_DIR = ROOT / "firmware" / "data"
KCONFIG_DIR = ROOT / "tools" / "kconfig"
BOARDS_DIR = ROOT / "knowledge" / "boards"

KIND_TITLES = {
    "core": "Core",
    "capability": "Capabilities",
    "recipe": "Recipes",
}

RUNTIME_COMMANDS = {
    "builtin-f1-v1": {
        "REM",
        "WAIT_FOR_HID_ENUM",
        "REPORT_EVENT",
        "DELAY",
        "DEFAULT_DELAY",
        "F1",
    },
    "femtoscript-v0.1": {
        "REM",
        "WAIT_FOR_HID_ENUM",
        "WAIT_FOR_LED",
        "REPORT_EVENT",
        "DELAY",
        "DEFAULT_DELAY",
        "STRING",
        "ON_TIMEOUT",
        "F1",
        "F2",
        "F3",
        "F4",
        "F5",
        "F6",
        "F7",
        "F8",
        "F9",
        "F10",
        "F11",
        "F12",
        "ENTER",
        "ESC",
        "TAB",
        "SPACE",
        "BACKSPACE",
        "DELETE",
        "UP",
        "DOWN",
        "LEFT",
        "RIGHT",
        "CTRL",
        "SHIFT",
        "ALT",
        "GUI",
    },
}

TRUST_LEVELS = {"official", "community", "private"}

PROJECT_SCHEMA = "femtokvm.project/v1"

ACTIVE_PLATFORM_REF: "str | None" = None


class ConfigError(RuntimeError):
    pass


def load_json(path: Path) -> dict:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ConfigError(f"{path}: {exc}") from exc


def load_catalog() -> dict[str, dict]:
    catalog: dict[str, dict] = {}
    for path in sorted(PACKAGES_DIR.rglob("package.json")):
        package = load_json(path)
        package["_dir"] = path.parent
        package["_path"] = path
        package_id = package.get("id")
        if not package_id or package_id in catalog:
            raise ConfigError(f"{path}: missing or duplicate package id {package_id!r}")
        if package.get("kind") not in KIND_TITLES:
            raise ConfigError(f"{path}: invalid package kind")
        symbol = package.get("symbol", "")
        if not symbol.startswith("FEMTOK_"):
            raise ConfigError(f"{path}: symbol must start with FEMTOK_")
        trust = package.setdefault("trust", "official")
        if trust not in TRUST_LEVELS:
            raise ConfigError(f"{path}: invalid trust level {trust!r}")
        catalog[package_id] = package
    return catalog


def load_board_catalog() -> list[dict]:
    path = BOARDS_DIR / "esp32-s3.json"
    db = load_json(path)
    if db.get("schema") != "femtokvm.boards/v1":
        raise ConfigError(f"{path}: expected schema 'femtokvm.boards/v1'")

    boards = db.get("boards")
    if not isinstance(boards, list):
        raise ConfigError(f"{path}: boards must be a list")

    seen: set[str] = set()
    for entry in boards:
        if not isinstance(entry, dict):
            raise ConfigError(f"{path}: board entries must be objects")
        board_id = entry.get("id")
        if not board_id or board_id in seen:
            raise ConfigError(f"{path}: missing or duplicate board id {board_id!r}")
        seen.add(board_id)
        if not entry.get("matches_board"):
            raise ConfigError(f"{path}: board {board_id!r} is missing matches_board")
        if "led_gpio" in entry:
            led_gpio = entry["led_gpio"]
            if not isinstance(led_gpio, int) or not 0 <= led_gpio <= 48:
                raise ConfigError(f"{path}: board {board_id!r} has invalid led_gpio")
    return boards


def supported_build_boards() -> set[str]:
    return {entry["matches_board"] for entry in load_board_catalog()}


def instance_dir(instance_id: str) -> Path:
    path = INSTANCES_DIR / instance_id
    if not path.is_dir():
        raise ConfigError(f"unknown instance: {instance_id}")
    return path


def apply_project(project_dir: "str | os.PathLike | None") -> dict | None:
    """Point the resolver at an operator project, or the in-repo default.

    None restores the v0.1 implicit project (instances under ROOT/instances).
    A path loads femtokvm-project.json and repoints INSTANCES_DIR at its
    instances_path. Platform packages are always loaded from ROOT; in this
    increment only the official platform recipe catalog is honored, so a
    manifest that declares a community or private catalog is rejected.
    """
    global INSTANCES_DIR, ACTIVE_PLATFORM_REF, ACTIVE_PROJECT
    ACTIVE_PROJECT = Path(project_dir).resolve() if project_dir else None
    if project_dir is None:
        INSTANCES_DIR = ROOT / "instances"
        ACTIVE_PLATFORM_REF = None
        return None
    project_dir = Path(project_dir).resolve()
    manifest_path = project_dir / "femtokvm-project.json"
    manifest = load_json(manifest_path)
    if manifest.get("schema") != PROJECT_SCHEMA:
        raise ConfigError(
            f"{manifest_path}: expected schema {PROJECT_SCHEMA!r}, "
            f"got {manifest.get('schema')!r}"
        )
    ACTIVE_PLATFORM_REF = manifest.get("platform_ref")
    instances_path = manifest.get("instances_path")
    if not instances_path:
        raise ConfigError(f"{manifest_path}: missing instances_path")
    for catalog in manifest.get("catalogs", []):
        trust = catalog.get("trust")
        if trust not in TRUST_LEVELS:
            raise ConfigError(
                f"{manifest_path}: catalog {catalog.get('id')!r} has invalid "
                f"trust {trust!r}"
            )
        if trust != "official":
            raise ConfigError(
                f"{manifest_path}: catalog {catalog.get('id')!r} has trust "
                f"{trust!r}; community and private catalogs are not supported "
                f"in this release. Increment 1 resolves recipes from the "
                f"platform official catalog only."
            )
    INSTANCES_DIR = (project_dir / instances_path).resolve()
    return manifest


def load_instance(instance_id: str) -> tuple[Path, dict]:
    path = instance_dir(instance_id)
    instance = load_json(path / "instance.json")
    if instance.get("id") != instance_id:
        raise ConfigError(f"{path}/instance.json: id does not match directory")
    return path, instance


def init_instance(
    instance_id: str, template_id: str, build_mode: str, board: str | None
) -> Path:
    path = INSTANCES_DIR / instance_id
    if path.exists():
        raise ConfigError(f"instance already exists: {instance_id}")
    template_path = TEMPLATES_DIR / template_id / "template.json"
    if not template_path.is_file():
        raise ConfigError(f"unknown template: {template_id}")
    template = load_json(template_path)
    selected = set(template.get("required", []))
    selected.update(template.get("recommended", []))
    if build_mode == "dev":
        selected.update(template.get("development", []))

    catalog = load_catalog()
    pending = list(selected)
    while pending:
        package_id = pending.pop()
        package = catalog.get(package_id)
        if not package:
            raise ConfigError(f"template references unknown package: {package_id}")
        for requirement in package.get("requires", []):
            if requirement not in selected:
                selected.add(requirement)
                pending.append(requirement)

    board = board or template["board"]
    if board not in supported_build_boards():
        raise ConfigError(f"unsupported board: {board}")
    application_slot_bytes = (
        3342336 if board == "esp32-s3-devkitc-1" else 1572864
    )
    littlefs_bytes = 1507328 if board == "esp32-s3-devkitc-1" else 917504
    instance = {
        "schema": "femtokvm.instance/v1",
        "id": instance_id,
        "template": template_id,
        "board": board,
        "build_mode": build_mode,
        "runtime": "builtin-f1-v1",
        "application_slot_bytes": application_slot_bytes,
        "littlefs_bytes": littlefs_bytes,
        "minimum_flash_headroom_bytes": 32768 if build_mode == "dev" else 65536,
    }
    path.mkdir(parents=True)
    (path / "instance.json").write_text(
        json.dumps(instance, indent=2) + "\n", encoding="utf-8"
    )

    config_lines = []
    for package in catalog.values():
        symbol = config_symbol(package)
        if package["id"] in selected:
            config_lines.append(f"{symbol}=y")
        else:
            config_lines.append(f"# {symbol} is not set")
    (path / "packages.config").write_text(
        "\n".join(config_lines) + "\n", encoding="utf-8"
    )
    (path / "recipes.lock").write_text(
        json.dumps({"schema": "femtokvm.recipes-lock/v1", "recipes": []}, indent=2)
        + "\n",
        encoding="utf-8",
    )
    (path / "secrets.example.json").write_text(
        json.dumps(
            {
                "wifi_ssid": "YOUR_WIFI",
                "wifi_pass": "YOUR_PASS",
                "wol_target_mac": "",
                "wol_broadcast_ip": "255.255.255.255",
                "wol_port": 9,
                "wol_retries": 3,
                "wol_interval_ms": 250,
                "syslog_host": "",
                "syslog_port": 1514,
            },
            indent=2,
        )
        + "\n",
        encoding="utf-8",
    )
    write_lock(instance_id)
    validate(instance_id)
    return path


def config_symbol(package: dict) -> str:
    return f"CONFIG_{package['symbol']}"


def parse_config(path: Path) -> dict[str, bool]:
    values: dict[str, bool] = {}
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except OSError as exc:
        raise ConfigError(f"{path}: {exc}") from exc
    for line in lines:
        line = line.strip()
        if line.startswith("CONFIG_") and "=" in line:
            key, value = line.split("=", 1)
            values[key] = value == "y"
        elif line.startswith("# CONFIG_") and line.endswith(" is not set"):
            values[line[2 : -len(" is not set")]] = False
    return values


def selected_packages(instance_id: str) -> tuple[dict, dict[str, dict]]:
    path, instance = load_instance(instance_id)
    catalog = load_catalog()
    values = parse_config(path / "packages.config")
    selected = {
        package_id: package
        for package_id, package in catalog.items()
        if values.get(config_symbol(package), package.get("default", False))
    }
    return instance, selected


def validate_recipe(path: Path, runtime: str) -> list[str]:
    allowed = RUNTIME_COMMANDS.get(runtime)
    if allowed is None:
        return [f"{path}: unsupported runtime {runtime}"]
    errors = []
    for line_number, raw_line in enumerate(
        path.read_text(encoding="utf-8").splitlines(), start=1
    ):
        line = raw_line.strip()
        if not line:
            continue
        command = line.split(maxsplit=1)[0]
        if command not in allowed:
            errors.append(f"{path}:{line_number}: unsupported command {command}")
    return errors


def validate(instance_id: str, check_artifact: bool = False) -> dict:
    path, instance = load_instance(instance_id)
    catalog = load_catalog()
    values = parse_config(path / "packages.config")
    selected = {
        package_id: package
        for package_id, package in catalog.items()
        if values.get(config_symbol(package), package.get("default", False))
    }

    errors: list[str] = []
    if type(instance.get("rescue_disk", False)) is not bool:
        errors.append("rescue_disk must be boolean")
    if instance.get("rescue_disk") and ("capability.lan-rescue" not in selected
                                        or instance["board"] != "esp32-s3-zero"):
        errors.append("rescue_disk requires LAN rescue on ESP32-S3 Zero")
    if instance.get("board") not in supported_build_boards():
        errors.append(f"unsupported board: {instance.get('board')}")
    for package_id, package in catalog.items():
        if package.get("mandatory") and package_id not in selected:
            errors.append(f"mandatory package disabled: {package_id}")
    for package_id, package in selected.items():
        for requirement in package.get("requires", []):
            if requirement not in selected:
                errors.append(f"{package_id} requires {requirement}")
        for conflict in package.get("conflicts", []):
            if conflict in selected:
                errors.append(f"{package_id} conflicts with {conflict}")
        if package.get("development_only") and instance.get("build_mode") != "dev":
            errors.append(f"{package_id} is development-only")

    template = load_json(TEMPLATES_DIR / instance["template"] / "template.json")
    for package_id in template.get("required", []):
        if package_id not in selected:
            errors.append(f"template {template['id']} requires {package_id}")

    recipe_lock = load_json(path / "recipes.lock")
    locked = {entry["id"]: entry for entry in recipe_lock.get("recipes", [])}
    for package_id, package in selected.items():
        if package["kind"] != "recipe":
            continue
        entry = locked.get(package_id)
        if not entry:
            errors.append(f"selected recipe is not locked: {package_id}")
            continue
        recipe_path = ROOT / entry["path"]
        if not recipe_path.is_file():
            errors.append(f"locked recipe file missing: {entry['path']}")
            continue
        actual = hashlib.sha256(recipe_path.read_bytes()).hexdigest()
        if entry.get("sha256") != actual:
            errors.append(f"recipe hash mismatch: {package_id}")
        if package.get("runtime") != instance.get("runtime"):
            errors.append(
                f"{package_id} requires runtime {package.get('runtime')}, "
                f"instance has {instance.get('runtime')}"
            )
        else:
            errors.extend(validate_recipe(recipe_path, instance["runtime"]))

    flash_estimate = sum(
        int(package.get("flash_estimate_bytes", 0)) for package in selected.values()
    )
    littlefs_estimate = sum(
        int(package.get("littlefs_estimate_bytes", 0)) for package in selected.values()
    )
    littlefs_limit = int(instance["littlefs_bytes"])
    if littlefs_estimate > littlefs_limit:
        errors.append(
            f"LittleFS estimate {littlefs_estimate} exceeds {littlefs_limit} bytes"
        )

    artifact_size = None
    artifact = ROOT / "firmware" / ".pio" / "build" / instance["board"] / "firmware.bin"
    if check_artifact and artifact.is_file():
        artifact_size = artifact.stat().st_size
        usable = (
            int(instance["application_slot_bytes"])
            - int(instance["minimum_flash_headroom_bytes"])
        )
        if artifact_size > usable:
            errors.append(
                f"firmware.bin {artifact_size} exceeds usable application budget {usable}"
            )

    if errors:
        raise ConfigError("\n".join(errors))
    return {
        "instance": instance_id,
        "selected": sorted(selected),
        "recipes": [
            {"id": package_id, "trust": package["trust"]}
            for package_id, package in sorted(selected.items())
            if package["kind"] == "recipe"
        ],
        "flash_estimate_bytes": flash_estimate,
        "littlefs_estimate_bytes": littlefs_estimate,
        "littlefs_limit_bytes": littlefs_limit,
        "artifact_size_bytes": artifact_size,
    }


def kconfig_text(instance_id: str) -> str:
    _, instance = load_instance(instance_id)
    catalog = load_catalog()
    template = load_json(TEMPLATES_DIR / instance["template"] / "template.json")
    required = set(template.get("required", []))
    recommended = set(template.get("recommended", []))
    lines = [
        'mainmenu "FemtoKVM instance packages"',
        "",
        f'comment "Instance: {instance_id} ({instance["build_mode"]})"',
        "",
    ]
    for kind in ("core", "capability", "recipe"):
        lines.append(f'menu "{KIND_TITLES[kind]}"')
        for package_id, package in catalog.items():
            if package["kind"] != kind:
                continue
            lines.extend(
                [
                    f"config {package['symbol']}",
                ]
            )
            if package.get("mandatory") or package_id in required:
                lines.append("    bool")
                lines.append("    default y")
                lines.append("    option allnoconfig_y")
            else:
                lines.append(f'    bool "{package["title"]}"')
            if package_id in recommended and not (
                package.get("mandatory") or package_id in required
            ):
                lines.append("    default y")
            elif not (package.get("mandatory") or package_id in required):
                lines.append(
                    f"    default {'y' if package.get('default') else 'n'}"
                )
            for requirement in package.get("requires", []):
                lines.append(f"    depends on {catalog[requirement]['symbol']}")
            if package.get("development_only"):
                lines.append(
                    f"    depends on {'y' if instance.get('build_mode') == 'dev' else 'n'}"
                )
            lines.extend(
                [
                    "    help",
                    f"      {package['description']}",
                    (
                        "      Estimated cost: "
                        f"{package.get('flash_estimate_bytes', 0)} flash bytes, "
                        f"{package.get('littlefs_estimate_bytes', 0)} LittleFS bytes."
                    ),
                    "",
                ]
            )
        lines.append("endmenu")
        lines.append("")
    return "\n".join(lines)


def generate_kconfig(instance_id: str) -> Path:
    output = GENERATED_DIR / instance_id / "Kconfig"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(kconfig_text(instance_id), encoding="utf-8")
    return output


def write_lock(instance_id: str) -> Path:
    path, _ = load_instance(instance_id)
    _, selected = selected_packages(instance_id)
    recipes = []
    for package_id, package in sorted(selected.items()):
        if package["kind"] != "recipe":
            continue
        for name in package.get("files", []):
            recipe_path = package["_dir"] / name
            recipes.append(
                {
                    "id": package_id,
                    "path": str(recipe_path.relative_to(ROOT)),
                    "sha256": hashlib.sha256(recipe_path.read_bytes()).hexdigest(),
                }
            )
    output = path / "recipes.lock"
    output.write_text(
        json.dumps(
            {"schema": "femtokvm.recipes-lock/v1", "recipes": recipes},
            indent=2,
        )
        + "\n",
        encoding="utf-8",
    )
    return output


def device_config(instance_id: str) -> dict:
    instance, selected = selected_packages(instance_id)
    if ACTIVE_PROJECT is None or not instance.get("managed"):
        raise ConfigError("Expected a managed instance in an operator project")
    try:
        data = device.read(instance_dir(instance_id) / "device.json")
        return device.resolve(ACTIVE_PROJECT, instance, selected, data)
    except (ValueError, OSError) as exc:
        raise ConfigError(str(exc)) from exc


def materialize(instance_id: str) -> Path:
    validate(instance_id)
    instance, selected = selected_packages(instance_id)
    settings = device_config(instance_id) if instance.get("managed") else None
    if settings is not None:
        base = ACTIVE_PROJECT / "private" / "generated"
        base.mkdir(parents=True, exist_ok=True, mode=0o700)
    else:
        base = GENERATED_DIR
    output = base / instance_id / "data"
    if output.exists():
        shutil.rmtree(output)
    recipes_dir = output / "recipes"
    recipes_dir.mkdir(parents=True)

    manifest = {
        "schema": "femtokvm.materialized-instance/v1",
        "id": instance_id,
        "board": instance["board"],
        "build_mode": instance["build_mode"],
        "packages": sorted(selected),
    }
    (output / "instance.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    if settings is not None:
        with (output / "config.json").open("x", encoding="utf-8") as f:
            os.fchmod(f.fileno(), 0o600)
            json.dump(settings, f)
    else:
        config_source = FIRMWARE_DATA_DIR / "config.json"
        if not config_source.is_file():
            config_source = FIRMWARE_DATA_DIR / "config.example.json"
        shutil.copyfile(config_source, output / "config.json")
    for package_id, package in selected.items():
        if package["kind"] != "recipe":
            continue
        for name in package.get("files", []):
            source = package["_dir"] / name
            package_parts = package_id.split(".")[1:]
            destination = recipes_dir.joinpath(*package_parts[:-1])
            destination.mkdir(parents=True, exist_ok=True)
            destination = destination / f"{package_parts[-1]}.femto"
            shutil.copyfile(source, destination)
            shutil.copyfile(destination, output / "recipe.femto")
    return output


def status_led_gpio_default(board: str) -> int:
    """Per-board default LED GPIO from the board DB, or -1 if unknown/ambiguous.

    A board that maps to exactly one DB entry yields that entry's led_gpio. A
    board with zero or multiple matching entries (e.g. DevKitC v1.0 vs v1.1) is
    ambiguous and yields -1, so the operator sets status_led_gpio or probes.
    """
    matches = [
        entry
        for entry in load_board_catalog()
        if entry.get("matches_board") == board and "led_gpio" in entry
    ]
    if len(matches) == 1:
        return int(matches[0]["led_gpio"])
    return -1


def _resolve_build_id(
    git_id: "str | None", platform_ref: "str | None", git_dirty: bool = False
) -> str:
    """Pure build-ID resolution: git short-sha wins, else the platform_ref commit.

    Falls back to 'unknown' with a build-time warning so a firmware that cannot
    identify its own build is never produced silently.
    """
    if git_id:
        if git_dirty:
            print(
                f"femtokvm-config: WARNING: build id is {git_id}-dirty because "
                "the worktree differs from HEAD",
                file=sys.stderr,
            )
            return f"{git_id}-dirty"
        return git_id
    if platform_ref:
        return platform_ref.split(":", 1)[1] if ":" in platform_ref else platform_ref
    print(
        "femtokvm-config: WARNING: build id is 'unknown' (no git checkout and no "
        "platform_ref); the firmware will not identify its own build",
        file=sys.stderr,
    )
    return "unknown"


def build_id() -> str:
    """Resolve the build ID: platform `git rev-parse --short HEAD`, else the active
    project manifest's platform_ref, else 'unknown' (with a warning)."""
    git_id = None
    git_dirty = False
    try:
        result = subprocess.run(
            ["git", "rev-parse", "--short", "HEAD"],
            cwd=ROOT, capture_output=True, text=True, timeout=5,
        )
        if result.returncode == 0 and result.stdout.strip():
            git_id = result.stdout.strip()
            dirty = subprocess.run(
                ["git", "status", "--porcelain"],
                cwd=ROOT, capture_output=True, text=True, timeout=5,
            )
            git_dirty = dirty.returncode == 0 and bool(dirty.stdout.strip())
    except (OSError, subprocess.SubprocessError):
        git_id = None
    platform_ref = ACTIVE_PLATFORM_REF or os.environ.get("FEMTOK_PLATFORM_REF")
    return _resolve_build_id(git_id, platform_ref, git_dirty)


def cpp_defines(instance_id: str) -> list[str]:
    instance, selected = selected_packages(instance_id)
    catalog = load_catalog()
    defines = []
    for package in catalog.values():
        value = 1 if package["id"] in selected else 0
        defines.append(f"{package['symbol']}={value}")
    defines.append(
        f"FEMTOK_BUILD_MODE_DEV={1 if instance.get('build_mode') == 'dev' else 0}"
    )
    defines.append(
        f"FEMTOK_STATUS_LED_GPIO={status_led_gpio_default(instance['board'])}"
    )
    if instance.get("rescue_disk"):
        defines.append("FEMTOK_RESCUE_DISK=1")
    return sorted(defines)


def run_menuconfig(instance_id: str) -> None:
    kconfig = generate_kconfig(instance_id)
    config = instance_dir(instance_id) / "packages.config"
    env = os.environ.copy()
    env["KCONFIG_CONFIG"] = str(config)
    subprocess.run(
        [sys.executable, str(KCONFIG_DIR / "menuconfig.py"), str(kconfig)],
        check=True,
        env=env,
        cwd=ROOT,
    )


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "command",
        choices=[
            "init",
            "menuconfig",
            "generate-kconfig",
            "validate",
            "lock",
            "materialize",
            "defines",
        ],
    )
    parser.add_argument("--instance", required=True)
    parser.add_argument("--project")
    parser.add_argument("--template")
    parser.add_argument("--build-mode", choices=["release", "dev"], default="release")
    parser.add_argument("--board")
    parser.add_argument("--check-artifact", action="store_true")
    args = parser.parse_args()
    try:
        apply_project(args.project)
        if args.command == "init":
            if not args.template:
                raise ConfigError("--template is required for init")
            print(
                init_instance(
                    args.instance, args.template, args.build_mode, args.board
                )
            )
        elif args.command == "menuconfig":
            run_menuconfig(args.instance)
        elif args.command == "generate-kconfig":
            print(generate_kconfig(args.instance))
        elif args.command == "validate":
            print(
                json.dumps(
                    validate(args.instance, check_artifact=args.check_artifact),
                    indent=2,
                )
            )
        elif args.command == "lock":
            print(write_lock(args.instance))
        elif args.command == "materialize":
            print(materialize(args.instance))
        elif args.command == "defines":
            print(" ".join(f"-D{value}" for value in cpp_defines(args.instance)))
    except ConfigError as exc:
        print(f"femtokvm-config: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
