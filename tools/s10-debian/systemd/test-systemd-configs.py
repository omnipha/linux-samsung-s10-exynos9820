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

    def test_keyring_dbus_services_bind_systemd_unit(self) -> None:
        for filename, bus_name in (
            ("org.freedesktop.secrets.service", "org.freedesktop.secrets"),
            ("org.gnome.keyring.service", "org.gnome.keyring"),
        ):
            cfg = configparser.ConfigParser()
            cfg.read(ROOT / filename, encoding="utf-8")
            self.assertEqual(cfg.get("D-BUS Service", "Name"), bus_name)
            self.assertEqual(
                cfg.get("D-BUS Service", "SystemdService"),
                "gnome-keyring-daemon.service",
            )

    def test_geoclue_and_bluetooth_shutdown_order_dropins(self) -> None:
        for filename in (
            "10-beyond2lte-geoclue-shutdown.conf",
            "10-beyond2lte-bluetooth-shutdown.conf",
        ):
            text = (ROOT / filename).read_text(encoding="utf-8")
            self.assertIn("Before=user@1000.service", text)
        geoclue_text = (ROOT / "10-beyond2lte-geoclue-shutdown.conf").read_text(
            encoding="utf-8"
        )
        self.assertIn("After=avahi-daemon.service", geoclue_text)

    def test_user_10000_home_mount_and_stop_timeout_dropin(self) -> None:
        cfg = configparser.ConfigParser()
        cfg.read(ROOT / "10-beyond2lte-home-mount.conf", encoding="utf-8")
        self.assertEqual(cfg.get("Unit", "RequiresMountsFor"), "/home/user")
        timeout = cfg.get("Service", "TimeoutStopSec")
        match = re.fullmatch(r"(\d+)s", timeout.strip())
        self.assertIsNotNone(match, timeout)
        self.assertGreaterEqual(int(match.group(1)), 340)

    def test_kiosk_session_masks_gnome_software_autostart(self) -> None:
        session_script = ROOT.parent / "kiosk-session" / "omnipha-ui-session"
        text = session_script.read_text(encoding="utf-8")
        self.assertIn("mask_xdg_autostart org.gnome.Software.desktop", text)
        proc = subprocess.run(
            ["sh", "-n", str(session_script)],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)


if __name__ == "__main__":
    unittest.main()
