"""Operator-only, append-only facts. Reading this ledger never opens an SSH session."""
from datetime import datetime, timezone
import fcntl
import json
import re
import subprocess
import uuid

import femtokvm_catalog as catalog
import femtokvm_config as config
import femtokvm_device as device
import femtokvm_linux as linux


def serial(value):
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9:._-]{0,63}", value):
        raise ValueError("Use the serial printed by femtokvm-build-id")
    return value.upper()


def host_id(value):
    return linux.hostname(value).split("@")[-1].lower()


def apply(hosts, boards, event):
    label = event["host"]
    if event.get("schema") != "femtokvm.receipt/v1" or host_id(label) != label:
        raise ValueError("Invalid host receipt")
    host = hosts.setdefault(label, dict(host=label, ssh=label, instance=None, assigned_board=None,
                                        installed=None, observed=None, last_verified=None))
    action = event["action"]
    if event.get("success") and event.get("instance") and not host["instance"]:
        host["instance"] = event["instance"]
    if action == "register":
        host.update(instance=event["instance"], ssh=event["ssh"])
    elif action == "install":
        host["last_install"] = event
        if event["success"]:
            host["installed"] = event
    elif action == "refresh":
        host["last_refresh"] = event
        if event["success"]:
            host["observed"] = event
    elif action == "verify" and not event["success"]:
        host["last_check"] = event
    elif action in ("assign", "return", "verify"):
        unit = serial(event["serial"])
        board = boards.setdefault(unit, dict(serial=unit, assigned_to=None, state="observed",
                                              last_verified=None))
        if action == "return":
            if board.get("loan") != event["loan"] or board["assigned_to"] != label:
                raise ValueError(f"Unmatched return for {unit}")
            host.update(assigned_board=None, last_return=event)
            board.update(assigned_to=None, state="free", loan=None, last_return=event)
        elif action == "assign":
            if board["assigned_to"] or host["assigned_board"]:
                raise ValueError(f"Assignment conflict for {label} / {unit}")
            host["assigned_board"] = unit
            board.update(assigned_to=label, state=event["role"], loan=event["id"])
        else:
            if (host["assigned_board"] not in (None, unit)
                    or board["assigned_to"] not in (None, label)):
                raise ValueError(f"Unexpected board {unit} for {label}. Check assignments")
            host.update(last_verified=event, last_check=event)
            board["last_verified"] = event
    else:
        raise ValueError(f"Unknown receipt type {action}")


def view(root):
    hosts, boards = {}, {}
    for path in sorted((root / "receipts").glob("*.json")):
        apply(hosts, boards, device.read(path))
    return hosts, boards


def record(root, label, action, **details):
    receipts = root / "receipts"
    receipts.mkdir(exist_ok=True)
    private = root / "private"
    private.mkdir(mode=0o700, exist_ok=True)
    if not (private / ".gitignore").exists():
        (private / ".gitignore").write_text("*\n")
    with (private / "inventory.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        hosts, boards = view(root)
        if action == "return":
            details["loan"] = boards.get(details["serial"], {}).get("loan")
        now = datetime.now(timezone.utc)
        uid = now.strftime("%Y%m%dT%H%M%S%fZ-") + uuid.uuid4().hex
        event = dict(schema="femtokvm.receipt/v1", id=uid, at=now.isoformat(),
                     host=label, action=action, **details)
        apply(hosts, boards, event)
        tmp = receipts / (uid + ".tmp")
        tmp.write_text(json.dumps(event, indent=2) + "\n")
        tmp.rename(tmp.with_suffix(".json"))


def target(root, host):
    label = host_id(host)
    hosts, _ = view(root)
    if label in hosts:
        ssh = hosts[label]["ssh"]
        return label, host if "@" in host else ssh
    aliases = [key for key, row in hosts.items() if host_id(row["ssh"]) == label]
    if len(aliases) > 1:
        raise ValueError("Ambiguous SSH alias. Use the registered host ID")
    return (aliases[0] if aliases else label), host


def operate(root, args, host, expected=None):
    """Preserve standalone installation without creating an implicit project."""
    if not (root / "femtokvm-project.json").exists():
        return linux.run(args, host, expected)
    label, ssh = target(root, host)
    if args.dry_run or args.operation not in ("install", "verify"):
        return linux.run(args, ssh, expected)
    facts = {"instance": getattr(args, "id", None)}
    if args.operation == "install":
        facts["kit"] = catalog.kit()
    try:
        result = linux.run(args, ssh, expected)
        record(root, label, args.operation, success=True, **facts, **(result or {}))
    except (ValueError, subprocess.CalledProcessError, OSError):
        record(root, label, args.operation, success=False, **facts)
        raise


def refresh(root, label, ssh):
    files = [linux.ARM, linux.BUILD]
    try:
        output = subprocess.check_output(
            ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=8", ssh,
             "sha256sum " + " ".join(files)], text=True, timeout=20)
        observed = {}
        for path in files:
            matches = re.findall(r"^([0-9a-f]{64})\s+" + re.escape(path) + "$", output, re.M)
            if len(matches) != 1:
                raise ValueError("Missing helper digest")
            observed[path.split("/")[-1]] = matches[0]
    except (OSError, ValueError, subprocess.SubprocessError):
        record(root, label, "refresh", success=False)
        return False
    record(root, label, "refresh", success=True, files=observed)
    return True


