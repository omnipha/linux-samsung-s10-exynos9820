#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Offline unit tests for tools/s10-bt/s10-bt-setup.py (no root, no hardware)."""

import importlib.util
import io
import os
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout

SCRIPT_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "s10-bt-setup.py")
spec = importlib.util.spec_from_file_location("s10_bt_setup", SCRIPT_PATH)
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)


class FakeMgmt:
    """In-memory mock of MgmtClient for unit testing."""

    def __init__(
        self,
        initial_le: bytes,
        powered: bool = False,
        transient_reads: int = 0,
        set_addr_status: int = 0,
        auto_power_on_on_set_addr: bool = False,
        auto_off_reads: int = 0,
    ):
        self.bdaddr_le = initial_le
        self.powered = powered
        self.transient_reads = transient_reads
        self.set_addr_status = set_addr_status
        self.auto_power_on_on_set_addr = auto_power_on_on_set_addr
        self.auto_off_reads = auto_off_reads
        self.read_info_calls = 0
        self.set_addr_calls = []
        self.set_power_calls = []

    def __enter__(self):
        return self

    def __exit__(self, *args):
        pass

    def read_info(self, index: int, allow_transient: bool = False):
        self.read_info_calls += 1
        if self.transient_reads > 0:
            self.transient_reads -= 1
            if allow_transient:
                return None
            raise RuntimeError("MGMT_OP_READ_INFO failed (status=0x11)")
        if self.powered and self.auto_off_reads > 0:
            self.auto_off_reads -= 1
            if self.auto_off_reads == 0:
                self.powered = False
        return {
            "bdaddr_le": self.bdaddr_le,
            "version": 9,
            "manufacturer": 0x000F,
            "supported_settings": 0x0000FFFF,
            "current_settings": 1 if self.powered else 0,
            "powered": self.powered,
        }

    def set_powered(self, index: int, powered: bool) -> int:
        self.set_power_calls.append((index, powered))
        self.powered = powered
        return 0

    def set_public_address(self, index: int, bdaddr_le: bytes) -> int:
        if self.powered:
            return 0x0B  # MGMT_STATUS_REJECTED when powered
        self.set_addr_calls.append((index, bdaddr_le))
        if self.set_addr_status != 0:
            return self.set_addr_status
        self.bdaddr_le = bdaddr_le
        if self.auto_power_on_on_set_addr:
            self.powered = True
        return 0


