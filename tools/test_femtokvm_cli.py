import json
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CLI = ROOT / "tools/femtokvm"


class OperatorTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve() / "operator project"
        self.env = dict(os.environ, FEMTOK_PROJECT=str(self.root), FEMTOK_WIFI_PASS="fake-pass-859")
        self.cli("network", "lab", "--ssid", "example")
        self.env.pop("FEMTOK_WIFI_PASS")
        self.private = self.root / "private"
        self.bindir = self.root / "bin"
        self.bindir.mkdir()
        self.env["PATH"] = str(self.bindir) + os.pathsep + self.env["PATH"]
        self.log = self.root / "commands"
        self.env["COMMAND_LOG"] = str(self.log)
        for cmd in ("ssh", "scp", "esptool", "pio"):
            self.fake(cmd, "exit 99")

    def fake(self, cmd, shell):
        path = self.bindir / cmd
        path.write_text('#!/bin/sh\nset -eu\necho "$0 $*" >> "$COMMAND_LOG"\n' + shell + "\n")
        path.chmod(0o755)

    def cli(self, *args, fail=False):
        result = subprocess.run([CLI, "--non-interactive", *args], cwd=self.root.parent,
                                env=self.env, capture_output=True, text=True, timeout=15)
        output = result.stdout + result.stderr
        self.assertEqual(result.returncode == 0, not fail, output)
        self.assertNotIn("Traceback", output)
        self.assertNotIn("fake-pass-859", output)
        return output

    def rescue(self):
        self.cli("new", "one", "--solution", "rescue", "--network", "lab", "--host", "box-a")

    def prepare(self, label):
        path = Path(self.cli("prepare", label).strip().splitlines()[-1])
        return json.loads((path / "config.json").read_text())

    def test_rescue_clone(self):
        self.rescue()
        self.cli("new", "two", "--from", "one", "--host", "box-b")
        for label, host in (("two", "box-b"), ("one", "box-a"), ("two", "box-b")):
            cfg = self.prepare(label)
            self.assertEqual(cfg["device_label"], label)
            self.assertEqual(cfg["wifi_pass"], "fake-pass-859")
            self.assertFalse(cfg["f1_enabled"])
            self.assertEqual(cfg["syslog_host"], "")
            self.assertIn(host, self.cli("rescue", label, "install", "--dry-run"))
            self.assertIn("capability.lan-rescue", self.cli("deploy", label, "--dry-run"))
        self.assertFalse(self.log.exists())
        for p in (self.root / "instances").rglob("*"):
            if p.is_file():
                self.assertNotIn("fake-pass-859", p.read_text())
        self.cli("new", "three", "--from", "one")
        self.assertIn("--host", self.cli("rescue", "three", "arm", "--yes", fail=True))

    def test_no_fallback_and_no_partial_instance(self):
        self.cli("new", "bad", "--solution", "rescue", "--network", "absent", fail=True)
        self.assertFalse((self.root / "instances/bad").exists())
        self.cli("new", "../out", "--solution", "blank", fail=True)
        self.rescue()
        self.cli("new", "one", "--solution", "blank", fail=True)
        self.cli("deploy", "one", "--flash", fail=True)
        self.cli("deploy", "one", "--port", "/dev/test", fail=True)
        (self.private / "networks/lab.json").unlink()
        self.cli("prepare", "one", fail=True)
        self.assertFalse(self.log.exists())

    def test_other_solutions(self):
        self.cli("new", "wake", "--solution", "wol", "--network", "lab", "--mac", "02:01:02:03:04:05")
        self.cli("new", "copy", "--from", "wake", fail=True)
        self.cli("new", "copy", "--from", "wake", "--mac", "02:01:02:03:04:05", fail=True)
        self.cli("new", "copy", "--from", "wake", "--mac", "02:01:02:03:04:06")
        self.assertEqual(self.prepare("copy")["enum_timeout_ms"], 0)
        self.cli("rescue", "copy", "install", "--host", "other", fail=True)
        self.cli("new", "monitor", "--solution", "observe", "--network", "lab", "--syslog", "sink")
        self.assertEqual(self.prepare("monitor")["syslog_host"], "sink")
        for label in ("vostro", "hid-wake"):
            self.cli("new", label, "--solution", label, "--enable-keys")
            self.assertTrue(self.prepare(label)["f1_enabled"])
            self.cli("new", label+"2", "--from", label)
            self.assertFalse(self.prepare(label+"2")["f1_enabled"])

    def test_standalone_install(self):
        self.env["FEMTOK_PROJECT"] = str(self.root / "absent")
        output = self.cli("install", "root@pve", "lab", "--dry-run")
        self.assertIn("root@pve", output)
        self.assertIn("lab", output)
        self.assertFalse(self.log.exists())
        self.fake("ssh", """case "$*" in
          *offline*) exit 255 ;;
          *mktemp*) echo /tmp/femtokvm.0123456789 ;;
          *tar*) cat >/dev/null ;;
        esac""")
        output = self.cli("install", "offline", "good", "good", fail=True)
        self.assertIn("failed on offline", output)
        self.assertEqual(self.log.read_text().count("good mktemp"), 1)
        self.assertIn("good tar -xzf", self.log.read_text())
        self.assertFalse((self.root / "absent").exists())

    def test_disk_and_package_have_matching_helpers(self):
        from tools.tests.read_disk import read_files
        dest = self.root / "kit.tar.gz"
        self.cli("package", "--output", dest)
        first = dest.read_bytes()
        self.cli("package", "--output", dest)
        self.assertEqual(first, dest.read_bytes())
        image = self.root / "usb.img"
        subprocess.run([sys.executable, ROOT / "tools/femtokvm_disk.py", image], check=True)
        files = dict(read_files(image.read_bytes()))
        names = {"arm": "femtokvm-console-arm", "buildid": "femtokvm-build-id",
                 "install": "femtokvm-install-rescue"}
        self.assertEqual(set(files), set(names) | {"rescate"})
        with tarfile.open(dest) as kit:
            self.assertCountEqual(kit.getnames(), names.values())
            for short, name in names.items():
                self.assertEqual(files[short], kit.extractfile(name).read())
                self.assertEqual(files[short], (ROOT / "tools" / name).read_bytes())

    def test_usb_kit_selection(self):
        self.rescue()
        self.cli("new", "copy", "--from", "one")
        for label in ("one", "copy"):
            self.assertIn("USB kit: FEMTO", self.cli("deploy", label, "--dry-run"))
        for label, options in (("cdc", ["--no-usb-kit"]), ("dev", ["--board", "esp32-s3-devkitc-1"])):
            self.cli("new", label, "--solution", "rescue", "--network", "lab", *options)
            self.assertNotIn("USB kit", self.cli("deploy", label, "--dry-run"))
        self.cli("new", "bad", "--solution", "blank", "--no-usb-kit", fail=True)

    def test_install_and_verify(self):
        self.rescue()
        self.fake("ssh", """case "$*" in
        *mktemp*) echo /tmp/femtokvm.0123456789 ;;
        *build-id) echo 'build=abcdef0 board=TEST' ;;
        esac""")
        self.fake("scp", "exit 0")
        self.cli("rescue", "one", "install")
        commands = self.log.read_text()
        self.assertIn("exec sudo -n sh /tmp/femtokvm.0123456789/femtokvm-install-rescue", commands)
        self.assertIn("exec doas -n sh /tmp/", commands)
        self.assertIn("box-a tar -xzf - -C /tmp/", commands)
        self.assertNotIn("console-arm arm", commands)
        self.assertNotIn("config.json", commands)
        self.assertNotIn("littlefs", commands)
        self.cli("rescue", "one", "arm", fail=True)
        self.cli("rescue", "one", "arm", "--yes")
        self.assertIn("console-arm arm --yes", self.log.read_text())
        path = self.private / "builds/one/release.json"
        path.parent.mkdir(parents=True)
        path.write_text('{"build_id":"wrong"}')
        self.cli("rescue", "one", "verify", fail=True)
        path.write_text('{"build_id":"abcdef0"}')
        self.cli("rescue", "one", "verify")

    def test_failed_copy_stops_before_install(self):
        self.rescue()
        self.fake("ssh", 'case "$*" in *mktemp*) echo /tmp/femtokvm.0123456789 ;; *tar*) exit 1 ;; esac')
        self.cli("rescue", "one", "install", fail=True)
        commands = self.log.read_text()
        self.assertNotIn("sudo", commands)
        self.assertIn("rmdir", commands)

    def test_pendrive_installs_only_two_executables_without_arming(self):
        # Exercise the actual shell flow without sudo, systemd or a Linux host.
        # Mock the two platform preconditions and capture all install calls.
        self.fake("sh", 'test "$1 $2" = "./femtokvm-console-arm check"')
        self.fake("install", "exit 0")
        script = ROOT / "tools/femtokvm-install-rescue"
        subprocess.run(["bash", "-c", """
            id() { echo 0; }
            source "$0"
        """, script], env=self.env, check=True, capture_output=True)
        lines = self.log.read_text().splitlines()
        self.assertIn("femtokvm-console-arm check", lines.pop(0))
        self.assertEqual(len(lines), 2)
        self.assertTrue(lines[0].endswith("/usr/local/sbin/femtokvm-console-arm"))
        self.assertTrue(lines[1].endswith("/usr/local/bin/femtokvm-build-id"))

    def release_fixture(self):
        # Simulate a clean checkout without changing the real Git tree.
        self.fake("git", 'case "$1" in rev-parse) echo abcdef0 ;; show) echo 1234567890 ;; esac')
        core = self.root / "pio-core"
        app = core / "packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
        app.parent.mkdir(parents=True)
        app.write_bytes(b"stub")
        self.env["TEST_CORE"] = str(core)
        self.env["PIO"] = str(self.bindir / "pio")
        self.fake("pio", """if [ "$1" = system ]; then
            echo "{\\"core_dir\\":{\\"value\\":\\"$TEST_CORE\\"}}"
            exit 0
        fi
        d="$PLATFORMIO_BUILD_DIR/esp32-s3-zero"
        mkdir -p "$d"
        case "$*" in
          *buildfs*) dd if=/dev/zero of="$d/littlefs.bin" bs=4096 count=224 2>/dev/null ;;
          *) for n in bootloader partitions firmware; do echo "$n" > "$d/$n.bin"; done ;;
        esac""")
        self.cli("release", "one")
        self.log.unlink(missing_ok=True)
        return next((self.root / "releases").iterdir())

    def test_release_reuse_and_ota(self):
        self.rescue()
        image = self.release_fixture()
        self.assertIn("LAN_RESCUE", self.cli("images"))
        self.assertIn("USB_KIT", self.cli("images"))
        self.cli("new", "plain", "--solution", "rescue", "--network", "lab", "--no-usb-kit")
        self.cli("deploy", "plain", "--image", image, fail=True)
        self.assertEqual({p.name for p in image.iterdir()}, {
            "firmware.bin", "partitions.bin", "bootloader.bin", "boot_app0.bin", "release.json"})
        self.cli("new", "off", "--solution", "blank")
        self.cli("deploy", "off", "--image", image, fail=True)
        key = self.private / "keys/two.key"
        key.parent.mkdir()
        key.write_text("mock-key-1234567890")
        self.cli("new", "two", "--from", "one", "--ota-url", "http://example.test/two/manifest.json")
        self.cli("deploy", "two", "--image", image)
        out = self.private / "builds/two"
        self.assertTrue((out / "linux/femtokvm-install-rescue").exists())
        self.assertFalse((out / "linux/config.json").exists())
        self.assertIn("buildfs", self.log.read_text())
        self.env["ESPTOOL"] = "esptool"
        self.fake("esptool", "exit 0")
        port = self.root / "fake-serial"
        port.touch()
        self.cli("deploy", "two", "--image", image, "--flash", "--port", port)
        writes = [line for line in self.log.read_text().splitlines() if "write_flash" in line]
        self.assertEqual(len(writes), 1)
        self.assertIn("--before no_reset", writes[0])
        self.assertIn("0x310000 " + str(out / "littlefs.bin"), writes[0])
        self.assertIn(str(out / "boot_app0.bin"), writes[0])
        cmd = ("ota", "two", "--image", image, "--seq", "7", "--current")
        self.cli(*cmd, "99.0.0", fail=True)
        self.cli(*cmd, "0.0.1")
        self.cli(*cmd, "0.0.1", fail=True)
        signed = json.loads((self.private / "ota/two/7/manifest.json").read_text())
        self.assertEqual(signed["seq"], 7)
        self.assertEqual(signed["build_id"], "abcdef0")
        (image / "firmware.bin").write_bytes(b"bad")
        self.cli("deploy", "one", "--image", image, fail=True)

    def test_fresh_catalog_and_doctor(self):
        self.rescue()
        source = self.release_fixture()
        fresh = self.root / "another"
        self.env["FEMTOK_PROJECT"] = str(fresh)
        self.assertIn("init", self.cli("list"))
        report = json.loads(self.cli("doctor", "--json"))
        self.assertEqual(report["state"], "absent")
        self.assertNotIn(source.name, report["releases"])
        self.assertEqual(json.loads(self.cli("images", "--json", "--build-id", "abcdef0")), [])
        self.assertFalse(fresh.exists())
        self.cli("init")
        self.cli("init")
        for _ in range(2):
            self.cli("import-image", source)
        self.assertEqual(len(json.loads(self.cli("images", "--json", "--build-id", "abcdef0"))), 1)
        dest = fresh / "releases" / source.name
        (dest / "firmware.bin").write_bytes(b"corrupt")
        self.assertIn("corrupt", self.cli("doctor", "--json", fail=True))
        self.cli("import-image", source, fail=True)

    def test_restore_prerequisites(self):
        self.rescue()
        release_id = self.release_fixture().name
        self.assertIn(release_id, self.cli("restore", "one", "--dry-run"))
        self.cli("restore", "one", "--release", "other", "--dry-run", fail=True)
        self.assertFalse(self.log.exists())
        self.assertFalse((self.private / "builds").exists())
        (self.private / "networks/lab.json").unlink()
        report = json.loads(self.cli("doctor", "--json", fail=True))
        self.assertIn("lab.json", report["errors"][0])
        self.cli("restore", "one", "--dry-run", fail=True)

    def test_loan_history_and_serial_swap(self):
        self.rescue()
        release_id = self.release_fixture().name
        path = self.private / "builds/one/release.json"
        path.parent.mkdir(parents=True)
        path.write_text('{"build_id":"abcdef0"}')
        self.fake("ssh", """case "$*" in
          *build-id) echo "build=abcdef0 board=$SERIAL" ;;
        esac""")
        for key in ("a", "b"):
            self.cli("register", key, "--instance", "one", "--ssh", "ops@box-" + key)
        self.assertIn(release_id, self.cli("restore", "a", "--dry-run"))
        self.assertFalse(self.log.exists())
        for key in ("a", "b", "a"):
            self.cli("assign", key, "S3-1")
            self.cli("assign", "b", "S3-1", fail=True)
            self.cli("assign", key, "S3-2", fail=True)
            self.env["SERIAL"] = "S3-2"
            self.assertIn("Unexpected board", self.cli("rescue", "one", "verify", "--host", key, fail=True))
            self.env["SERIAL"] = "S3-1"
            self.cli("rescue", "one", "verify", "--host", key)
            self.cli("return", key, "S3-1", fail=True)
            self.cli("return", key, "S3-1", "--disarmed", "--login", "pass")
            self.cli("return", key, "S3-1", "--disarmed", fail=True)
        self.assertIn("ops@box-b", self.log.read_text())
        self.log.unlink()
        self.cli("assign", "b", "S3-2", "--dedicated")
        boards = json.loads(self.cli("boards", "--json"))["boards"]
        self.assertEqual(boards["S3-1"]["state"], "free")
        self.assertEqual(boards["S3-2"]["state"], "dedicated")
        host = json.loads(self.cli("status", "a", "--json"))["status"]
        self.assertIsNone(host["assigned_board"])
        self.assertEqual(host["last_verified"]["serial"], "S3-1")
        self.assertEqual(host["last_return"]["network"], "unknown")
        self.assertFalse(self.log.exists())

    def test_partial_install_refresh_and_offline_history(self):
        self.fake("ssh", """case "$*" in
          *offline*) exit 255 ;;
          *mktemp*) echo /tmp/femtokvm.0123456789 ;;
          *tar*) cat >/dev/null ;;
          *sha256sum*) echo "$DIGESTS" ;;
        esac""")
        self.cli("install", "root@pve", "offline", fail=True)
        data = json.loads(self.cli("inventory", "--json"))
        kit = data["checkout_kit"]
        hosts = data["inventory"]
        self.assertIsNone(hosts["offline"]["installed"])
        self.assertFalse(hosts["offline"]["last_install"]["success"])
        self.assertEqual(hosts["pve"]["installed"]["kit"], kit)
        self.assertIsNone(hosts["pve"]["observed"])
        self.env["DIGESTS"] = (kit["femtokvm-console-arm"] + "  /usr/local/sbin/femtokvm-console-arm\n"
                               + kit["femtokvm-build-id"] + "  /usr/local/bin/femtokvm-build-id")
        cmd = ("status", "pve", "--json", "--refresh")
        checked = json.loads(self.cli(*cmd))["status"]
        self.assertEqual(checked["observed_vs_checkout"], "match")
        self.fake("ssh", "exit 255")
        failed = json.loads(self.cli(*cmd, fail=True))["status"]
        self.assertEqual(failed["observed"], checked["observed"])
        self.assertFalse(failed["last_refresh"]["success"])
        self.assertEqual(failed, json.loads(self.cli(*cmd[:-1]))["status"])

    def test_portable_project(self):
        self.rescue()
        release_id = self.release_fixture().name
        self.cli("register", "bench", "--instance", "one")
        self.cli("assign", "bench", "UNIT")
        self.prepare("one")
        target = self.root.parent / "portable"
        self.cli("backup", target)
        self.cli("backup", target, fail=True)
        self.assertEqual([p.name for p in (target / "private").iterdir()], [".gitignore"])
        self.assertFalse(any(b"fake-pass-859" in p.read_bytes() for p in target.rglob("*") if p.is_file()))
        self.env["FEMTOK_PROJECT"] = str(target)
        self.assertIn("lab.json", self.cli("restore", "bench", "--dry-run", fail=True))
        self.env["FEMTOK_WIFI_PASS"] = "another-example"
        self.cli("network", "lab", "--ssid", "another-lab")
        self.assertIn(release_id, self.cli("restore", "bench", "--dry-run"))
        report = json.loads(self.cli("doctor", "--json"))
        self.assertEqual((report["hosts"], report["boards"]), (1, 1))
        (target / "kits/femtokvm-rescue.tar.gz").write_bytes(b"bad")
        self.assertIn("checksum", self.cli("doctor", fail=True))

    def test_export_without_catalog(self):
        # Exercise the CLI in a minimal source export with no catalog/ at all.
        import shutil
        export = self.root.parent / "source"
        shutil.copytree(ROOT / "tools", export / "tools", ignore=shutil.ignore_patterns("__pycache__"))
        shutil.copytree(ROOT / "knowledge/boards", export / "knowledge/boards")
        self.env["FEMTOK_PROJECT"] = str(self.root.parent / "no operator")
        for command in ("images", "doctor"):
            result = subprocess.run([export / "tools/femtokvm", command, "--json"],
                                    env=self.env, check=True, text=True, capture_output=True)
            data = json.loads(result.stdout)
            self.assertEqual(data if command == "images" else data["releases"], [])
