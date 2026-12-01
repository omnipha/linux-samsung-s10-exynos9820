#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Unit tests for tools/s10-phosh/s10-phosh-idle (issue #28, no live writes)."""

import importlib.machinery
import importlib.util
import subprocess
import tempfile
import unittest
from pathlib import Path
from typing import Dict, List, Sequence

TOOL_DIR = Path(__file__).resolve().parent
SCRIPT_PATH = TOOL_DIR / "s10-phosh-idle"

loader = importlib.machinery.SourceFileLoader("s10_phosh_idle", str(SCRIPT_PATH))
spec = importlib.util.spec_from_loader(loader.name, loader)
assert spec is not None
idle = importlib.util.module_from_spec(spec)
loader.exec_module(idle)


def make_completed(argv: Sequence[str], stdout: str = "", stderr: str = "", rc: int = 0):
    return subprocess.CompletedProcess(list(argv), rc, stdout=stdout, stderr=stderr)


class TestIdleParsingAndCapabilities(unittest.TestCase):
    def test_parse_wlr_randr_and_connector_selection(self):
        sample = """Unknown-1 "(null) (null) (Unknown-1)"
  Physical size: 70x147 mm
  Enabled: no
  Modes:
    1440x3040 px, 60.000000 Hz (preferred)
"""
        outputs = idle.parse_wlr_randr(sample)
        self.assertEqual(len(outputs), 1)
        self.assertEqual(outputs[0]["name"], "Unknown-1")
        self.assertFalse(outputs[0]["enabled"])
        self.assertEqual(idle.select_internal_output(outputs), "Unknown-1")

        # Connector rename resilience (issue #15: prefer DSI-1 over Unknown-1)
        both = [
            {"name": "Unknown-1", "enabled": True},
            {"name": "DSI-1", "enabled": True},
        ]
        self.assertEqual(idle.select_internal_output(both), "DSI-1")

    def test_parse_busctl_and_dconf(self):
        self.assertEqual(idle.parse_busctl_property_int("i 3\n"), 3)
        self.assertEqual(idle.parse_busctl_property_int("i 0"), 0)
        self.assertIsNone(idle.parse_busctl_property_int("s invalid"))
        self.assertEqual(idle.parse_gsettings_uint("uint32 300"), 300)
        self.assertEqual(idle.parse_gsettings_uint("uint32 0"), 0)
        self.assertEqual(idle.parse_gsettings_uint("120"), 120)
        self.assertIsNone(idle.parse_gsettings_uint("invalid"))
        self.assertTrue(idle.parse_busctl_bool("b true\n"))
        self.assertFalse(idle.parse_busctl_bool("b false"))
        self.assertIsNone(idle.parse_busctl_bool("b maybe"))

        dump = """
[org/gnome/desktop/screensaver]
idle-activation-enabled=true

[org/gnome/desktop/session]
idle-delay=uint32 300
"""
        parsed = idle.parse_dconf_dump(dump)
        self.assertEqual(parsed["org/gnome/desktop/session/idle-delay"], "uint32 300")
        self.assertEqual(parsed["org/gnome/desktop/screensaver/idle-activation-enabled"], "true")

    def test_detect_dconf_drift(self):
        gsettings_map = {
            "org.gnome.desktop.session idle-delay": "uint32 300",
            "org.gnome.desktop.screensaver lock-enabled": "false",
            "sm.puri.phosh.lockscreen require-unlock": "false",
            "org.gnome.settings-daemon.plugins.power power-button-action": "'nothing'",
            "org.gnome.settings-daemon.plugins.power sleep-inactive-ac-type": "'nothing'",
            "org.gnome.settings-daemon.plugins.power sleep-inactive-battery-type": "'nothing'",
        }
        dconf_map = {"org/gnome/desktop/session/idle-delay": "uint32 300"}
        drifts = idle.detect_dconf_drift(gsettings_map, dconf_map)
        self.assertTrue(any("idle-delay" in d for d in drifts))

    def test_inspect_drm_sysfs_and_capabilities_simpledrm_vs_native(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            conn = root / "class" / "drm" / "card0-Unknown-1"
            conn.mkdir(parents=True)
            (conn / "status").write_text("connected\n")
            (conn / "enabled").write_text("disabled\n")
            (conn / "dpms").write_text("Off\n")
            (conn / "modes").write_text("1440x3040\n")
            (root / "class" / "backlight").mkdir(parents=True)
            fb0 = root / "class" / "graphics" / "fb0"
            fb0.mkdir(parents=True)
            (fb0 / "name").write_text("simpledrmdrmfb\n")
            (fb0 / "blank").write_text("4\n")

            sysfs_info = idle.inspect_drm_sysfs(sysfs_root=root)
            self.assertEqual(sysfs_info["connectors"]["Unknown-1"]["dpms"], "Off")
            self.assertEqual(sysfs_info["fb0"]["blank"], "4")
            self.assertEqual(sysfs_info["backlights"], [])

            gs = {
                "org.gnome.desktop.session idle-delay": "uint32 300",
                "org.gnome.settings-daemon.plugins.power sleep-inactive-ac-type": "'nothing'",
                "org.gnome.settings-daemon.plugins.power sleep-inactive-battery-type": "'nothing'",
                "org.gnome.settings-daemon.plugins.power power-button-action": "'nothing'",
                "sm.puri.phosh enable-suspend": "false",
            }
            caps = idle.compute_capabilities(sysfs_info, power_save_mode=3, gsettings_map=gs)
            self.assertTrue(caps["userspace_dpms_blank_available"])
            self.assertTrue(caps["software_black_blank_only"])
            self.assertFalse(caps["hardware_backlight_dim_available"])
            self.assertFalse(caps["hardware_panel_poweroff_available"])
            self.assertTrue(caps["suspend_disabled_guard_ok"])

            # Simulate issue #7 backlight + issue #15 native DSI-1 connector
            bl = root / "class" / "backlight" / "s6e3ha9-beyond2"
            bl.mkdir(parents=True)
            (bl / "type").write_text("raw\n")
            (bl / "brightness").write_text("128\n")
            (bl / "actual_brightness").write_text("128\n")
            (bl / "max_brightness").write_text("255\n")
            (bl / "bl_power").write_text("0\n")
            dsi = root / "class" / "drm" / "card0-DSI-1"
            dsi.mkdir(parents=True)
            (dsi / "status").write_text("connected\n")
            (dsi / "enabled").write_text("enabled\n")
            (dsi / "dpms").write_text("On\n")

            sysfs_native = idle.inspect_drm_sysfs(sysfs_root=root)
            caps_native = idle.compute_capabilities(sysfs_native, power_save_mode=0, gsettings_map=gs)
            self.assertTrue(caps_native["hardware_backlight_dim_available"])
            self.assertTrue(caps_native["hardware_panel_poweroff_available"])
            self.assertFalse(caps_native["software_black_blank_only"])


class TestPolicyAndNoSuspendGuard(unittest.TestCase):
    def test_build_policy_enforces_issue14_no_suspend(self):
        cmds = build_cmds = idle.build_policy_commands(idle_delay=120, idle_brightness=30, enable_power_saver=True)
        joined = [" ".join(c) for c in build_cmds]
        self.assertIn("gsettings set org.gnome.desktop.session idle-delay 120", joined)
        self.assertIn("gsettings set org.gnome.desktop.screensaver idle-activation-enabled true", joined)
        self.assertIn("gsettings set org.gnome.settings-daemon.plugins.power sleep-inactive-ac-type 'nothing'", joined)
        self.assertIn("gsettings set org.gnome.settings-daemon.plugins.power sleep-inactive-battery-type 'nothing'", joined)
        self.assertIn("gsettings set org.gnome.settings-daemon.plugins.power power-button-action 'nothing'", joined)
        self.assertIn("gsettings set sm.puri.phosh enable-suspend false", joined)
        self.assertIn("powerprofilesctl set power-saver", joined)
        self.assertGreater(len(cmds), 8)

    def test_build_policy_zero_disables_idle_activation(self):
        cmds = idle.build_policy_commands(idle_delay=0)
        joined = [" ".join(c) for c in cmds]
        self.assertIn("gsettings set org.gnome.desktop.session idle-delay 0", joined)
        self.assertIn("gsettings set org.gnome.desktop.screensaver idle-activation-enabled false", joined)
        self.assertIn("gsettings set sm.puri.phosh enable-suspend false", joined)

    def test_suspend_guard_detects_violation(self):
        bad = {
            "org.gnome.settings-daemon.plugins.power sleep-inactive-ac-type": "'nothing'",
            "org.gnome.settings-daemon.plugins.power sleep-inactive-battery-type": "'suspend'",
            "org.gnome.settings-daemon.plugins.power power-button-action": "'nothing'",
            "sm.puri.phosh enable-suspend": "true",
        }
        ok, violations = idle.check_no_suspend_guard(bad)
        self.assertFalse(ok)
        self.assertEqual(len(violations), 2)


class TestInputWakeAndCycleRecovery(unittest.TestCase):
    def test_inspect_input_wake_devices(self):
        sample_proc = """I: Bus=0018 Vendor=0000 Product=0000 Version=0000
N: Name="s6sy761"
H: Handlers=event1

I: Bus=0019 Vendor=0001 Product=0001 Version=0100
N: Name="gpio-keys"
H: Handlers=kbd event2
"""
        udev_out = """DEVNAME=/dev/input/event2
GM_WAKEUP_KEY_114=0
GM_WAKEUP_KEY_115=0
TAGS=:power-switch:
"""
        with tempfile.TemporaryDirectory() as tmp:
            proc_file = Path(tmp) / "devices"
            proc_file.write_text(sample_proc)

            def fake_runner(argv, **kwargs):
                return make_completed(argv, stdout=udev_out, rc=0)

            info = idle.inspect_input_wake_devices(proc_input_path=proc_file, runner=fake_runner)
            self.assertEqual(info["touchscreen"]["devnode"], "/dev/input/event1")
            self.assertEqual(info["gpio_keys"]["devnode"], "/dev/input/event2")
            self.assertTrue(info["gpio_keys"]["key_power_is_wakeup"])
            self.assertTrue(info["gpio_keys"]["power_switch_tag"])

    def test_cycle_dry_run_and_always_wakes_on_error(self):
        calls: List[List[str]] = []

        def fake_runner(argv, **kwargs):
            calls.append(list(argv))
            if argv[0] == "busctl" and "set-property" in argv and argv[-1] == "3":
                return make_completed(argv, rc=0)
            if argv[0] == "busctl" and "set-property" in argv and argv[-1] == "0":
                return make_completed(argv, rc=0)
            if argv[0] == "busctl" and "SetActive" in argv:
                return make_completed(argv, rc=0)
            if argv[0] == "busctl" and "get-property" in argv:
                return make_completed(argv, stdout="i 0\n", rc=0)
            if argv[0] == "busctl" and "GetActive" in argv:
                return make_completed(argv, stdout="b false\n", rc=0)
            return make_completed(argv, stdout="", rc=0)

        def failing_sleep(_sec):
            raise KeyboardInterrupt("simulated interrupt during blank")

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            proc_file = root / "devices"
            proc_file.write_text("")
            with self.assertRaises(KeyboardInterrupt):
                idle.run_blank_wake_cycle(
                    duration_sec=5.0,
                    dry_run=False,
                    sysfs_root=root,
                    proc_input_path=proc_file,
                    runner=fake_runner,
                    sleeper=failing_sleep,
                )

        # Verify PowerSaveMode=0 wake was ALWAYS executed in finally block
        wake_calls = [c for c in calls if "set-property" in c and c[-1] == "0"]
        self.assertEqual(len(wake_calls), 1)
        screensaver_calls = [c for c in calls if "SetActive" in c and c[-1] == "false"]
        self.assertEqual(len(screensaver_calls), 1)


if __name__ == "__main__":
    unittest.main()
