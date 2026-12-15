#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Offline validation for beyond2lte AppArmor profiles and overrides (#472)."""

import pathlib
import re
import shutil
import subprocess
import unittest


ROOT = pathlib.Path(__file__).resolve().parent
PROFILES_DIR = ROOT / "profiles"
LOCAL_DIR = ROOT / "local"
SYSTEMD_DROPIN = ROOT / "systemd" / "10-apparmor-s10-gnss-geoclue.conf"


class AppArmorProfilesTest(unittest.TestCase):
    EXPECTED_PROFILES = {
        "s10-gnss-geoclue": "/usr/local/sbin/s10-gnss-geoclue",
        "usr.libexec.bluetooth.bluetoothd": "/usr/libexec/bluetooth/bluetoothd",
        "usr.libexec.feedbackd": "/usr/libexec/feedbackd",
        "usr.libexec.iio-sensor-proxy": "/usr/libexec/iio-sensor-proxy",
        "usr.local.bin.rudder": "/usr/local/bin/rudder",
        "usr.sbin.avahi-daemon": "/usr/sbin/avahi-daemon",
    }

    def test_expected_profiles_exist_and_enforce(self) -> None:
        actual = sorted(p.name for p in PROFILES_DIR.iterdir() if p.is_file())
        self.assertEqual(actual, sorted(self.EXPECTED_PROFILES))

        for name, attachment in self.EXPECTED_PROFILES.items():
            text = (PROFILES_DIR / name).read_text(encoding="utf-8")
            self.assertIn("abi <abi/4.0>,", text, name)
            self.assertIn("include <tunables/global>", text, name)
            self.assertIn(attachment, text, name)
            self.assertNotRegex(text, r"flags=\([^)]*\b(complain|unconfined)\b", name)

    def test_rudder_silences_gst_v4l2_media_probes(self) -> None:
        text = (PROFILES_DIR / "usr.local.bin.rudder").read_text(encoding="utf-8")
        self.assertIn("deny /sys/bus/media/{,**} r,", text)
        self.assertIn("deny /sys/class/video4linux/{,**} r,", text)

    def test_geoclue_local_override(self) -> None:
        text = (LOCAL_DIR / "usr.libexec.geoclue").read_text(encoding="utf-8")
        self.assertIn("@{run}/gps-share.sock rw,", text)
        self.assertIn('peer=(addr="@{run}/gps-share.sock")', text)

    def test_systemd_dropin_attaches_s10_gnss_geoclue(self) -> None:
        text = SYSTEMD_DROPIN.read_text(encoding="utf-8")
        self.assertIn("[Service]", text)
        self.assertIn("AppArmorProfile=-s10-gnss-geoclue", text)

    def test_parser_syntax_if_installed(self) -> None:
        parser = shutil.which("apparmor_parser") or "/usr/sbin/apparmor_parser"
        if not pathlib.Path(parser).exists():
            self.skipTest("apparmor_parser not installed on host")

        cmd_base = [parser]
        if shutil.which("sudo") and pathlib.Path(parser).exists():
            # apparmor_parser -p works unprivileged without loading into kernel;
            # fall back to sudo only if parser is not executable by current user.
            pass
        for name in self.EXPECTED_PROFILES:
            proc = subprocess.run(
                cmd_base + ["-Q", "-p", str(PROFILES_DIR / name)],
                capture_output=True,
                text=True,
            )
            if proc.returncode != 0 and "Permission denied" in proc.stderr:
                self.skipTest(f"parser requires root for includes: {proc.stderr.strip()}")
            self.assertEqual(proc.returncode, 0, f"{name}: {proc.stderr}")


if __name__ == "__main__":
    unittest.main()