class TestS10BtSetup(unittest.TestCase):
    # Synthetic locally-administered test address (RFC/IEEE documentation-safe)
    TEST_ADDR = "02:11:22:33:44:55"
    TEST_ADDR_LE = bytes([0x55, 0x44, 0x33, 0x22, 0x11, 0x02])
    BCM4375_DEF_LE = bytes([0xAC, 0x1F, 0x00, 0xB1, 0x75, 0x43])

    def test_parse_valid_and_endianness(self):
        le = mod.parse_bdaddr_ascii(self.TEST_ADDR)
        self.assertEqual(le, self.TEST_ADDR_LE)
        self.assertEqual(mod.bdaddr_le_to_canonical(le), self.TEST_ADDR)
        self.assertEqual(mod.classify_bdaddr_le(le), "valid-unicast-local")

    def test_parse_valid_global_unicast(self):
        le = mod.parse_bdaddr_ascii("00:11:22:33:44:55")
        self.assertEqual(le, bytes([0x55, 0x44, 0x33, 0x22, 0x11, 0x00]))
        self.assertEqual(mod.classify_bdaddr_le(le), "valid-unicast-global")

    def test_reject_defaults_and_invalid(self):
        bad = [
            "",
            "not-a-mac",
            "00:00:00:00:00:00",
            "FF:FF:FF:FF:FF:FF",
            "AA:AA:AA:AA:AA:AA",
            "43:75:B1:00:1F:AC",
            "43:45:C5:00:1F:AC",
            "01:11:22:33:44:55",  # multicast bit set
            "02:11:22:33:44",     # too short
        ]
        for addr in bad:
            with self.assertRaises(ValueError, msg=f"should reject {addr!r}") as ctx:
                mod.parse_bdaddr_ascii(addr)
            # Ensure error message never leaks the rejected address
            if len(addr) == 17:
                self.assertNotIn(addr.upper(), str(ctx.exception).upper())

    def test_classify_bcm4375_default(self):
        self.assertEqual(mod.classify_bdaddr_le(self.BCM4375_DEF_LE), "bcm4375b1-default")
        self.assertTrue(mod.is_default_bdaddr_le(self.BCM4375_DEF_LE))
        self.assertFalse(mod.is_default_bdaddr_le(self.TEST_ADDR_LE))

    def test_apply_from_default_when_powered(self):
        mgmt = FakeMgmt(self.BCM4375_DEF_LE, powered=True)
        res = mod.apply_public_bdaddr(mgmt, 0, self.TEST_ADDR_LE, poll_interval=0.01)
        self.assertTrue(res["read"])
        self.assertTrue(res["changed"])
        self.assertFalse(res["before_eq_after"])
        self.assertTrue(res["matches_target"])
        self.assertEqual(res["before_class"], "bcm4375b1-default")
        self.assertEqual(res["after_class"], "valid-unicast-local")
        self.assertEqual(mgmt.set_power_calls, [(0, False), (0, True)])
        self.assertEqual(mgmt.set_addr_calls, [(0, self.TEST_ADDR_LE)])

    def test_apply_idempotent_when_already_matching(self):
        mgmt = FakeMgmt(self.TEST_ADDR_LE, powered=True)
        res = mod.apply_public_bdaddr(mgmt, 0, self.TEST_ADDR_LE, poll_interval=0.01)
        self.assertTrue(res["read"])
        self.assertFalse(res["changed"])
        self.assertTrue(res["before_eq_after"])
        self.assertTrue(res["matches_target"])
        self.assertEqual(mgmt.set_power_calls, [])
        self.assertEqual(mgmt.set_addr_calls, [])

    def test_apply_tolerates_transient_hci_config(self):
        mgmt = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=2)
        res = mod.apply_public_bdaddr(mgmt, 0, self.TEST_ADDR_LE, poll_interval=0.01)
        self.assertTrue(res["read"])
        self.assertTrue(res["changed"])
        self.assertTrue(res["matches_target"])
        self.assertEqual(mgmt.set_addr_calls, [(0, self.TEST_ADDR_LE)])

    def test_apply_retries_until_controller_answers(self):
        """Regression: BCM4375B1 power cycle after patchram takes ~19 s, so the
        post-SET_PUBLIC_ADDRESS readback window must tolerate a long gap where
        MGMT reports the index as transient/unavailable."""
        mgmt = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=60)
        res = mod.apply_public_bdaddr(
            mgmt, 0, self.TEST_ADDR_LE, poll_interval=0.01, attempt_timeout=2.0, attempts=1
        )
        self.assertTrue(res["read"])
        self.assertTrue(res["matches_target"])
        self.assertEqual(mgmt.set_addr_calls, [(0, self.TEST_ADDR_LE)])

    def test_apply_retry_succeeds_on_second_attempt(self):
        """Second attempt must re-read the (unchanged) controller address and
        then apply the target instead of failing the whole unit."""
        mgmt = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=10_000)
        original_sleep = mod.time.sleep
        sleeps = []

        def fake_sleep(seconds):
            sleeps.append(seconds)
            # Simulate the controller coming back after the first retry wait.
            mgmt.transient_reads = 0

        mod.time.sleep = fake_sleep
        try:
            res = mod.apply_public_bdaddr(
                mgmt, 0, self.TEST_ADDR_LE, poll_interval=0.01, attempt_timeout=0.05, attempts=2
            )
        finally:
            mod.time.sleep = original_sleep
        self.assertTrue(res["read"])
        self.assertTrue(res["matches_target"])
        self.assertEqual(mgmt.set_addr_calls, [(0, self.TEST_ADDR_LE)])
        self.assertGreaterEqual(len(sleeps), 1)

    def test_mock_sysfs_discovery_and_redaction(self):
        with tempfile.TemporaryDirectory() as tmp:
            sysfs = os.path.join(tmp, "sys")
            dbgfs = os.path.join(tmp, "debug")
            fwdir = os.path.join(tmp, "fw")
            serdev_dir = os.path.join(sysfs, "bus", "serial", "devices", "serial0-0")
            os.makedirs(os.path.join(serdev_dir, "bluetooth", "hci0"))
            with open(os.path.join(serdev_dir, "uevent"), "w", encoding="ascii") as f:
                f.write("DRIVER=hci_uart_bcm\nOF_COMPATIBLE_0=brcm,bcm4329-bt\n")

            os.makedirs(os.path.join(dbgfs, "bluetooth", "hci0"))
            with open(os.path.join(dbgfs, "bluetooth", "hci0", "hci_revision"), "w", encoding="ascii") as f:
                f.write("173\n")

            os.makedirs(fwdir)
            with open(os.path.join(fwdir, "BCM4362A2.samsung,beyond2lte.hcd"), "wb") as f:
                f.write(b"\x01\x02\x03\x04")

            bdfile = os.path.join(tmp, "bdaddr")
            with open(bdfile, "w", encoding="ascii") as f:
                f.write(self.TEST_ADDR + "\n")

            self.assertEqual(mod.find_serdev(sysfs), "serial0-0")
            self.assertEqual(mod.find_hci("serial0-0", sysfs), "hci0")
            self.assertEqual(mod.read_hci_revision("hci0", dbgfs), 173)
            self.assertTrue(mod.find_firmware(fwdir).endswith("BCM4362A2.samsung,beyond2lte.hcd"))

            # Run --status and ensure TEST_ADDR NEVER appears in output
            out = io.StringIO()
            err_buf = io.StringIO()
            orig_mgmt = mod.MgmtClient
            try:
                class _Ctx(FakeMgmt):
                    def __enter__(self):
                        return self
                    def __exit__(self, *a):
                        pass

                mod.MgmtClient = lambda: _Ctx(self.TEST_ADDR_LE, powered=True)
                with redirect_stdout(out), redirect_stderr(err_buf):
                    rc = mod.main([
                        "--status",
                        "--sysfs-root", sysfs,
                        "--debugfs-root", dbgfs,
                        "--fw-dirs", fwdir,
                        "--bdaddr-file", bdfile,
                    ])
            finally:
                mod.MgmtClient = orig_mgmt

            self.assertEqual(rc, 0)
            combined = out.getvalue() + err_buf.getvalue()
            self.assertIn("serdev=serial0-0", combined)
            self.assertIn("hci_revision=173", combined)
            self.assertIn("patched=yes", combined)
            self.assertIn("bdaddr_matches_file=yes", combined)
            self.assertNotIn(self.TEST_ADDR.upper(), combined.upper())
            self.assertNotIn("55:44:33", combined.upper())

    def _make_mock_env(self, tmp: str, hci_revision: int = 173, with_fw: bool = True):
        sysfs = os.path.join(tmp, "sys")
        dbgfs = os.path.join(tmp, "debug")
        fwdir = os.path.join(tmp, "fw")
        serdev_dir = os.path.join(sysfs, "bus", "serial", "devices", "serial0-0")
        os.makedirs(os.path.join(serdev_dir, "bluetooth", "hci0"))
        with open(os.path.join(serdev_dir, "uevent"), "w", encoding="ascii") as f:
            f.write("DRIVER=hci_uart_bcm\nOF_COMPATIBLE_0=brcm,bcm4329-bt\n")

        os.makedirs(os.path.join(dbgfs, "bluetooth", "hci0"))
        with open(os.path.join(dbgfs, "bluetooth", "hci0", "hci_revision"), "w", encoding="ascii") as f:
            f.write(f"{hci_revision}\n")

        os.makedirs(fwdir)
        if with_fw:
            with open(os.path.join(fwdir, "BCM4362A2.samsung,beyond2lte.hcd"), "wb") as f:
                f.write(b"\x01\x02\x03\x04")

        bdfile = os.path.join(tmp, "bdaddr")
        with open(bdfile, "w", encoding="ascii") as f:
            f.write(self.TEST_ADDR + "\n")

        lockfile = os.path.join(tmp, "s10-bt-setup.lock")
        return sysfs, dbgfs, fwdir, bdfile, lockfile

    def _run_main_patched(self, argv, mgmt_factory, rebind_fn, lockfile: str, fast: bool = True):
        out = io.StringIO()
        err_buf = io.StringIO()
        orig_mgmt = mod.MgmtClient
        orig_rebind = mod.rebind_serdev
        orig_timeout = mod.DEFAULT_ATTEMPT_TIMEOUT
        orig_poll = mod.DEFAULT_POLL_INTERVAL
        orig_lock = os.environ.get("BT_LOCK_FILE")
        os.environ["BT_LOCK_FILE"] = lockfile
        mod.MgmtClient = mgmt_factory
        mod.rebind_serdev = rebind_fn
        if fast:
            mod.DEFAULT_ATTEMPT_TIMEOUT = 0.02
            mod.DEFAULT_POLL_INTERVAL = 0.005
        try:
            with redirect_stdout(out), redirect_stderr(err_buf):
                rc = mod.main(argv)
        finally:
            mod.MgmtClient = orig_mgmt
            mod.rebind_serdev = orig_rebind
            mod.DEFAULT_ATTEMPT_TIMEOUT = orig_timeout
            mod.DEFAULT_POLL_INTERVAL = orig_poll
            if orig_lock is None:
                os.environ.pop("BT_LOCK_FILE", None)
            else:
                os.environ["BT_LOCK_FILE"] = orig_lock
        return rc, out.getvalue(), err_buf.getvalue()

    def test_normal_path_does_not_trigger_fallback_rebind(self):
        """Normal first-attempt success must preserve existing behavior with zero rebinds."""
        with tempfile.TemporaryDirectory() as tmp:
            sysfs, dbgfs, fwdir, bdfile, lockfile = self._make_mock_env(tmp, hci_revision=173)
            rebind_calls = []
            mgmt = FakeMgmt(self.BCM4375_DEF_LE, powered=False)

            def fake_rebind(*a, **kw):
                rebind_calls.append((a, kw))
                return "hci0", 173

            rc, stdout, stderr = self._run_main_patched(
                [
                    "--sysfs-root", sysfs,
                    "--debugfs-root", dbgfs,
                    "--fw-dirs", fwdir,
                    "--bdaddr-file", bdfile,
                ],
                mgmt_factory=lambda: mgmt,
                rebind_fn=fake_rebind,
                lockfile=lockfile,
            )

        self.assertEqual(rc, 0)
        self.assertEqual(len(rebind_calls), 0)
        self.assertEqual(mgmt.set_addr_calls, [(0, self.TEST_ADDR_LE)])
        self.assertIn("matches_target=yes", stdout)
        self.assertNotIn("falling back to serdev rebind", stdout + stderr)
        self.assertNotIn(self.TEST_ADDR.upper(), (stdout + stderr).upper())

    def test_fallback_rebind_recovers_after_patched_mgmt_unavailable(self):
        """Regression (#19 Phase 2): when MGMT stays 0x11 through all retries,
        Step 3 runs one serdev rebind and applies BD_ADDR on the fresh MGMT client."""
        with tempfile.TemporaryDirectory() as tmp:
            sysfs, dbgfs, fwdir, bdfile, lockfile = self._make_mock_env(tmp, hci_revision=173)
            rebind_calls = []
            stuck_mgmt = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=100_000)
            recovered_mgmt = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=1)
            clients = [stuck_mgmt, recovered_mgmt]

            def fake_mgmt():
                return clients.pop(0)

            def fake_rebind(serdev, **kw):
                rebind_calls.append((serdev, kw))
                return "hci0", 173

            rc, stdout, stderr = self._run_main_patched(
                [
                    "--sysfs-root", sysfs,
                    "--debugfs-root", dbgfs,
                    "--fw-dirs", fwdir,
                    "--bdaddr-file", bdfile,
                ],
                mgmt_factory=fake_mgmt,
                rebind_fn=fake_rebind,
                lockfile=lockfile,
            )

        self.assertEqual(rc, 0)
        self.assertEqual(len(rebind_calls), 1)
        self.assertEqual(rebind_calls[0][0], "serial0-0")
        self.assertEqual(stuck_mgmt.set_addr_calls, [])
        self.assertEqual(recovered_mgmt.set_addr_calls, [(0, self.TEST_ADDR_LE)])
        self.assertIn("falling back to serdev rebind on serial0-0", stdout)
        self.assertIn("fallback rebind ready: hci0 on serial0-0 (hci_revision=173)", stdout)
        self.assertIn("class=bcm4375b1-default->valid-unicast-local", stdout)
        self.assertNotIn(self.TEST_ADDR.upper(), (stdout + stderr).upper())

    def test_fallback_rebind_recovers_after_boot_rebind_and_mgmt_unavailable(self):
        """Exact 04:25Z boot sequence: rev=0 triggers Step 1 rebind, MGMT stays 0x11
        across all 3 attempts, Step 3 triggers one fallback rebind and succeeds."""
        with tempfile.TemporaryDirectory() as tmp:
            sysfs, dbgfs, fwdir, bdfile, lockfile = self._make_mock_env(tmp, hci_revision=0)
            rebind_calls = []
            stuck_mgmt = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=100_000)
            recovered_mgmt = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=0)
            clients = [stuck_mgmt, recovered_mgmt]

            def fake_mgmt():
                return clients.pop(0)

            def fake_rebind(serdev, **kw):
                rebind_calls.append((serdev, kw))
                return "hci0", 173

            rc, stdout, stderr = self._run_main_patched(
                [
                    "--sysfs-root", sysfs,
                    "--debugfs-root", dbgfs,
                    "--fw-dirs", fwdir,
                    "--bdaddr-file", bdfile,
                ],
                mgmt_factory=fake_mgmt,
                rebind_fn=fake_rebind,
                lockfile=lockfile,
            )

        self.assertEqual(rc, 0)
        # Step 1 initial patchram rebind + Step 3 fallback rebind
        self.assertEqual(len(rebind_calls), 2)
        self.assertEqual(recovered_mgmt.set_addr_calls, [(0, self.TEST_ADDR_LE)])
        self.assertIn("matches_target=yes", stdout)
        self.assertNotIn(self.TEST_ADDR.upper(), (stdout + stderr).upper())

    def test_no_rebind_flag_disables_fallback_rebind(self):
        with tempfile.TemporaryDirectory() as tmp:
            sysfs, dbgfs, fwdir, bdfile, lockfile = self._make_mock_env(tmp, hci_revision=173)
            rebind_calls = []
            stuck_mgmt = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=100_000)

            def fake_rebind(*a, **kw):
                rebind_calls.append((a, kw))
                return "hci0", 173

            rc, stdout, stderr = self._run_main_patched(
                [
                    "--no-rebind",
                    "--sysfs-root", sysfs,
                    "--debugfs-root", dbgfs,
                    "--fw-dirs", fwdir,
                    "--bdaddr-file", bdfile,
                ],
                mgmt_factory=lambda: stuck_mgmt,
                rebind_fn=fake_rebind,
                lockfile=lockfile,
            )

        self.assertEqual(rc, 1)
        self.assertEqual(len(rebind_calls), 0)
        self.assertIn("--no-rebind", stderr)

    def test_missing_firmware_refuses_fallback_unbind(self):
        with tempfile.TemporaryDirectory() as tmp:
            sysfs, dbgfs, fwdir, bdfile, lockfile = self._make_mock_env(
                tmp, hci_revision=173, with_fw=False
            )
            rebind_calls = []
            stuck_mgmt = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=100_000)

            def fake_rebind(*a, **kw):
                rebind_calls.append((a, kw))
                return "hci0", 173

            rc, stdout, stderr = self._run_main_patched(
                [
                    "--sysfs-root", sysfs,
                    "--debugfs-root", dbgfs,
                    "--fw-dirs", fwdir,
                    "--bdaddr-file", bdfile,
                ],
                mgmt_factory=lambda: stuck_mgmt,
                rebind_fn=fake_rebind,
                lockfile=lockfile,
            )

        self.assertEqual(rc, 1)
        self.assertEqual(len(rebind_calls), 0)
        self.assertIn("refusing fallback unbind", stderr)

    def test_non_unavailable_mgmt_error_does_not_trigger_fallback(self):
        """A hard MGMT rejection (not index-unavailable) must not trigger serdev rebind."""
        with tempfile.TemporaryDirectory() as tmp:
            sysfs, dbgfs, fwdir, bdfile, lockfile = self._make_mock_env(tmp, hci_revision=173)
            rebind_calls = []
            rejected_mgmt = FakeMgmt(
                self.BCM4375_DEF_LE, powered=False, transient_reads=0, set_addr_status=0x03
            )

            def fake_rebind(*a, **kw):
                rebind_calls.append((a, kw))
                return "hci0", 173

            rc, stdout, stderr = self._run_main_patched(
                [
                    "--sysfs-root", sysfs,
                    "--debugfs-root", dbgfs,
                    "--fw-dirs", fwdir,
                    "--bdaddr-file", bdfile,
                ],
                mgmt_factory=lambda: rejected_mgmt,
                rebind_fn=fake_rebind,
                lockfile=lockfile,
            )

        self.assertEqual(rc, 1)
        self.assertEqual(len(rebind_calls), 0)
        self.assertIn("status=0x03", stderr)

    def test_fallback_rebind_is_one_shot_and_fails_cleanly(self):
        """If MGMT remains unavailable even after the fallback rebind, exit 1 without recursing."""
        with tempfile.TemporaryDirectory() as tmp:
            sysfs, dbgfs, fwdir, bdfile, lockfile = self._make_mock_env(tmp, hci_revision=173)
            rebind_calls = []
            still_stuck = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=100_000)

            def fake_rebind(serdev, **kw):
                rebind_calls.append((serdev, kw))
                return "hci0", 173

            rc, stdout, stderr = self._run_main_patched(
                [
                    "--sysfs-root", sysfs,
                    "--debugfs-root", dbgfs,
                    "--fw-dirs", fwdir,
                    "--bdaddr-file", bdfile,
                ],
                mgmt_factory=lambda: still_stuck,
                rebind_fn=fake_rebind,
                lockfile=lockfile,
            )

        self.assertEqual(rc, 1)
        self.assertEqual(len(rebind_calls), 1)
        self.assertIn("after fallback rebind", stderr)

    def test_timeout_budget_stays_below_unit_limit(self):
        """With production timeouts (45 s attempts, 60 s rebind, 540 s budget),
        both recovery and worst-case failure must stay strictly below TimeoutStartSec=600."""
        with tempfile.TemporaryDirectory() as tmp:
            sysfs, dbgfs, fwdir, bdfile, lockfile = self._make_mock_env(tmp, hci_revision=0)
            clock = [1000.0]

            def fake_monotonic():
                return clock[0]

            def fake_sleep(seconds):
                clock[0] += max(0.0, seconds)

            orig_monotonic = mod.time.monotonic
            orig_sleep = mod.time.sleep
            mod.time.monotonic = fake_monotonic
            mod.time.sleep = fake_sleep
            try:
                # Case A: worst-case total failure (Step 1 71s + Step 2 3x45s + Step 3 71s + 2x45s)
                start_a = clock[0]
                rebind_calls_a = []
                always_stuck = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=10_000_000)

                def slow_rebind(serdev, **kw):
                    rebind_calls_a.append(kw["timeout"])
                    # Simulate worst-case unbind (11s) + full bind timeout
                    clock[0] += 11.0 + kw["timeout"]
                    return "hci0", 173

                rc_a, _, _ = self._run_main_patched(
                    [
                        "--sysfs-root", sysfs,
                        "--debugfs-root", dbgfs,
                        "--fw-dirs", fwdir,
                        "--bdaddr-file", bdfile,
                    ],
                    mgmt_factory=lambda: always_stuck,
                    rebind_fn=slow_rebind,
                    lockfile=lockfile,
                    fast=False,
                )
                elapsed_a = clock[0] - start_a

                # Case B: realistic 04:25Z stuck-MGMT boot recovered by Step 3 fallback
                start_b = clock[0]
                rebind_calls_b = []
                stuck_b = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=10_000_000)
                # 19 s post-rebind settle at 0.25 s poll = 76 transient reads
                recovered_b = FakeMgmt(self.BCM4375_DEF_LE, powered=False, transient_reads=76)
                clients_b = [stuck_b, recovered_b]

                def realistic_rebind(serdev, **kw):
                    rebind_calls_b.append(kw["timeout"])
                    clock[0] += 21.0
                    return "hci0", 173

                rc_b, stdout_b, _ = self._run_main_patched(
                    [
                        "--sysfs-root", sysfs,
                        "--debugfs-root", dbgfs,
                        "--fw-dirs", fwdir,
                        "--bdaddr-file", bdfile,
                    ],
                    mgmt_factory=lambda: clients_b.pop(0),
                    rebind_fn=realistic_rebind,
                    lockfile=lockfile,
                    fast=False,
                )
                elapsed_b = clock[0] - start_b
            finally:
                mod.time.monotonic = orig_monotonic
                mod.time.sleep = orig_sleep

        # Worst-case total failure stays within 540 s budget (< 600 s unit timeout)
        self.assertEqual(rc_a, 1)
        self.assertEqual(len(rebind_calls_a), 2)
        self.assertLessEqual(elapsed_a, 540.5)
        self.assertLess(elapsed_a, 600.0)

        # Realistic 04:25Z boot + fallback recovery completes in ~286 s (< 325 s)
        self.assertEqual(rc_b, 0)
        self.assertEqual(len(rebind_calls_b), 2)
        self.assertIn("matches_target=yes", stdout_b)
        self.assertLess(elapsed_b, 325.0)

    def test_waits_for_async_hci_registration_without_rebind(self):
        """When modular hci_uart_bcm is bound and registering hci0, wait instead of rebinding."""
        import threading
        import time

        with tempfile.TemporaryDirectory() as tmp:
            sysfs, dbgfs, fwdir, bdfile, lockfile = self._make_mock_env(tmp, hci_revision=173)
            hci_dir = os.path.join(sysfs, "bus", "serial", "devices", "serial0-0", "bluetooth", "hci0")
            os.rmdir(hci_dir)
            bound_link = os.path.join(sysfs, "bus", "serial", "drivers", "hci_uart_bcm", "serial0-0")
            os.makedirs(bound_link)

            def appear():
                time.sleep(0.03)
                os.makedirs(hci_dir, exist_ok=True)

            t = threading.Thread(target=appear, daemon=True)
            t.start()
            rebind_calls = []
            mgmt = FakeMgmt(self.BCM4375_DEF_LE, powered=False)
            orig_wait = mod.DEFAULT_HCI_WAIT_TIMEOUT
            mod.DEFAULT_HCI_WAIT_TIMEOUT = 1.0
            try:
                rc, stdout, stderr = self._run_main_patched(
                    [
                        "--sysfs-root", sysfs,
                        "--debugfs-root", dbgfs,
                        "--fw-dirs", fwdir,
                        "--bdaddr-file", bdfile,
                    ],
                    mgmt_factory=lambda: mgmt,
                    rebind_fn=lambda *a, **kw: rebind_calls.append(a) or ("hci0", 173),
                    lockfile=lockfile,
                )
            finally:
                mod.DEFAULT_HCI_WAIT_TIMEOUT = orig_wait
                t.join(timeout=1.0)

        self.assertEqual(rc, 0, stderr)
        self.assertEqual(rebind_calls, [])
        self.assertIn("already patched (hci_revision=173); skipping rebind", stdout)
        self.assertIn("matches_target=yes", stdout)

    def test_apply_does_not_wait_for_hci_auto_off_by_default(self):
        mgmt = FakeMgmt(
            self.BCM4375_DEF_LE,
            powered=False,
            auto_power_on_on_set_addr=True,
            auto_off_reads=5,
        )
        res = mod.apply_public_bdaddr(mgmt, 0, self.TEST_ADDR_LE, poll_interval=0.01)
        self.assertTrue(res["matches_target"])
        self.assertTrue(res["powered"])
        # Initial read + single readback after set_public_address; no auto-off polling loop.
        self.assertEqual(mgmt.read_info_calls, 2)

    def test_apply_waits_for_hci_auto_off_when_requested(self):
        mgmt = FakeMgmt(
            self.BCM4375_DEF_LE,
            powered=False,
            auto_power_on_on_set_addr=True,
            auto_off_reads=3,
        )
        res = mod.apply_public_bdaddr(
            mgmt, 0, self.TEST_ADDR_LE, poll_interval=0.005, wait_auto_off=0.5
        )
        self.assertTrue(res["matches_target"])
        self.assertFalse(res["powered"])
        self.assertEqual(mgmt.read_info_calls, 4)


if __name__ == "__main__":
    unittest.main(verbosity=2)
