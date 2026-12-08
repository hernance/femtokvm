import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools" / "femtokvm-console-arm"


class ConsoleArmTests(unittest.TestCase):
    def run_case(
        self,
        reply: str,
        initially_active: bool = True,
        start_activates: bool = True,
        start_succeeds: bool = True,
        stop_succeeds: bool = True,
        exchange_succeeds: bool = True,
    ) -> subprocess.CompletedProcess:
        active = "true" if initially_active else "false"
        activate = "true" if start_activates else "false"
        start_ok = "true" if start_succeeds else "false"
        stop_ok = "true" if stop_succeeds else "false"
        exchange_ok = "true" if exchange_succeeds else "false"
        temp_dir = tempfile.TemporaryDirectory()
        self.addCleanup(temp_dir.cleanup)
        state_path = Path(temp_dir.name) / "state"
        log_path = Path(temp_dir.name) / "log"
        state_path.write_text(active)
        shell = f"""
source {SCRIPT!s}
confirm_arm() {{ :; }}
find_device() {{ printf '/dev/fake\\n'; }}
getty_unit() {{ printf 'serial-getty@fake.service\\n'; }}
ensure_getty_config() {{ :; }}
start_activates={activate}
start_succeeds={start_ok}
stop_succeeds={stop_ok}
systemctl() {{
    case "$1" in
        is-active) [[ $(cat {state_path!s}) == true ]] ;;
        stop)
            $stop_succeeds || return 1
            printf false >{state_path!s}
            printf 'stop\\n' >>{log_path!s}
            ;;
        start)
            $start_succeeds || return 1
            if $start_activates; then printf true >{state_path!s}; fi
            printf 'start\\n' >>{log_path!s}
            ;;
        *) return 2 ;;
    esac
}}
exchange_arm_command() {{
    {exchange_ok} || return 1
    reply={reply!r}
}}
arm false
"""
        result = subprocess.run(
            ["bash", "-c", shell],
            cwd=ROOT,
            text=True,
            capture_output=True,
        )
        state = state_path.read_text()
        log = log_path.read_text() if log_path.exists() else ""
        result.stdout += f"\nSTATE={state}\nLOG={log}"
        return result

    def test_firmware_error_restores_active_getty(self):
        result = self.run_case("FEMTOKVM ERROR WIFI_DOWN")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("STATE=true", result.stdout)
        self.assertIn("stop", result.stdout)
        self.assertIn("start", result.stdout)

    def test_malformed_reply_restores_active_getty(self):
        result = self.run_case("unexpected")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("STATE=true", result.stdout)

    def test_failure_preserves_inactive_getty(self):
        result = self.run_case("FEMTOKVM ERROR NO_PSK", initially_active=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("STATE=false", result.stdout)
        self.assertNotIn("start", result.stdout)

    def test_success_starts_getty(self):
        result = self.run_case(
            "FEMTOKVM OK ARMED SAS=abcd-2345-wxyz IP=192.0.2.1 "
            "PORT=2414 BOOTSTRAP= EXPIRES=900",
            initially_active=False,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("STATE=true", result.stdout)
        self.assertIn("armed:", result.stdout)

    def test_start_validation_failure_retries_restore(self):
        result = self.run_case(
            "FEMTOKVM OK ARMED SAS=abcd-2345-wxyz IP=192.0.2.1 "
            "PORT=2414 BOOTSTRAP= EXPIRES=900",
            start_activates=False,
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertGreaterEqual(result.stdout.count("start"), 2)

    def test_exchange_failure_restores_active_getty(self):
        result = self.run_case("", exchange_succeeds=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("STATE=true", result.stdout)
        self.assertIn("start", result.stdout)

    def test_stop_failure_does_not_attempt_restore(self):
        result = self.run_case("", stop_succeeds=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("STATE=true", result.stdout)
        self.assertIn("start", result.stdout)

    def test_start_command_failure_retries_restore(self):
        result = self.run_case(
            "FEMTOKVM OK ARMED SAS=abcd-2345-wxyz IP=192.0.2.1 "
            "PORT=2414 BOOTSTRAP= EXPIRES=900",
            start_succeeds=False,
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("STATE=false", result.stdout)


class ConfirmArmTests(unittest.TestCase):
    """Exercise the real confirm_arm (not stubbed) to cover the homelab escape hatch."""

    def _confirm(self, env_homelab=None, assume_yes="false", stdin=""):
        env_line = ""
        if env_homelab is not None:
            env_line = f"export FEMTOKVM_HOMELAB={env_homelab}\n"
        # Redirect /dev/tty access away by running without a controlling terminal:
        # subprocess with stdin as a pipe means [[ -r /dev/tty ]] is false in CI.
        shell = f"{env_line}source {SCRIPT!s}\nconfirm_arm {assume_yes}\n"
        kwargs = {}
        if stdin:
            kwargs["input"] = stdin
        else:
            kwargs["stdin"] = subprocess.DEVNULL
        return subprocess.run(
            ["bash", "-c", shell],
            cwd=ROOT,
            text=True,
            capture_output=True,
            **kwargs,
        )

    def test_homelab_mode_skips_notice_and_prompt(self):
        r = self._confirm(env_homelab="1")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("homelab mode", r.stderr)
        self.assertNotIn("SECURITY NOTICE", r.stderr)

    def test_default_without_tty_requires_yes(self):
        # No homelab, no --yes, no controlling terminal -> must refuse (does not silently arm).
        r = self._confirm(env_homelab=None, assume_yes="false")
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("SECURITY NOTICE", r.stderr)

    def test_yes_flag_shows_notice_but_proceeds(self):
        r = self._confirm(env_homelab=None, assume_yes="true")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("SECURITY NOTICE", r.stderr)
        self.assertIn("--yes", r.stderr)

    def test_homelab_off_explicit_zero_keeps_notice(self):
        r = self._confirm(env_homelab="0", assume_yes="true")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("SECURITY NOTICE", r.stderr)


if __name__ == "__main__":
    unittest.main()
