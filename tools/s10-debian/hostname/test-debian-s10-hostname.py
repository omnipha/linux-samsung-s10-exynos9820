#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Offline unit tests for debian-s10-hostname."""

from __future__ import annotations

import hashlib
import importlib.machinery
import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
TOOL_PATH = HERE / "debian-s10-hostname"


def load_tool_module():
    loader = importlib.machinery.SourceFileLoader("debian_s10_hostname", str(TOOL_PATH))
    spec = importlib.util.spec_from_loader(loader.name, loader)
    assert spec is not None
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


def md5_file(path: Path) -> str:
    return hashlib.md5(path.read_bytes()).hexdigest()


class TestHostnameValidation(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.mod = load_tool_module()

    def test_valid_hostnames(self) -> None:
        self.assertEqual(self.mod.validate_hostname(None), "mb007-s10")
        self.assertEqual(self.mod.validate_hostname("mb007-s10"), "mb007-s10")
        self.assertEqual(self.mod.validate_hostname("a"), "a")
        self.assertEqual(self.mod.validate_hostname("x" * 63), "x" * 63)

    def test_invalid_hostnames(self) -> None:
        for bad in (
            "",
            "mb007-s10.local",
            "mb007.s10",
            "MB007-S10",
            "mb007_s10",
            "-mb007",
            "mb007-",
            "x" * 64,
            "mb007 s10",
        ):
            with self.subTest(bad=bad):
                with self.assertRaises(ValueError):
                    self.mod.validate_hostname(bad)


class TestRewriteAvahiConf(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.mod = load_tool_module()

    def test_uncomments_stock_avahi_server_host_name(self) -> None:
        orig = (
            b"# stock header\n"
            b"[server]\n"
            b"#host-name=foo\n"
            b"#domain-name=local\n"
            b"use-ipv4=yes\n"
            b"\n"
            b"[publish]\n"
            b"publish-hinfo=no\n"
        )
        expected = (
            b"# stock header\n"
            b"[server]\n"
            b"host-name=mb007-s10\n"
            b"#domain-name=local\n"
            b"use-ipv4=yes\n"
            b"\n"
            b"[publish]\n"
            b"publish-hinfo=no\n"
        )
        self.assertEqual(self.mod.rewrite_avahi_conf(orig, "mb007-s10"), expected)

    def test_replaces_active_and_collapses_duplicates_in_server_only(self) -> None:
        orig = (
            b"[server]\n"
            b"  host-name = old-name\r\n"
            b"use-ipv6=yes\n"
            b"host-name=duplicate\n"
            b"[publish]\n"
            b"#host-name=ignore-in-other-section\n"
            b"# note \xff\xfe\n"
        )
        expected = (
            b"[server]\n"
            b"host-name=mb007-s10\r\n"
            b"use-ipv6=yes\n"
            b"[publish]\n"
            b"#host-name=ignore-in-other-section\n"
            b"# note \xff\xfe\n"
        )
        self.assertEqual(self.mod.rewrite_avahi_conf(orig, "mb007-s10"), expected)

    def test_inserts_into_server_when_key_absent(self) -> None:
        orig = b"[server]\nuse-ipv4=yes\n[wide-area]\nenable-wide-area=yes\n"
        expected = (
            b"[server]\n"
            b"host-name=mb007-s10\n"
            b"use-ipv4=yes\n"
            b"[wide-area]\n"
            b"enable-wide-area=yes\n"
        )
        self.assertEqual(self.mod.rewrite_avahi_conf(orig, "mb007-s10"), expected)

    def test_appends_server_section_when_missing(self) -> None:
        orig = b"[publish]\npublish-hinfo=no"
        expected = b"[publish]\npublish-hinfo=no\n[server]\nhost-name=mb007-s10\n"
        self.assertEqual(self.mod.rewrite_avahi_conf(orig, "mb007-s10"), expected)


class TestRewriteHosts(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.mod = load_tool_module()

    def test_updates_127_0_1_1_and_preserves_other_lines(self) -> None:
        orig = (
            b"127.0.0.1\tlocalhost\n"
            b"::1\t\tlocalhost ip6-localhost ip6-loopback\n"
            b"\n"
            b"127.0.1.1\tmb007\n"
        )
        expected = (
            b"127.0.0.1\tlocalhost\n"
            b"::1\t\tlocalhost ip6-localhost ip6-loopback\n"
            b"\n"
            b"127.0.1.1\tmb007-s10\n"
        )
        self.assertEqual(self.mod.rewrite_hosts(orig, "mb007-s10"), expected)

    def test_appends_127_0_1_1_when_absent_without_trailing_newline(self) -> None:
        orig = b"127.0.0.1\tlocalhost"
        expected = b"127.0.0.1\tlocalhost\n127.0.1.1\tmb007-s10\n"
        self.assertEqual(self.mod.rewrite_hosts(orig, "mb007-s10"), expected)


class TestCliBehavior(unittest.TestCase):
    def run_cli(self, *args: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(
            [sys.executable, str(TOOL_PATH), *args],
            check=False,
            capture_output=True,
            text=True,
        )

    def test_dry_run_does_not_modify_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            avahi = d / "avahi-daemon.conf"
            hosts = d / "hosts"
            hfile = d / "hostname"
            avahi.write_bytes(b"[server]\n#host-name=foo\n")
            hosts.write_bytes(b"127.0.0.1\tlocalhost\n127.0.1.1\tmb007\n")
            hfile.write_bytes(b"mb007\n")
            hashes = (md5_file(avahi), md5_file(hosts), md5_file(hfile))

            proc = self.run_cli(
                "--hostname",
                "mb007-s10",
                "--avahi-conf",
                str(avahi),
                "--hosts",
                str(hosts),
                "--hostname-file",
                str(hfile),
                "--dry-run",
            )
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIn("changed=True", proc.stdout)
            self.assertEqual((md5_file(avahi), md5_file(hosts), md5_file(hfile)), hashes)

    def test_no_live_apply_and_idempotency(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            avahi = d / "avahi-daemon.conf"
            hosts = d / "hosts"
            hfile = d / "hostname"
            avahi.write_bytes(b"[server]\n#host-name=foo\nuse-ipv4=yes\n")
            hosts.write_bytes(b"127.0.0.1\tlocalhost\n127.0.1.1\tmb007\n")
            hfile.write_bytes(b"mb007\n")

            proc = self.run_cli(
                "--hostname",
                "mb007-s10",
                "--avahi-conf",
                str(avahi),
                "--hosts",
                str(hosts),
                "--hostname-file",
                str(hfile),
                "--no-live",
            )
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIn("changed=True", proc.stdout)
            self.assertEqual(avahi.read_bytes(), b"[server]\nhost-name=mb007-s10\nuse-ipv4=yes\n")
            self.assertEqual(hosts.read_bytes(), b"127.0.0.1\tlocalhost\n127.0.1.1\tmb007-s10\n")
            self.assertEqual(hfile.read_bytes(), b"mb007-s10\n")
            self.assertEqual(len(list(d.glob("*.bak-*"))), 3)
            self.assertEqual(avahi.stat().st_mode & 0o777, 0o644)

            # Second run must be a no-op with no new backups.
            proc2 = self.run_cli(
                "--hostname",
                "mb007-s10",
                "--avahi-conf",
                str(avahi),
                "--hosts",
                str(hosts),
                "--hostname-file",
                str(hfile),
                "--no-live",
            )
            self.assertEqual(proc2.returncode, 0, proc2.stderr)
            self.assertIn("changed=False", proc2.stdout)
            self.assertEqual(len(list(d.glob("*.bak-*"))), 3)

    def test_refuses_symlink_target(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            real = d / "real.conf"
            real.write_bytes(b"[server]\n")
            link = d / "avahi-daemon.conf"
            link.symlink_to(real)
            hosts = d / "hosts"
            hosts.write_bytes(b"127.0.1.1\tmb007\n")
            hfile = d / "hostname"
            hfile.write_bytes(b"mb007\n")

            proc = self.run_cli(
                "--hostname",
                "mb007-s10",
                "--avahi-conf",
                str(link),
                "--hosts",
                str(hosts),
                "--hostname-file",
                str(hfile),
                "--no-live",
            )
            self.assertEqual(proc.returncode, 2)
            self.assertIn("refusing symlink target", proc.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
