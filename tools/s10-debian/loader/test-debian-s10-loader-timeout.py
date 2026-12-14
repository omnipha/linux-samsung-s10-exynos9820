#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Offline unit tests for debian-s10-loader-timeout."""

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
TOOL_PATH = HERE / "debian-s10-loader-timeout"


def load_tool_module():
    loader = importlib.machinery.SourceFileLoader("debian_s10_loader_timeout", str(TOOL_PATH))
    spec = importlib.util.spec_from_loader(loader.name, loader)
    assert spec is not None
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


def md5_file(path: Path) -> str:
    return hashlib.md5(path.read_bytes()).hexdigest()


class TestRewriteLoaderConf(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.mod = load_tool_module()

    def test_replace_in_place_preserves_other_lines_byte_for_byte(self) -> None:
        orig = (
            b"default pmos-s10-prod-c08cce262.conf\n"
            b"timeout 30\n"
            b"console-mode max\n"
        )
        expected = (
            b"default pmos-s10-prod-c08cce262.conf\n"
            b"timeout 5\n"
            b"console-mode max\n"
        )
        self.assertEqual(self.mod.rewrite_loader_conf(orig, "5"), expected)

    def test_preserves_comments_whitespace_crlf_and_non_utf8_bytes(self) -> None:
        orig = (
            b"# timeout 30 (comment must stay verbatim)\r\n"
            b"default   pmos-s10-prod.conf  \r\n"
            b"  timeout\t30\r\n"
            b"# trailing note \xff\xfe\n"
            b"console-mode   keep\n"
        )
        expected = (
            b"# timeout 30 (comment must stay verbatim)\r\n"
            b"default   pmos-s10-prod.conf  \r\n"
            b"  timeout 5\r\n"
            b"# trailing note \xff\xfe\n"
            b"console-mode   keep\n"
        )
        self.assertEqual(self.mod.rewrite_loader_conf(orig, "5"), expected)

    def test_appends_when_absent_with_trailing_newline(self) -> None:
        orig = b"default debian-s10.conf\nconsole-mode max\n"
        expected = b"default debian-s10.conf\nconsole-mode max\ntimeout 5\n"
        self.assertEqual(self.mod.rewrite_loader_conf(orig, "5"), expected)

    def test_appends_when_absent_without_trailing_newline(self) -> None:
        orig = b"default debian-s10.conf\nconsole-mode max"
        expected = b"default debian-s10.conf\nconsole-mode max\ntimeout 5\n"
        self.assertEqual(self.mod.rewrite_loader_conf(orig, "5"), expected)

    def test_collapses_duplicate_timeout_lines_in_place(self) -> None:
        orig = b"default a.conf\ntimeout 30\nconsole-mode max\ntimeout 10\n"
        expected = b"default a.conf\ntimeout 5\nconsole-mode max\n"
        self.assertEqual(self.mod.rewrite_loader_conf(orig, "5"), expected)

    def test_validate_timeout(self) -> None:
        self.assertEqual(self.mod.validate_timeout("0"), "0")
        self.assertEqual(self.mod.validate_timeout("5"), "5")
        self.assertEqual(self.mod.validate_timeout("30"), "30")
        for bad in (None, "", "-1", "05", "abc", "5\nfoo", "5 6", "999999"):
            with self.assertRaises(ValueError):
                self.mod.validate_timeout(bad)


class TestCliAndGuardrails(unittest.TestCase):
    def _setup_fake_boot(self, tmpdir: Path) -> dict[str, Path]:
        loader_dir = tmpdir / "boot" / "loader"
        entries_dir = loader_dir / "entries"
        entries_dir.mkdir(parents=True)

        loader_conf = loader_dir / "loader.conf"
        loader_conf.write_bytes(
            b"default pmos-s10-prod-c08cce262.conf\n"
            b"timeout 30\n"
            b"console-mode max\n"
        )
        var_path = tmpdir / "boot" / "ubootefi.var"
        var_path.write_bytes(b"UbEfiVa\x01dummy-protected-var")
        safemode = entries_dir / "safemode.conf"
        safemode.write_bytes(b"title Safemode\nlinux /vmlinuz\n")
        debian_entry = entries_dir / "debian-s10.conf"
        debian_entry.write_bytes(b"title Debian\nlinux /vmlinuz\n")

        return {
            "loader_conf": loader_conf,
            "var_path": var_path,
            "entries_dir": entries_dir,
            "safemode": safemode,
            "debian_entry": debian_entry,
        }

    def test_dry_run_prints_resulting_file_and_writes_nothing(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            paths = self._setup_fake_boot(Path(td))
            before_bytes = paths["loader_conf"].read_bytes()
            var_md5 = md5_file(paths["var_path"])
            safe_md5 = md5_file(paths["safemode"])
            deb_md5 = md5_file(paths["debian_entry"])

            proc = subprocess.run(
                [
                    sys.executable,
                    str(TOOL_PATH),
                    "--timeout",
                    "5",
                    "--loader-conf",
                    str(paths["loader_conf"]),
                    "--var",
                    str(paths["var_path"]),
                    "--entries-dir",
                    str(paths["entries_dir"]),
                    "--dry-run",
                ],
                capture_output=True,
                check=False,
            )
            self.assertEqual(proc.returncode, 0, proc.stderr.decode())
            self.assertEqual(
                proc.stdout,
                b"default pmos-s10-prod-c08cce262.conf\ntimeout 5\nconsole-mode max\n",
            )
            self.assertEqual(paths["loader_conf"].read_bytes(), before_bytes)
            backups = list(paths["loader_conf"].parent.glob("loader.conf.bak-*"))
            self.assertEqual(backups, [])
            self.assertEqual(md5_file(paths["var_path"]), var_md5)
            self.assertEqual(md5_file(paths["safemode"]), safe_md5)
            self.assertEqual(md5_file(paths["debian_entry"]), deb_md5)

    def test_write_creates_dated_backup_and_leaves_protected_files_untouched(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            paths = self._setup_fake_boot(Path(td))
            orig_bytes = paths["loader_conf"].read_bytes()
            var_md5 = md5_file(paths["var_path"])
            safe_md5 = md5_file(paths["safemode"])
            deb_md5 = md5_file(paths["debian_entry"])

            proc = subprocess.run(
                [
                    sys.executable,
                    str(TOOL_PATH),
                    "--timeout",
                    "5",
                    "--loader-conf",
                    str(paths["loader_conf"]),
                    "--var",
                    str(paths["var_path"]),
                    "--entries-dir",
                    str(paths["entries_dir"]),
                ],
                capture_output=True,
                check=False,
            )
            self.assertEqual(proc.returncode, 0, proc.stderr.decode())
            self.assertEqual(
                paths["loader_conf"].read_bytes(),
                b"default pmos-s10-prod-c08cce262.conf\ntimeout 5\nconsole-mode max\n",
            )
            backups = list(paths["loader_conf"].parent.glob("loader.conf.bak-*"))
            self.assertEqual(len(backups), 1)
            self.assertEqual(backups[0].read_bytes(), orig_bytes)
            self.assertEqual(md5_file(paths["var_path"]), var_md5)
            self.assertEqual(md5_file(paths["safemode"]), safe_md5)
            self.assertEqual(md5_file(paths["debian_entry"]), deb_md5)

    def test_refuses_protected_paths_and_symlinks(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            paths = self._setup_fake_boot(Path(td))
            symlink_target = paths["loader_conf"].parent / "loader.link.conf"
            symlink_target.symlink_to(paths["loader_conf"])

            for forbidden in (
                paths["var_path"],
                paths["safemode"],
                paths["debian_entry"],
                symlink_target,
                paths["loader_conf"].parent / "missing.conf",
            ):
                before_bytes = forbidden.read_bytes() if forbidden.is_file() else None
                proc = subprocess.run(
                    [
                        sys.executable,
                        str(TOOL_PATH),
                        "--timeout",
                        "5",
                        "--loader-conf",
                        str(forbidden),
                        "--var",
                        str(paths["var_path"]),
                        "--entries-dir",
                        str(paths["entries_dir"]),
                    ],
                    capture_output=True,
                    check=False,
                )
                self.assertEqual(proc.returncode, 2)
                if before_bytes is not None:
                    self.assertEqual(forbidden.read_bytes(), before_bytes)


if __name__ == "__main__":
    unittest.main(verbosity=2)
