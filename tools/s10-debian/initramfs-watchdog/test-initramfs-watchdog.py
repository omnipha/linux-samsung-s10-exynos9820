#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Offline tests for the beyond2lte initramfs S3C2410 watchdog hooks (#229)."""

from __future__ import annotations

import os
from pathlib import Path
import subprocess
import tempfile
import time
import unittest

HERE = Path(__file__).resolve().parent
START_HOOK = HERE / "hooks" / "00-s10-watchdog.sh"
CLEANUP_HOOK = HERE / "hooks-cleanup" / "99-s10-watchdog.sh"


class TestInitramfsWatchdogHooks(unittest.TestCase):
    def test_arms_s3c2410_watchdog_and_releases_cleanly(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sysfs = root / "sys_wdt"
            dev = root / "dev"
            run = root / "run"
            kmsg = root / "kmsg"
            args_log = root / "wdt_args.log"
            bin_dir = root / "bin"
            for d in (sysfs / "watchdog0", sysfs / "watchdog1", dev, run, bin_dir):
                d.mkdir(parents=True, exist_ok=True)
            kmsg.write_text("", encoding="utf-8")

            (sysfs / "watchdog1" / "identity").write_text("softdog\n", encoding="utf-8")
            (sysfs / "watchdog0" / "identity").write_text("S3C2410 Watchdog\n", encoding="utf-8")
            (dev / "watchdog0").write_text("", encoding="utf-8")
            (dev / "watchdog1").write_text("", encoding="utf-8")

            mock_wdt = bin_dir / "watchdog"
            mock_wdt.write_text(
                f"""#!/bin/sh
echo "$@" > "{args_log}"
(
    trap 'echo TERM > "{root}/stopped"; exit 0' TERM
    while :; do sleep 0.1; done
) >/dev/null 2>&1 &
echo $! > "{root}/bg.pid"
""",
                encoding="utf-8",
            )
            mock_wdt.chmod(0o755)

            mock_pidof = bin_dir / "pidof"
            mock_pidof.write_text(
                f'#!/bin/sh\ncat "{root}/bg.pid"\n',
                encoding="utf-8",
            )
            mock_pidof.chmod(0o755)

            env = os.environ.copy()
            env.update(
                {
                    "S10_WDT_SYSFS_DIR": str(sysfs),
                    "S10_WDT_DEV_DIR": str(dev),
                    "S10_WDT_PIDFILE": str(run / "wdt.pid"),
                    "S10_WDT_KMSG": str(kmsg),
                    "S10_WDT_BIN": str(mock_wdt),
                    "S10_WDT_PIDOF_BIN": str(mock_pidof),
                    "S10_WDT_ALLOW_NONCHAR": "1",
                }
            )

            proc = subprocess.run(["sh", str(START_HOOK)], env=env, check=False, capture_output=True, text=True)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(
                args_log.read_text(encoding="utf-8").strip(),
                f"-T 60 -t 10 {dev / 'watchdog0'}",
            )
            pid_file = run / "wdt.pid"
            self.assertTrue(pid_file.is_file())
            pid = int(pid_file.read_text(encoding="utf-8").strip())
            os.kill(pid, 0)

            kmsg_text = kmsg.read_text(encoding="utf-8")
            self.assertIn("S3C2410 watchdog armed from initramfs", kmsg_text)
            self.assertIn("timeout=60s", kmsg_text)

            # Re-running start hook while active should be idempotent.
            args_log.write_text("", encoding="utf-8")
            proc2 = subprocess.run(["sh", str(START_HOOK)], env=env, check=False, capture_output=True, text=True)
            self.assertEqual(proc2.returncode, 0, proc2.stderr)
            self.assertEqual(args_log.read_text(encoding="utf-8"), "")

            # Cleanup hook must stop the daemon cleanly and remove pidfile.
            proc3 = subprocess.run(["sh", str(CLEANUP_HOOK)], env=env, check=False, capture_output=True, text=True)
            self.assertEqual(proc3.returncode, 0, proc3.stderr)
            self.assertFalse(pid_file.exists())
            self.assertEqual((root / "stopped").read_text(encoding="utf-8").strip(), "TERM")

            # Process should already be gone.
            time.sleep(0.05)
            with self.assertRaises(ProcessLookupError):
                os.kill(pid, 0)
            self.assertIn("S3C2410 watchdog released before switch_root", kmsg.read_text(encoding="utf-8"))

    def test_missing_watchdog_device_is_nonfatal(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            kmsg = root / "kmsg"
            kmsg.write_text("", encoding="utf-8")
            env = os.environ.copy()
            env.update(
                {
                    "S10_WDT_SYSFS_DIR": str(root / "missing_sys"),
                    "S10_WDT_DEV_DIR": str(root / "missing_dev"),
                    "S10_WDT_PIDFILE": str(root / "wdt.pid"),
                    "S10_WDT_KMSG": str(kmsg),
                }
            )
            proc = subprocess.run(["sh", str(START_HOOK)], env=env, check=False, capture_output=True, text=True)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIn("not found; skipping", kmsg.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
