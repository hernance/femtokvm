import importlib.util
import json
import os
import subprocess
import tempfile
import unittest

TOOL = "tools/femtokvm-report-diff"

# The tool is an extensionless executable; load it as a module for unit-level tests.
_spec = importlib.util.spec_from_loader(
    "femtokvm_report_diff",
    importlib.machinery.SourceFileLoader("femtokvm_report_diff", TOOL),
)
rd = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(rd)


def make_report(**overrides):
    """A minimal but realistic run report matching schema femtokvm.run-report/0.2."""
    report = {
        "schema": "femtokvm.run-report/0.2",
        "device_label": "vostro-bench",
        "fw_version": "abc1234",
        "mode": "discovery",
        "bios_version": "1.14.0",
        "reset_reason": "POWERON",
        "f1_enabled": True,
        "device_boot_id": 10,
        "device_uptime_at_enum_ms": 500,
        "run_id": 1,
        "events": [
            [0, "ENUM"],
            [0, "RADIO_QUIESCE"],
            [1200, "KEY_F1"],
            [1400, "KEY_F1"],
            [1600, "KEY_F1"],
            [3000, "WINDOW_END"],
            [4000, "SETTLE_END"],
        ],
        "led_final": {"numlock": False, "capslock": False, "scrolllock": False},
        "wifi": {"rssi_dbm": -55, "disconnects": 0},
        "boot_succeeded": None,
    }
    report.update(overrides)
    return report


class TestMetrics(unittest.TestCase):
    def test_first_event_milestones(self):
        m = rd.extract_metrics(make_report())
        self.assertEqual(m["enum"], 0)
        self.assertEqual(m["radio_quiesce"], 0)
        self.assertEqual(m["first_key_f1"], 1200)
        self.assertEqual(m["window_end"], 3000)
        self.assertEqual(m["settle_end"], 4000)

    def test_counts(self):
        m = rd.extract_metrics(make_report())
        self.assertEqual(m["f1_press_count"], 3)
        self.assertEqual(m["event_count"], 7)
        self.assertEqual(m["led_change_count"], 0)

    def test_derived_enum_to_first_inject(self):
        m = rd.extract_metrics(make_report())
        self.assertEqual(m["enum_to_first_inject_ms"], 1200)
        self.assertEqual(m["inject_window_ms"], 3000 - 1200)

    def test_missing_milestones_are_none(self):
        # A NO_ENUM report has no F1/window events.
        r = make_report(events=[[0, "NO_ENUM"]], f1_enabled=False)
        m = rd.extract_metrics(r)
        self.assertEqual(m["no_enum"], 0)
        self.assertIsNone(m["first_key_f1"])
        self.assertIsNone(m["enum_to_first_inject_ms"])
        self.assertIsNone(m["inject_window_ms"])
        self.assertEqual(m["f1_press_count"], 0)

    def test_key_sent_used_when_no_f1(self):
        r = make_report(events=[[0, "ENUM"], [900, "KEY_SENT"], [2000, "WINDOW_END"]])
        m = rd.extract_metrics(r)
        self.assertIsNone(m["first_key_f1"])
        self.assertEqual(m["first_key_sent"], 900)
        self.assertEqual(m["enum_to_first_inject_ms"], 900)

    def test_led_change_counted_and_located(self):
        r = make_report(events=[[0, "ENUM"], [1200, "KEY_F1"],
                                [2500, "LED_CHANGE", "NUMLOCK", "ON"], [3000, "WINDOW_END"]])
        m = rd.extract_metrics(r)
        self.assertEqual(m["first_led_change"], 2500)
        self.assertEqual(m["led_change_count"], 1)


class TestDiffJson(unittest.TestCase):
    def test_deltas_computed(self):
        a = make_report(events=[[0, "ENUM"], [1200, "KEY_F1"], [3000, "WINDOW_END"]])
        b = make_report(events=[[0, "ENUM"], [1500, "KEY_F1"], [3400, "WINDOW_END"]])
        d = rd.diff_json(a, b)
        self.assertEqual(d["deltas"]["first_key_f1"], 300)
        self.assertEqual(d["deltas"]["window_end"], 400)
        self.assertEqual(d["deltas"]["enum_to_first_inject_ms"], 300)

    def test_delta_none_when_one_side_missing(self):
        a = make_report()
        b = make_report(events=[[0, "NO_ENUM"]])
        d = rd.diff_json(a, b)
        self.assertIsNone(d["deltas"]["first_key_f1"])


