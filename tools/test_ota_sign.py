import subprocess
import json
import tempfile
import os
import unittest

TOOL = "tools/ota_sign.py"
KEY = "a" * 16  # 16-byte minimum key


class TestOtaSign(unittest.TestCase):
    def test_valid_produces_manifest(self):
        r = self._sign_file()
        self.assertEqual(r.returncode, 0, f"Expected success, got: {r.stderr}")
        m = json.loads(r.stdout)
        self.assertEqual(m["build_id"], "abc1234", f"build_id wrong: {m.get('build_id')}")
        self.assertEqual(m["seq"], 1)
        self.assertEqual(m["version"], "0.1.0")

    def test_unknown_build_id_rejected(self):
        r = self._sign_file(build_id="unknown")
        self.assertNotEqual(r.returncode, 0, "Expected failure for 'unknown' build-id")
        self.assertIn("unknown", r.stderr.lower(), f"Expected 'unknown' in error: {r.stderr}")

    def test_unknown_case_insensitive(self):
        r = self._sign_file(build_id="UNKNOWN")
        self.assertNotEqual(r.returncode, 0, "Expected failure for 'UNKNOWN' build-id (case insensitive)")

    def test_short_key_rejected(self):
        r = self._sign_file(key="short")
        self.assertNotEqual(r.returncode, 0, "Expected failure for short key")

    def test_build_id_not_in_hmac_canonical(self):
        """build_id must be audit metadata only — not part of the HMAC-protected fields."""
        # Two manifests identical except build_id — their sigs must be equal
        # (same canonical string → same HMAC).
        fname = self._write_bin()
        try:
            r1 = subprocess.run(
                ["python3", TOOL, "--bin", fname, "--version", "0.1.0",
                 "--seq", "1", "--build-id", "aaa1111",
                 "--url", "http://x/f.bin", "--key", KEY],
                capture_output=True, text=True
            )
            r2 = subprocess.run(
                ["python3", TOOL, "--bin", fname, "--version", "0.1.0",
                 "--seq", "1", "--build-id", "bbb2222",
                 "--url", "http://x/f.bin", "--key", KEY],
                capture_output=True, text=True
            )
            m1 = json.loads(r1.stdout)
            m2 = json.loads(r2.stdout)
            self.assertEqual(m1["sig"], m2["sig"], (
                f"sig should be identical when only build_id differs; "
                f"got {m1['sig']} vs {m2['sig']}"
            ))
            self.assertNotEqual(m1["build_id"], m2["build_id"], "build_id should differ")
        finally:
            os.unlink(fname)

    # --- helpers ---

    @staticmethod
    def _write_bin(bin_data=b"FAKE"):
        with tempfile.NamedTemporaryFile(delete=False, suffix=".bin") as f:
            f.write(bin_data)
            return f.name

    def _sign_file(self, build_id="abc1234", key=KEY):
        fname = self._write_bin()
        try:
            return subprocess.run(
                ["python3", TOOL,
                 "--bin", fname,
                 "--version", "0.1.0",
                 "--seq", "1",
                 "--build-id", build_id,
                 "--url", "http://x/f.bin",
                 "--key", key],
                capture_output=True, text=True
            )
        finally:
            os.unlink(fname)


if __name__ == "__main__":
    unittest.main()
