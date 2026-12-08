import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools import femtokvm_config as config


class FemtoKvmConfigTests(unittest.TestCase):
    RELEASE = "vostro-14-5480-bench-01"
    DEV = "vostro-14-5480-bench-01-s3-dev"
    BLANK = "example-blank-s3-zero"

    def test_catalog_has_mandatory_core(self):
        catalog = config.load_catalog()
        self.assertTrue(catalog["core.keystroke-engine"]["mandatory"])
        self.assertTrue(catalog["core.local-logs"]["mandatory"])

    def test_board_catalog_is_valid_and_exposes_supported_envs(self):
        boards = config.load_board_catalog()
        self.assertEqual(len({entry["id"] for entry in boards}), len(boards))
        self.assertEqual(
            config.supported_build_boards(),
            {"esp32-s3-zero", "esp32-s3-devkitc-1"},
        )

    def test_unknown_instance_board_is_rejected(self):
        original = config.INSTANCES_DIR
        try:
            with tempfile.TemporaryDirectory() as tmp:
                config.INSTANCES_DIR = Path(tmp)
                with self.assertRaisesRegex(config.ConfigError, "unsupported board"):
                    config.init_instance(
                        "bad-board", "blank", "release", "esp32-s3-typo"
                    )
        finally:
            config.INSTANCES_DIR = original

    def test_release_selection_excludes_development_features(self):
        _, selected = config.selected_packages(self.RELEASE)
        self.assertIn("capability.lan-rescue", selected)
        self.assertIn("capability.wifi", selected)
        # syslog is compiled INTO the release as of the 2026-06-15 liveness design
        # (opt-in pull liveness-beat; runtime default-off via empty syslog_host).
        self.assertIn("capability.syslog", selected)
        self.assertNotIn("capability.dev-diagnostics", selected)

    def test_dev_selection_includes_diagnostics(self):
        _, selected = config.selected_packages(self.DEV)
        self.assertIn("capability.syslog", selected)
        self.assertIn("capability.wifi", selected)
        self.assertIn("capability.dev-diagnostics", selected)

    def test_blank_has_no_optional_capabilities_or_recipes(self):
        _, selected = config.selected_packages(self.BLANK)
        self.assertEqual(
            set(selected),
            {"core.keystroke-engine", "core.local-logs"},
        )

    def test_generated_defines_are_compile_time_constants(self):
        defines = config.cpp_defines(self.RELEASE)
        self.assertIn("FEMTOK_CAP_LAN_RESCUE=1", defines)
        self.assertIn("FEMTOK_CAP_SYSLOG=1", defines)  # compiled in; runtime-gated off (liveness)
        self.assertIn("FEMTOK_DEV_DIAGNOSTICS=0", defines)

    def test_kconfig_hides_required_core(self):
        text = config.kconfig_text(self.RELEASE)
        block = text.split("config FEMTOK_CORE_KEYSTROKE_ENGINE", 1)[1]
        block = block.split("config ", 1)[0]
        self.assertIn("    bool\n", block)
        self.assertNotIn('bool "Keystroke recipe engine"', block)

    def test_release_and_dev_validate(self):
        release = config.validate(self.RELEASE)
        dev = config.validate(self.DEV)
        blank = config.validate(self.BLANK)
        self.assertEqual(release["instance"], self.RELEASE)
        self.assertGreater(dev["flash_estimate_bytes"], release["flash_estimate_bytes"])
        self.assertEqual(blank["flash_estimate_bytes"], 0)

    def test_materialized_manifest_contains_no_secrets(self):
        output = config.materialize(self.RELEASE)
        manifest = json.loads((output / "instance.json").read_text())
        serialized = json.dumps(manifest)
        self.assertNotIn("wifi_pass", serialized)
        self.assertNotIn("rescue_psk_hex", serialized)
        self.assertTrue(
            (
                output
                / "recipes"
                / "dell"
                / "vostro-14-5480"
                / "f1-skip.femto"
            ).is_file()
        )

    def test_materialize_writes_firmware_recipe_dot_femto(self):
        output = config.materialize(self.RELEASE)
        self.assertTrue((output / "recipe.femto").is_file())
        self.assertGreater((output / "recipe.femto").stat().st_size, 0)

    def test_femtoscript_runtime_allows_space_and_shift(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "wake.femto"
            path.write_text(
                "REM wake\nWAIT_FOR_HID_ENUM 1000\nSPACE\nSHIFT\n",
                encoding="utf-8",
            )
            self.assertEqual(config.validate_recipe(path, "femtoscript-v0.1"), [])

    def test_builtin_f1_runtime_rejects_space(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "wake.femto"
            path.write_text("SPACE\n", encoding="utf-8")
            errors = config.validate_recipe(path, "builtin-f1-v1")
            self.assertTrue(any("SPACE" in e for e in errors))

    def test_official_recipe_lives_in_official_catalog(self):
        catalog = config.load_catalog()
        pkg = catalog["recipe.dell.vostro-14-5480.f1-skip"]
        rel = pkg["_path"].relative_to(config.ROOT)
        self.assertTrue(
            str(rel).startswith("packages/recipes/official/"),
            f"recipe not under official catalog: {rel}",
        )

    def test_catalog_exposes_trust(self):
        catalog = config.load_catalog()
        self.assertEqual(
            catalog["recipe.dell.vostro-14-5480.f1-skip"]["trust"], "official"
        )
        self.assertEqual(catalog["core.keystroke-engine"]["trust"], "official")

    def test_validate_summary_includes_recipe_trust(self):
        summary = config.validate(self.RELEASE)
        trusts = {entry["id"]: entry["trust"] for entry in summary["recipes"]}
        self.assertEqual(
            trusts["recipe.dell.vostro-14-5480.f1-skip"], "official"
        )

    def test_invalid_trust_value_is_rejected(self):
        catalog = config.load_catalog()
        pkg = catalog["recipe.dell.vostro-14-5480.f1-skip"]
        original = pkg["_path"].read_text(encoding="utf-8")
        try:
            pkg["_path"].write_text(
                original.replace('"official"', '"bogus"', 1), encoding="utf-8"
            )
            with self.assertRaises(config.ConfigError):
                config.load_catalog()
        finally:
            pkg["_path"].write_text(original, encoding="utf-8")

    def test_init_instance_resolves_template_dependencies(self):
        original = config.INSTANCES_DIR
        try:
            with tempfile.TemporaryDirectory() as tmp:
                config.INSTANCES_DIR = Path(tmp)
                output = config.init_instance(
                    "new-rescue", "linux-lan-rescue", "release", None
                )
                values = config.parse_config(output / "packages.config")
                self.assertTrue(values["CONFIG_FEMTOK_CAP_LAN_RESCUE"])
                self.assertTrue(values["CONFIG_FEMTOK_CAP_WIFI"])
                self.assertFalse(values["CONFIG_FEMTOK_CAP_SYSLOG"])
        finally:
            config.INSTANCES_DIR = original

    def test_apply_project_resolves_external_instances(self):
        original = config.INSTANCES_DIR
        try:
            with tempfile.TemporaryDirectory() as tmp:
                proj = Path(tmp)
                (proj / "instances").mkdir()
                (proj / "femtokvm-project.json").write_text(json.dumps({
                    "schema": "femtokvm.project/v1",
                    "platform": "../femtokvm",
                    "platform_ref": "git:test",
                    "catalogs": [
                        {"id": "official", "path": "x", "trust": "official"}
                    ],
                    "instances_path": "instances",
                }))
                config.apply_project(proj)
                config.init_instance("ext-blank", "blank", "release", None)
                summary = config.validate("ext-blank")
                self.assertEqual(summary["instance"], "ext-blank")
                self.assertTrue(
                    (proj / "instances" / "ext-blank" / "instance.json").is_file()
                )
        finally:
            config.apply_project(None)
            config.INSTANCES_DIR = original

    def test_materialize_through_external_project(self):
        original = config.INSTANCES_DIR
        try:
            with tempfile.TemporaryDirectory() as tmp:
                proj = Path(tmp)
                (proj / "instances").mkdir()
                (proj / "femtokvm-project.json").write_text(json.dumps({
                    "schema": "femtokvm.project/v1",
                    "instances_path": "instances",
                    "catalogs": [
                        {"id": "official", "path": "x", "trust": "official"}
                    ],
                }))
                config.apply_project(proj)
                config.init_instance(
                    "ext-vostro", "vostro-14-5480", "release", None
                )
                output = config.materialize("ext-vostro")
                self.assertTrue((output / "instance.json").is_file())
                self.assertTrue(
                    (output / "recipes" / "dell" / "vostro-14-5480"
                     / "f1-skip.femto").is_file()
                )
        finally:
            config.apply_project(None)
            config.INSTANCES_DIR = original

    def test_apply_project_rejects_non_official_catalog(self):
        original = config.INSTANCES_DIR
        try:
            with tempfile.TemporaryDirectory() as tmp:
                proj = Path(tmp)
                (proj / "femtokvm-project.json").write_text(json.dumps({
                    "schema": "femtokvm.project/v1",
                    "instances_path": "instances",
                    "catalogs": [
                        {"id": "c", "path": "x", "trust": "community"}
                    ],
                }))
                with self.assertRaises(config.ConfigError):
                    config.apply_project(proj)
        finally:
            config.apply_project(None)
            config.INSTANCES_DIR = original

    def test_apply_project_requires_correct_schema(self):
        original = config.INSTANCES_DIR
        try:
            with tempfile.TemporaryDirectory() as tmp:
                proj = Path(tmp)
                (proj / "femtokvm-project.json").write_text(json.dumps({
                    "schema": "femtokvm.project/v999",
                    "instances_path": "instances",
                }))
                with self.assertRaises(config.ConfigError):
                    config.apply_project(proj)
        finally:
            config.apply_project(None)
            config.INSTANCES_DIR = original

    def test_status_led_gpio_default_for_zero(self):
        # esp32-s3-zero maps unambiguously to GPIO21
        defines = config.cpp_defines(self.RELEASE)
        self.assertIn("FEMTOK_STATUS_LED_GPIO=21", defines)

    def test_status_led_gpio_ambiguous_devkitc_is_disabled(self):
        # esp32-s3-devkitc-1 has two revision entries -> no default, -1
        defines = config.cpp_defines(self.DEV)
        self.assertIn("FEMTOK_STATUS_LED_GPIO=-1", defines)

    def test_project_skeleton_manifest_is_valid(self):
        skeleton = config.ROOT / "examples" / "project-skeleton"
        original = config.INSTANCES_DIR
        try:
            manifest = config.apply_project(skeleton)
            self.assertEqual(manifest["schema"], "femtokvm.project/v1")
            self.assertEqual(manifest["instances_path"], "instances")
        finally:
            config.apply_project(None)
            config.INSTANCES_DIR = original

    def test_resolve_build_id_git_wins(self):
        self.assertEqual(config._resolve_build_id("def4567", "git:abc1234"), "def4567")

    def test_resolve_build_id_marks_dirty_git_tree(self):
        self.assertEqual(
            config._resolve_build_id("def4567", "git:abc1234", git_dirty=True),
            "def4567-dirty",
        )

    def test_resolve_build_id_platform_ref_fallback(self):
        self.assertEqual(config._resolve_build_id(None, "git:abc1234"), "abc1234")
        self.assertEqual(config._resolve_build_id(None, "version:1.2.0"), "1.2.0")
        self.assertEqual(config._resolve_build_id(None, "rawref"), "rawref")

    def test_resolve_build_id_unknown_warns(self):
        import io
        import contextlib
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            result = config._resolve_build_id(None, None)
        self.assertEqual(result, "unknown")
        self.assertIn("WARNING", err.getvalue())
        self.assertIn("build id", err.getvalue().lower())

    def test_apply_project_stashes_platform_ref(self):
        original = config.INSTANCES_DIR
        try:
            with tempfile.TemporaryDirectory() as tmp:
                proj = Path(tmp)
                (proj / "instances").mkdir()
                (proj / "femtokvm-project.json").write_text(json.dumps({
                    "schema": "femtokvm.project/v1",
                    "platform_ref": "git:abc1234",
                    "instances_path": "instances",
                }))
                config.apply_project(proj)
                self.assertEqual(config.ACTIVE_PLATFORM_REF, "git:abc1234")
            config.apply_project(None)
            self.assertIsNone(config.ACTIVE_PLATFORM_REF)
        finally:
            config.apply_project(None)
            config.INSTANCES_DIR = original

    def test_build_id_in_git_repo_matches_git(self):
        # This repo is a git checkout. A dirty tree must be declared in the ID.
        import subprocess
        expected = subprocess.run(
            ["git", "rev-parse", "--short", "HEAD"], cwd=config.ROOT,
            capture_output=True, text=True,
        ).stdout.strip()
        dirty = subprocess.run(
            ["git", "status", "--porcelain"],
            cwd=config.ROOT, capture_output=True, text=True,
        ).stdout.strip()
        if dirty:
            expected += "-dirty"
        self.assertEqual(config.build_id(), expected)

    def test_build_id_uses_deploy_platform_ref_without_git(self):
        no_git = mock.Mock(returncode=128, stdout="")
        with mock.patch.object(config.subprocess, "run", return_value=no_git):
            with mock.patch.dict(
                os.environ, {"FEMTOK_PLATFORM_REF": "git:abc1234"}, clear=False
            ):
                self.assertEqual(config.build_id(), "abc1234")


if __name__ == "__main__":
    unittest.main()