class TestCli(unittest.TestCase):
    def _write(self, obj, suffix=".json"):
        f = tempfile.NamedTemporaryFile("w", delete=False, suffix=suffix)
        json.dump(obj, f)
        f.close()
        self.addCleanup(os.unlink, f.name)
        return f.name

    def _write_ndjson(self, reports):
        f = tempfile.NamedTemporaryFile("w", delete=False, suffix=".log")
        for r in reports:
            f.write(json.dumps(r) + "\n")
        f.close()
        self.addCleanup(os.unlink, f.name)
        return f.name

    def test_two_files_text(self):
        a = self._write(make_report(run_id=1))
        b = self._write(make_report(run_id=2))
        r = subprocess.run(["python3", TOOL, a, b], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("run-report diff", r.stdout)
        self.assertIn("first KEY_F1", r.stdout)

    def test_two_files_json(self):
        a = self._write(make_report(events=[[0, "ENUM"], [1000, "KEY_F1"], [3000, "WINDOW_END"]]))
        b = self._write(make_report(events=[[0, "ENUM"], [1250, "KEY_F1"], [3000, "WINDOW_END"]]))
        r = subprocess.run(["python3", TOOL, a, b, "--json"], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        out = json.loads(r.stdout)
        self.assertEqual(out["schema"], "femtokvm.report-diff/1")
        self.assertEqual(out["deltas"]["first_key_f1"], 250)

    def test_ndjson_last_two(self):
        log = self._write_ndjson([
            make_report(run_id=1, events=[[0, "ENUM"], [1000, "KEY_F1"], [3000, "WINDOW_END"]]),
            make_report(run_id=2, events=[[0, "ENUM"], [1100, "KEY_F1"], [3000, "WINDOW_END"]]),
            make_report(run_id=3, events=[[0, "ENUM"], [1300, "KEY_F1"], [3000, "WINDOW_END"]]),
        ])
        r = subprocess.run(["python3", TOOL, "--ndjson", log, "--json"],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        out = json.loads(r.stdout)
        # last two = run_id 2 (1100) vs 3 (1300) -> +200
        self.assertEqual(out["deltas"]["first_key_f1"], 200)

    def test_ndjson_explicit_index(self):
        log = self._write_ndjson([
            make_report(run_id=1, events=[[0, "ENUM"], [1000, "KEY_F1"], [3000, "WINDOW_END"]]),
            make_report(run_id=2, events=[[0, "ENUM"], [1100, "KEY_F1"], [3000, "WINDOW_END"]]),
            make_report(run_id=3, events=[[0, "ENUM"], [1300, "KEY_F1"], [3000, "WINDOW_END"]]),
        ])
        r = subprocess.run(["python3", TOOL, "--ndjson", log, "--index", "0", "2", "--json"],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        out = json.loads(r.stdout)
        self.assertEqual(out["deltas"]["first_key_f1"], 300)  # 1000 -> 1300

    def test_ndjson_mixed_log_skips_non_report_lines(self):
        # A real femtokvm-syslog capture is mixed: run reports + liveness + OTA + non-JSON.
        # The diff must keep only run-report objects and not crash on the rest.
        log = tempfile.NamedTemporaryFile("w", delete=False, suffix=".log")
        log.write("femtokvm-syslog listening on 0.0.0.0:1514\n")  # non-JSON passthrough
        log.write(json.dumps({"schema": "femtokvm.liveness/0.1", "uptime_ms": 10}) + "\n")
        log.write(json.dumps(make_report(
            run_id=1, events=[[0, "ENUM"], [1000, "KEY_F1"], [3000, "WINDOW_END"]])) + "\n")
        log.write(json.dumps({"schema": "femtokvm.ota-event/1", "event": "OTA_CHECK"}) + "\n")
        log.write(json.dumps(make_report(
            run_id=2, events=[[0, "ENUM"], [1250, "KEY_F1"], [3000, "WINDOW_END"]])) + "\n")
        log.close()
        self.addCleanup(os.unlink, log.name)
        r = subprocess.run(["python3", TOOL, "--ndjson", log.name, "--json"],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        out = json.loads(r.stdout)
        # last two RUN REPORTS = run_id 1 (1000) and 2 (1250) -> +250
        self.assertEqual(out["deltas"]["first_key_f1"], 250)

    def test_ndjson_too_few_reports(self):
        log = self._write_ndjson([make_report(run_id=1)])
        r = subprocess.run(["python3", TOOL, "--ndjson", log], capture_output=True, text=True)
        self.assertEqual(r.returncode, 2)
        self.assertIn("need >=2", r.stderr)

    def test_missing_file(self):
        r = subprocess.run(["python3", TOOL, "/nonexistent/a.json", "/nonexistent/b.json"],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 2)

    def test_wrong_arg_count(self):
        a = self._write(make_report())
        r = subprocess.run(["python3", TOOL, a], capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)

    def test_cross_device_warning(self):
        a = self._write(make_report(device_label="vostro-01"))
        b = self._write(make_report(device_label="optiplex-02"))
        r = subprocess.run(["python3", TOOL, a, b], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("cross-device", r.stdout)

    def test_ndjson_negative_index_rejected(self):
        log = self._write_ndjson([make_report(run_id=1), make_report(run_id=2)])
        r = subprocess.run(["python3", TOOL, "--ndjson", log, "--index", "-1", "0"],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 2)
        self.assertIn("out of range", r.stderr)

    def test_ndjson_index_out_of_range_rejected(self):
        log = self._write_ndjson([make_report(run_id=1), make_report(run_id=2)])
        r = subprocess.run(["python3", TOOL, "--ndjson", log, "--index", "0", "5"],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 2)
        self.assertIn("out of range", r.stderr)

    def test_malformed_wifi_does_not_crash(self):
        # A malformed report with a non-dict wifi field must not raise.
        a = self._write(make_report(wifi="broken"))
        b = self._write(make_report())
        r = subprocess.run(["python3", TOOL, a, b], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)

    def test_fractional_timestamps_preserved(self):
        a = self._write(make_report(events=[[0, "ENUM"], [1000.1, "KEY_F1"], [3000, "WINDOW_END"]]))
        b = self._write(make_report(events=[[0, "ENUM"], [1000.9, "KEY_F1"], [3000, "WINDOW_END"]]))
        r = subprocess.run(["python3", TOOL, a, b, "--json"], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        out = json.loads(r.stdout)
        # 1000.9 - 1000.1 must survive (not be flattened to 0 by int() truncation)
        self.assertAlmostEqual(out["deltas"]["first_key_f1"], 0.8, places=6)


if __name__ == "__main__":
    unittest.main()
