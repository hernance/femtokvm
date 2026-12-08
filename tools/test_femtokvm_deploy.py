import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DEPLOY = ROOT / "tools" / "femtokvm-deploy"


class DeployTests(unittest.TestCase):
    def setUp(self):
        self.temp_dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp_dir.cleanup)
        self.base = Path(self.temp_dir.name)
        self.source = self.base / "source"
        self.install = self.base / "install"
        instance = self.source / "instances" / "test-release"
        instance.mkdir(parents=True)
        (self.source / "firmware").mkdir()
        (instance / "instance.json").write_text(
            json.dumps({"board": "esp32-s3-zero"}) + "\n"
        )
        (instance / "packages.config").write_text("CONFIG_TEST=y\n")
        (instance / "recipes.lock").write_text(
            json.dumps({"schema": "test", "recipes": []}) + "\n"
        )
        (self.source / "Makefile").write_text(
            "build-instance:\n"
            "\tmkdir -p firmware/.pio/build/esp32-s3-zero\n"
            "\tprintf boot > firmware/.pio/build/esp32-s3-zero/bootloader.bin\n"
            "\tprintf part > firmware/.pio/build/esp32-s3-zero/partitions.bin\n"
            "\tprintf app > firmware/.pio/build/esp32-s3-zero/firmware.bin\n"
        )
        self.pio = self.base / "pio"
        core_dir = self.base / "pio-core"
        boot_app = (
            core_dir
            / "packages"
            / "framework-arduinoespressif32"
            / "tools"
            / "partitions"
            / "boot_app0.bin"
        )
        boot_app.parent.mkdir(parents=True)
        boot_app.write_text("ota")
        self.pio.write_text(
            "#!/usr/bin/env bash\n"
            "if [[ $1 == --version ]]; then echo 'PlatformIO Core, version test'; exit 0; fi\n"
            "if [[ $1 == pkg && $2 == list ]]; then echo 'framework-test @ 1.2.3'; exit 0; fi\n"
            f"if [[ $1 == system ]]; then echo '{{\"core_dir\":{{\"value\":\"{core_dir!s}\"}}}}'; exit 0; fi\n"
            "if [[ $1 == run ]]; then\n"
            "  mkdir -p .pio/build/esp32-s3-zero\n"
            "  if [[ ${FEMTOKVM_TEST_SKIP_LITTLEFS:-0} != 1 ]]; then\n"
            "    printf fs > .pio/build/esp32-s3-zero/littlefs.bin\n"
            "  fi\n"
            "  exit 0\n"
            "fi\n"
            "exit 2\n"
        )
        self.pio.chmod(0o755)
        # Create a fake rescue tool for tests
        self.rescue = self.base / "femtokvm-console-arm"
        self.rescue.write_text("#!/bin/sh\n")
        self.rescue.chmod(0o755)
        subprocess.run(["git", "init", "-q"], cwd=self.source, check=True)
        subprocess.run(
            ["git", "config", "user.email", "test@example.invalid"],
            cwd=self.source,
            check=True,
        )
        subprocess.run(
            ["git", "config", "user.name", "Test"],
            cwd=self.source,
            check=True,
        )
        subprocess.run(["git", "add", "."], cwd=self.source, check=True)
        subprocess.run(["git", "commit", "-qm", "fixture"], cwd=self.source, check=True)

    def deploy(self, board_serial=None, extra_env=None):
        env = os.environ.copy()
        env["FEMTOKVM_PIO"] = str(self.pio)
        env["FEMTOKVM_RESCUE_TOOL"] = str(self.rescue)
        if extra_env:
            env.update(extra_env)
        command = [
            str(DEPLOY),
            "--source",
            str(self.source),
            "--instance",
            "test-release",
            "--root",
            str(self.install),
        ]
        if board_serial:
            command.extend(["--board-serial", board_serial])
        return subprocess.run(
            command,
            env=env,
            text=True,
            capture_output=True,
        )

    def test_refuses_dirty_source(self):
        (self.source / "dirty.txt").write_text("dirty\n")
        result = self.deploy()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("source worktree is dirty", result.stderr)

    def test_records_release_evidence(self):
        result = self.deploy(board_serial="TESTSERIAL")
        self.assertEqual(result.returncode, 0, result.stderr)
        current = (self.install / "releases" / "current").resolve()
        evidence = json.loads((current / "deployment.json").read_text())
        self.assertEqual(evidence["schema"], "femtokvm.deployment/v2")
        self.assertEqual(evidence["instance"], "test-release")
        self.assertEqual(evidence["board"], "esp32-s3-zero")
        self.assertEqual(evidence["board_serial"], "TESTSERIAL")
        self.assertEqual(
            set(evidence["artifacts"]),
            {
                "bootloader.bin",
                "partitions.bin",
                "boot_app0.bin",
                "firmware.bin",
                "littlefs.bin",
            },
        )
        source_commit = subprocess.run(
            ["git", "rev-parse", "HEAD"],
            cwd=self.source,
            text=True,
            capture_output=True,
            check=True,
        ).stdout.strip()
        build_id = subprocess.run(
            ["git", "rev-parse", "--short", source_commit],
            cwd=self.source,
            text=True,
            capture_output=True,
            check=True,
        ).stdout.strip()
        self.assertEqual(evidence["source_ref"], f"git:{source_commit}")
        self.assertEqual(evidence["build_id"], build_id)
        self.assertEqual(
            evidence["toolchain"]["platformio"], "PlatformIO Core, version test"
        )
        self.assertIn("framework-test @ 1.2.3", evidence["toolchain"]["packages"])

    def test_missing_artifact_does_not_publish_current(self):
        previous = self.install / "releases" / "previous"
        previous.mkdir(parents=True)
        (self.install / "releases" / "current").symlink_to(previous)

        result = self.deploy(extra_env={"FEMTOKVM_TEST_SKIP_LITTLEFS": "1"})

        self.assertNotEqual(result.returncode, 0)
        self.assertIn("missing release artifact", result.stderr)
        self.assertEqual(
            (self.install / "releases" / "current").resolve(), previous.resolve()
        )

    def test_refuses_deploy_when_bootstrap_missing(self):
        """Gate must block deploy if femtokvm-console-arm is not installed."""
        result = self.deploy(extra_env={"FEMTOKVM_RESCUE_TOOL": "/nonexistent/femtokvm-console-arm"})
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("bootstrap not run", result.stderr)

    def test_allows_deploy_when_bootstrap_present(self):
        """Gate must pass when the rescue tool exists and is executable."""
        rescue = self.base / "femtokvm-console-arm"
        rescue.write_text("#!/bin/sh\n")
        rescue.chmod(0o755)
        result = self.deploy(board_serial="TESTSERIAL",
                             extra_env={"FEMTOKVM_RESCUE_TOOL": str(rescue)})
        self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == "__main__":
    unittest.main()
