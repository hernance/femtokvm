"""Install and operate the existing Linux rescue helpers over an operator SSH alias."""
from pathlib import Path
import gzip
import io
import re
import tarfile
import subprocess

TOOLS = Path(__file__).resolve().parent
ARM = "/usr/local/sbin/femtokvm-console-arm"
BUILD = "/usr/local/bin/femtokvm-build-id"
HELPERS = [TOOLS / "femtokvm-console-arm", TOOLS / "femtokvm-build-id", TOOLS / "femtokvm-install-rescue"]


def archive():
    """One portable, reproducible kit for SSH, removable media and manual installs."""
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT) as tar:
        for path in HELPERS:
            payload = path.read_bytes()
            entry = tarfile.TarInfo(path.name)
            entry.mode = 0o755
            entry.size = len(payload)
            tar.addfile(entry, io.BytesIO(payload))
    return gzip.compress(buf.getvalue(), mtime=0)


def package(output):
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(archive())
    print(output.resolve())


def hostname(host):
    if not isinstance(host, str) or not re.fullmatch(r"(?:[\w.-]+@)?[a-zA-Z0-9][\w.-]*", host) or host.startswith("-"):
        raise ValueError("Specify --host [user@]hostname or an SSH alias")
    return host


def run(args, host, expected=None):
    host = hostname(host)
    op = args.operation
    if args.yes and op != "arm":
        raise ValueError("--yes only applies to arm")
    if op == "arm" and not args.interactive and not args.yes:
        raise ValueError("Use arm --yes only on a controlled LAN")
    if args.dry_run:
        print(f"Plan: {op} on {host} via SSH. No connection opened.")
        if op == "install":
            print(f"Install only {ARM} and {BUILD}. No ARM, service start or toolchain.")
        return

    def ssh(command, *, capture=False, sudo=False, payload=None):
        cmd = ["ssh"]
        if not args.interactive:
            cmd.extend(["-o", "BatchMode=yes"])
        if sudo:
            if args.interactive:
                cmd.append("-tt")
            # Proxmox often uses direct root SSH. Alpine commonly uses doas.
            option = "" if args.interactive else "-n "
            command = (f'if [ "$(id -u)" = 0 ]; then exec {command}; '
                       f'elif command -v sudo >/dev/null; then exec sudo {option}{command}; '
                       f'else exec doas {option}{command}; fi')
        return subprocess.run([*cmd, host, command], check=True, input=payload, text=payload is None,
                              stdout=subprocess.PIPE if capture else None).stdout

    if op == "install":
        tmp = ssh("mktemp -d /tmp/femtokvm.XXXXXXXXXX", capture=True).strip()
        if not re.fullmatch(r"/tmp/femtokvm\.[A-Za-z0-9]{10}", tmp):
            raise ValueError("Unexpected remote staging path")
        try:
            ssh(f"tar -xzf - -C {tmp}", payload=archive())
            ssh(f"sh {tmp}/femtokvm-install-rescue", sudo=True)
        finally:
            files = " ".join(f"{tmp}/{helper.name}" for helper in HELPERS)
            ssh(f"rm -f {files} && rmdir {tmp}")
        print("Installed. Plug the S3 into the Linux host and run verify. Installation does not arm rescue.")
    elif op == "verify":
        output = ssh(BUILD, capture=True).strip()
        ids = re.findall(r"^build=(\S+) board=", output, re.MULTILINE)
        if ids != [expected]:
            raise ValueError(f"Expected one board running {expected}, got {ids}")
        boards = re.findall(r"^build=\S+ board=(\S+)$", output, re.MULTILINE)
        if len(boards) != 1:
            raise ValueError("Expected one USB serial")
        print(output)
        ssh(f"{ARM} status", sudo=True)
        print("USB build ID and CDC detected. Test login separately.")
        return {"serial": boards[0], "build_id": expected}
    else:
        ssh(f"{ARM} {op}" + (" --yes" if args.yes else ""), sudo=True)
