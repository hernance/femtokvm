import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools" / "femtokvm-target-install"


class TargetInstallPathTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.base = Path(self.tmp.name)

    def _make_bootstrap_dir(self):
        """Simulate what bootstrap-target does: copy tools to a temp dir."""
        bdir = self.base / "femtokvm-bootstrap"
        bdir.mkdir()
        shutil.copy(SCRIPT, bdir / "femtokvm-target-install")
        (bdir / "femtokvm-console-arm").write_text("#!/bin/sh\necho arm\n")
        (bdir / "femtokvm-console-arm").chmod(0o755)
        (bdir / "femtokvm-deploy").write_text("#!/bin/sh\necho deploy\n")
        (bdir / "femtokvm-deploy").chmod(0o755)
        return bdir

    @unittest.skipUnless(os.environ.get("FEMTOKVM_SUDO_TESTS"), "set FEMTOKVM_SUDO_TESTS=1 to run sudo integration tests")
    def test_finds_binaries_relative_to_script_not_cwd(self):
        """Script must resolve tool paths relative to itself, not cwd."""
        bdir = self._make_bootstrap_dir()
        sbin = self.base / "sbin"
        sbin.mkdir()
        lbin = self.base / "bin"
        lbin.mkdir()

        # Run from a completely different cwd — the old code would fail here
        result = subprocess.run(
            ["sudo", "-n", str(bdir / "femtokvm-target-install"),
             "--operator", os.environ.get("USER", "nobody"),
             "--sbin", str(sbin),   # see Task 1 step 3 for these flags
             "--bin", str(lbin),
             "--no-user", "--no-venv"],
            cwd="/tmp",  # NOT the bootstrap dir
            capture_output=True,
            text=True,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue((sbin / "femtokvm-console-arm").exists(),
                        "femtokvm-console-arm not installed")
        self.assertTrue((lbin / "femtokvm-deploy").exists(),
                        "femtokvm-deploy not installed")

    def test_script_uses_script_dir_variable(self):
        """Code inspection: verify SCRIPT_DIR is set and used correctly."""
        content = SCRIPT.read_text()
        # Verify SCRIPT_DIR is defined
        self.assertIn('readonly SCRIPT_DIR', content,
                      "SCRIPT_DIR variable not defined in script")
        # Verify it uses dirname "$0" pattern
        self.assertIn('dirname "$0"', content,
                      "Script does not use dirname to resolve SCRIPT_DIR")
        # Verify SCRIPT_DIR is used for tool resolution (not relative paths)
        self.assertIn('${SCRIPT_DIR}/femtokvm-console-arm', content,
                      "femtokvm-console-arm not resolved via SCRIPT_DIR")
        self.assertIn('${SCRIPT_DIR}/femtokvm-deploy', content,
                      "femtokvm-deploy not resolved via SCRIPT_DIR")
        # Verify old relative paths are gone
        self.assertNotIn('tools/femtokvm-console-arm', content,
                         "Old relative path 'tools/femtokvm-console-arm' still present")
        self.assertNotIn('tools/femtokvm-deploy', content,
                         "Old relative path 'tools/femtokvm-deploy' still present")


if __name__ == "__main__":
    unittest.main()
