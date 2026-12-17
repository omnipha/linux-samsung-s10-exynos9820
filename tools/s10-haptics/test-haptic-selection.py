#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Unit tests for beyond2lte feedbackd $device theme selection and duty math."""

import configparser
import importlib.util
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
THEME_PATH = HERE / "samsung,beyond2lte.json"
CHECK_SCRIPT = HERE / "s10-haptic-check.sh"
MEASURE_SCRIPT = HERE / "s10-haptic-measure.py"
OVERRIDE_PATH = HERE.parent / "s10-debian" / "kiosk-session" / "90_beyond2lte_feedbackd.gschema.override"


def load_measure():
    spec = importlib.util.spec_from_file_location("s10_haptic_measure", MEASURE_SCRIPT)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


class TestHapticSelection(unittest.TestCase):
    def setUp(self):
        self.measure = load_measure()
        self.theme = json.loads(THEME_PATH.read_text(encoding="utf-8"))

    def test_device_theme_uses_dollar_device_and_default_parent(self):
        self.assertEqual(self.theme["name"], "$device")
        self.assertEqual(self.theme["parent-name"], "default")
        quiet = next(p for p in self.theme["profiles"] if p["name"] == "quiet")
        events = {fb["event-name"]: fb for fb in quiet["feedbacks"]}
        self.assertEqual(events["button-pressed"]["magnitudes"], [0.25])
        self.assertEqual(events["key-pressed"]["magnitudes"], [0.25])
        self.assertEqual(events["window-close"]["magnitudes"], [0.25])
        self.assertEqual(events["notification-new-generic"]["magnitudes"], [0.5, 0.0, 0.5])
        self.assertEqual(events["phone-incoming-call"]["magnitude"], 0.75)
        self.assertEqual(events["message-new-cellbroadcast"]["magnitudes"], [1.0, 0.0])

    def test_feedbackd_float_duty_matches_measured_pwm_ns(self):
        # feedbackd converts normalized float magnitude to u16 via int(mag * 0xFFFF).
        expected = {
            0.25: 28991,
            0.50: 33568,
            0.75: 38146,
            1.00: 42724,
        }
        for mag, want_ns in expected.items():
            got = self.measure.expected_duty_ns(int(mag * 0xFFFF), 48828, 0xC000)
            self.assertEqual(got, want_ns)

    def test_gschema_override_keeps_quiet_profile_without_breaking_theme(self):
        cfg = configparser.ConfigParser()
        cfg.read(OVERRIDE_PATH, encoding="utf-8")
        self.assertEqual(cfg.get("org.sigxcpu.feedbackd", "profile"), "'quiet'")
        self.assertFalse(cfg.has_option("org.sigxcpu.feedbackd", "theme"))

    def test_check_script_accepts_default_and_rejects_explicit_compatible_theme(self):
        with tempfile.TemporaryDirectory(prefix="s10-haptics-test.") as tmp:
            root = Path(tmp)
            dt_compat = root / "compatible"
            dt_compat.write_bytes(b"samsung,beyond2lte\x00samsung,exynos9820\x00")
            sys_name = root / "name"
            sys_name.write_text("max77693-haptic\n", encoding="utf-8")
            installed = root / "samsung,beyond2lte.json"
            installed.write_text(THEME_PATH.read_text(encoding="utf-8"), encoding="utf-8")

            env = {
                **os.environ,
                "S10_HAPTIC_DT_COMPAT": str(dt_compat),
                "S10_HAPTIC_SYS_NAME": str(sys_name),
                "S10_HAPTIC_INSTALLED_THEME": str(installed),
                "S10_HAPTIC_GSCHEMA_OVERRIDE": str(OVERRIDE_PATH),
                "S10_HAPTIC_GSETTINGS_THEME": "'default'",
            }
            ok = subprocess.run(["sh", str(CHECK_SCRIPT)], env=env, capture_output=True, text=True)
            self.assertEqual(ok.returncode, 0, ok.stderr + ok.stdout)
            self.assertIn("theme=default", ok.stdout)

            bad = subprocess.run(
                ["sh", str(CHECK_SCRIPT)],
                env={**env, "S10_HAPTIC_GSETTINGS_THEME": "'samsung,beyond2lte'"},
                capture_output=True,
                text=True,
            )
            self.assertNotEqual(bad.returncode, 0)
            self.assertIn("expected 'default'", bad.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
