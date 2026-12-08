import os
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools" / "femtokvm-build-id"


class FemtoKvmBuildIdTests(unittest.TestCase):
    def run_tool(self, sysfs: Path) -> subprocess.CompletedProcess:
        env = os.environ.copy()
        env["FEMTOKVM_SYSFS_ROOT"] = str(sysfs)
        return subprocess.run(
            [str(TOOL)],
            capture_output=True,
            text=True,
            env=env,
        )

    @staticmethod
    def add_device(root: Path, name: str, product: str, serial: str = "ABC123"):
        device = root / name
        device.mkdir()
        (device / "idVendor").write_text("303a\n", encoding="utf-8")
        (device / "product").write_text(product + "\n", encoding="utf-8")
        (device / "serial").write_text(serial + "\n", encoding="utf-8")

    def test_reads_femtokvm_application_descriptor(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self.add_device(root, "1-1", "FemtoKVM abc1234", "00005E005301")
            result = self.run_tool(root)
            self.assertEqual(result.returncode, 0)
            self.assertEqual(
                result.stdout.strip(),
                "build=abc1234 board=00005E005301",
            )

    def test_rejects_rom_descriptor_with_cold_boot_hint(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self.add_device(root, "1-1", "USB JTAG/serial debug unit")
            result = self.run_tool(root)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("cold-power-cycle", result.stderr)
            self.assertNotIn("build=", result.stdout)

    def test_ignores_non_espressif_devices(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            device = root / "1-1"
            device.mkdir()
            (device / "idVendor").write_text("1234\n", encoding="utf-8")
            result = self.run_tool(root)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("no FemtoKVM S3 device found", result.stderr)


if __name__ == "__main__":
    unittest.main()