def add_commands(commands):
    register = commands.add_parser("register", help="associate a Linux host with a rescue instance")
    register.add_argument("host")
    register.add_argument("--instance", required=True)
    register.add_argument("--ssh", help="SSH alias or user@alias")
    for name in ("assign", "return"):
        cmd = commands.add_parser(name, help="record a local board " + name + " event")
        cmd.add_argument("host")
        cmd.add_argument("serial")
        if name == "assign":
            cmd.add_argument("--dedicated", action="store_true")
        else:
            cmd.add_argument("--disarmed", action="store_true", required=True,
                             help="confirm console is closed and board disconnected")
            cmd.add_argument("--login", choices=("pass", "fail", "unknown"), default="unknown")
            cmd.add_argument("--network", choices=("pass", "fail", "unknown"), default="unknown")
    for name in ("inventory", "boards", "status"):
        cmd = commands.add_parser(name, help="read local " + name)
        cmd.add_argument("--json", action="store_true")
        if name == "status":
            cmd.add_argument("host")
            cmd.add_argument("--refresh", action="store_true", help="check installed files via SSH")


def run(root, args):
    hosts, boards = view(root)
    action = args.action
    label = host_id(args.host) if hasattr(args, "host") else None
    if action == "register":
        instance = device.name(args.instance)
        if "capability.lan-rescue" not in config.validate(instance)["selected"]:
            raise ValueError("Choose a rescue instance")
        config.device_config(instance)
        ssh = linux.hostname(args.ssh or args.host)
        if any(key != label and ({key, host_id(row["ssh"])} & {label, host_id(ssh)})
               for key, row in hosts.items()):
            raise ValueError("Host or SSH alias already registered")
        record(root, label, "register", instance=instance, ssh=ssh)
        print(label, "registered for", instance)
        return
    if label and label not in hosts:
        raise ValueError(f"Unknown host {label}. Use register first")
    if action in ("assign", "return"):
        details = (dict(role="dedicated" if args.dedicated else "loaned") if action == "assign"
                   else dict(disarmed=args.disarmed, login=args.login, network=args.network))
        record(root, label, action, serial=serial(args.serial), **details)
        print("Recorded", action, label, args.serial, "locally")
        return
    success = True
    if action == "status" and args.refresh:
        success = refresh(root, label, hosts[label]["ssh"])
        hosts, boards = view(root)
    kit = catalog.kit()
    for host in hosts.values():
        observed = host["observed"]
        host["observed_vs_checkout"] = "unknown"
        if observed:
            equal = all(kit[name] == digest for name, digest in observed["files"].items())
            host["observed_vs_checkout"] = "match" if equal else "different"
    data = boards if action == "boards" else hosts[label] if label else hosts
    if args.json:
        print(json.dumps({"project": str(root), action: data, "checkout_kit": kit}, indent=2))
    else:
        print("Project", root)
        if action == "boards":
            for key, board in boards.items():
                print(key, board["state"], board["assigned_to"] or "-",
                      "last USB", (board["last_verified"] or {}).get("build_id", "unknown"))
        else:
            for key in ([label] if label else hosts):
                row = hosts[key]
                print(key, "instance", row["instance"] or "-", "assigned", row["assigned_board"] or "-",
                      "last observed vs checkout", row["observed_vs_checkout"])
                for fact in ("last_install", "installed", "last_refresh", "observed",
                             "last_check", "last_verified", "last_return"):
                    if row.get(fact):
                        event = row[fact]
                        print(" ", fact, event["at"], {k: v for k, v in event.items()
                              if k not in ("schema", "at", "id", "host", "action", "loan")})
    if not success:
        raise SystemExit(1)
