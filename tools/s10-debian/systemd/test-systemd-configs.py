#!/usr/bin/env python3
"""Offline checks for beyond2lte systemd, geoclue, and sysctl drop-ins (#488)."""

from pathlib import Path
import configparser
import re
import subprocess
import unittest

ROOT = Path(__file__).resolve().parent


class TestBeyond2lteSystemdConfigs(unittest.TestCase):
    def test_geoclue_disables_modem_sources_and_keeps_nmea(self) -> None:
        cfg = configparser.ConfigParser()
        cfg.read(ROOT / "90-beyond2lte-geoclue-nmea.conf", encoding="utf-8")

        for section in ("modem-gps", "3g", "cdma", "wifi", "static-source"):
            self.assertEqual(cfg.get(section, "enable"), "false", section)

        self.assertEqual(cfg.get("network-nmea", "enable"), "true")
        self.assertEqual(
            cfg.get("network-nmea", "nmea-socket"), "/run/gps-share.sock"
        )

    def test_bubblewrap_sysctl_override_has_no_active_assignments(self) -> None:
        text = (ROOT / "50-bubblewrap.conf").read_text(encoding="utf-8")
        active = [
            line.strip()
            for line in text.splitlines()
            if line.strip() and not line.lstrip().startswith(("#", ";"))
        ]
        self.assertEqual(active, [])

    def test_wireplumber_dropin_preserves_ordering_and_valid_shell(self) -> None:
        text = (ROOT / "10-beyond2lte-wireplumber-dbus.conf").read_text(
            encoding="utf-8"
        )
        self.assertIn("ConditionUser=!user", text)
        self.assertIn("Requires=dbus.service", text)
        self.assertIn("After=dbus.service pipewire.service", text)
        self.assertIn("Environment=WIREPLUMBER_DEBUG=2,pw.core:1", text)

        match = re.search(
            r"^ExecStartPre=/bin/sh -c '(.+)'$", text, flags=re.MULTILINE
        )
        self.assertIsNotNone(match)
        script = match.group(1)
        self.assertNotIn("%", script)
        self.assertIn("NameHasOwner s org.bluez", script)

        proc = subprocess.run(
            ["sh", "-n", "-c", script],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)

    def test_ssh_agent_exit_status_dropin(self) -> None:
        text = (ROOT / "10-beyond2lte-ssh-agent-exit.conf").read_text(
            encoding="utf-8"
        )
        self.assertIn("SuccessExitStatus=2", text)

    def test_nm_dispatcher_persist_and_ordering_dropins(self) -> None:
        persist = (ROOT / "10-beyond2lte-nm-dispatcher-persist.conf").read_text(
            encoding="utf-8"
        )
        self.assertIn("After=dbus.service", persist)
        self.assertIn("BindsTo=dbus.service", persist)
        self.assertIn("Before=NetworkManager.service", persist)
        self.assertIn("ExecStart=\n", persist)
        self.assertIn("ExecStart=/usr/libexec/nm-dispatcher --persist", persist)

        nm = (ROOT / "10-beyond2lte-nm-dispatcher.conf").read_text(
            encoding="utf-8"
        )
        self.assertIn("Wants=NetworkManager-dispatcher.service", nm)
        self.assertIn("After=NetworkManager-dispatcher.service", nm)


if __name__ == "__main__":
    unittest.main()
