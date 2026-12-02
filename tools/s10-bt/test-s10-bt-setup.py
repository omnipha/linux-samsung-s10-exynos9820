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

    def __init__(self, initial_le: bytes, powered: bool = False, transient_reads: int = 0):
        self.bdaddr_le = initial_le
        self.powered = powered
        self.transient_reads = transient_reads
        self.set_addr_calls = []
        self.set_power_calls = []

    def read_info(self, index: int, allow_transient: bool = False):
        if self.transient_reads > 0:
            self.transient_reads -= 1
            if allow_transient:
                return None
            raise RuntimeError("MGMT_OP_READ_INFO failed (status=0x11)")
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
        self.bdaddr_le = bdaddr_le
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


if __name__ == "__main__":
    unittest.main(verbosity=2)
