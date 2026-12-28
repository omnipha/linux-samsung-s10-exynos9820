#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Synthetic unit tests for cp_boot polling and handshake helpers."""
import os
import struct
import tempfile
import unittest

import cp_boot


class Tests(unittest.TestCase):
    def _make_dbg(self, tmp):
        shm_path = os.path.join(tmp, 'shm')
        ctl_path = os.path.join(tmp, 'ctl')
        mbox_path = os.path.join(tmp, 'mbox')
        with open(shm_path, 'wb') as f:
            f.truncate(cp_boot.IPC_OFF + 0x200100)
        with open(ctl_path, 'wb') as f:
            pass
        with open(mbox_path, 'w', encoding='ascii') as f:
            f.write('00000000 00000000 00000000\n')
        return shm_path, ctl_path, mbox_path

    def test_wait_boot_ack_resends_if_cleared_and_reads_reply(self):
        with tempfile.TemporaryDirectory() as tmp:
            shm_path, ctl_path, _ = self._make_dbg(tmp)
            shm_fd = os.open(shm_path, os.O_RDWR)
            ctl_fd = os.open(ctl_path, os.O_WRONLY | os.O_APPEND)
            try:
                # Initially a2c_head=0 -> triggers resend after 50ms, then write reply.
                calls = [0]
                orig_sleep = cp_boot.time.sleep
                orig_mono = cp_boot.time.monotonic
                fake_t = [100.0]

                def fake_sleep(_s):
                    calls[0] += 1
                    fake_t[0] += 0.06
                    if calls[0] == 2:
                        # Simulate CP writing 0xa00d at c2a[0] and advancing pointers.
                        os.pwrite(shm_fd, cp_boot.BOOT_FRAME_HDR + struct.pack('<I', 0x0000a00d),
                                  cp_boot.RB_C2A_BASE)
                        os.pwrite(shm_fd, struct.pack('<4I', 8, 8, 8, 0), cp_boot.RB_PTRS_OFF)

                cp_boot.time.sleep = fake_sleep
                cp_boot.time.monotonic = lambda: fake_t[0]
                try:
                    ms = cp_boot.wait_boot_ack(
                        shm_fd, ctl_fd, 8, 0x0000a00d,
                        resend_cmd='send 0x900d', timeout=1.0, poll_s=0.001)
                finally:
                    cp_boot.time.sleep = orig_sleep
                    cp_boot.time.monotonic = orig_mono
                self.assertGreaterEqual(ms, 0.0)
                with open(ctl_path, 'rb') as f:
                    cmds = f.read().decode('ascii')
                self.assertIn('send 0x900d', cmds)
                self.assertIn('recv', cmds)
            finally:
                os.close(shm_fd)
                os.close(ctl_fd)

    def test_wait_boot_ack_rejects_wrong_code(self):
        with tempfile.TemporaryDirectory() as tmp:
            shm_path, ctl_path, _ = self._make_dbg(tmp)
            shm_fd = os.open(shm_path, os.O_RDWR)
            ctl_fd = os.open(ctl_path, os.O_WRONLY | os.O_APPEND)
            try:
                os.pwrite(shm_fd, cp_boot.BOOT_FRAME_HDR + struct.pack('<I', 0xdeadbeef),
                          cp_boot.RB_C2A_BASE)
                os.pwrite(shm_fd, struct.pack('<4I', 8, 8, 8, 0), cp_boot.RB_PTRS_OFF)
                with self.assertRaises(RuntimeError):
                    cp_boot.wait_boot_ack(shm_fd, ctl_fd, 8, 0x0000a00d, timeout=0.1)
            finally:
                os.close(shm_fd)
                os.close(ctl_fd)

    def test_wait_issr1_polls_until_target(self):
        with tempfile.TemporaryDirectory() as tmp:
            _, _, mbox_path = self._make_dbg(tmp)
            calls = [0]
            orig_sleep = cp_boot.time.sleep

            def fake_sleep(_s):
                calls[0] += 1
                if calls[0] == 2:
                    with open(mbox_path, 'w', encoding='ascii') as f:
                        f.write('000000c1 00010000 00000022\n')

            cp_boot.time.sleep = fake_sleep
            try:
                ms, mb = cp_boot.wait_issr1(mbox_path, timeout=1.0, poll_s=0.001)
            finally:
                cp_boot.time.sleep = orig_sleep
            self.assertGreaterEqual(ms, 0.0)
            self.assertEqual(mb, (0x000000c1, 0x00010000, 0x00000022))

    def test_run_sbd_sequence_writes_ctrl_clear_and_magic(self):
        with tempfile.TemporaryDirectory() as tmp:
            shm_path, ctl_path, mbox_path = self._make_dbg(tmp)
            with open(mbox_path, 'w', encoding='ascii') as f:
                f.write('000000c1 00010000 00000022\n')
            with open(shm_path, 'r+b') as f:
                f.seek(cp_boot.IPC_OFF)
                f.write(b'\xaa' * 0x400)

            orig_sleep = cp_boot.time.sleep
            calls = [0]

            def fake_sleep(_s):
                calls[0] += 1
                with open(ctl_path, 'rb') as f:
                    cmds = f.read().decode('ascii').splitlines()
                if 'irq 0xcd' in cmds:
                    with open(mbox_path, 'w', encoding='ascii') as f:
                        f.write('000000c8 00010000 00000022\n')

            cp_boot.time.sleep = fake_sleep
            try:
                logs = []
                cp_boot.run_sbd(dbg=tmp, settle_s=0.0, observe=False, log=logs.append)
            finally:
                cp_boot.time.sleep = orig_sleep

            with open(ctl_path, 'rb') as f:
                cmds = f.read().decode('ascii')
            self.assertEqual(
                cmds.splitlines(),
                ['mbrx', 'initsbd', 'irq 0xcd', 'magic', 'irq 0xc2', 'irq_on'])
            self.assertTrue(any('0x000000c8 phone_start' in line for line in logs))
            with open(shm_path, 'rb') as f:
                f.seek(cp_boot.IPC_OFF + 8)
                self.assertEqual(f.read(0x3f8), b'\x00' * 0x3f8)

    def test_run_sbd_times_out_without_phone_start(self):
        with tempfile.TemporaryDirectory() as tmp:
            _, ctl_path, mbox_path = self._make_dbg(tmp)
            with open(mbox_path, 'w', encoding='ascii') as f:
                f.write('000000c1 00010000 00000022\n')
            orig_sleep = cp_boot.time.sleep
            orig_mono = cp_boot.time.monotonic
            fake_t = [100.0]

            def fake_sleep(_s):
                fake_t[0] += 2.0

            cp_boot.time.sleep = fake_sleep
            cp_boot.time.monotonic = lambda: fake_t[0]
            try:
                with self.assertRaises(TimeoutError):
                    cp_boot.run_sbd(dbg=tmp, settle_s=0.0, observe=False, log=lambda _m: None)
            finally:
                cp_boot.time.sleep = orig_sleep
                cp_boot.time.monotonic = orig_mono

            with open(ctl_path, 'rb') as f:
                cmds = f.read().decode('ascii').splitlines()
            self.assertEqual(cmds, ['mbrx', 'initsbd', 'irq 0xcd'])

    def test_run_boot2_sequence(self):
        with tempfile.TemporaryDirectory() as tmp:
            shm_path, ctl_path, mbox_path = self._make_dbg(tmp)
            orig_loader = cp_boot._load_radio_fn
            orig_sleep = cp_boot.time.sleep
            cp_boot._load_radio_fn = lambda: (lambda **_kw: {1: 0x1ff0, 2: 0x263f030})
            polls = [0]

            def fake_sleep(_s):
                polls[0] += 1
                with open(ctl_path, 'rb') as f:
                    cmds = f.read().decode('ascii').splitlines()
                if 'send 0x9f00' in cmds:
                    with open(shm_path, 'r+b') as f:
                        f.seek(cp_boot.RB_C2A_BASE + 8)
                        f.write(cp_boot.BOOT_FRAME_HDR + struct.pack('<I', 0x0000af00))
                        f.seek(cp_boot.RB_PTRS_OFF)
                        f.write(struct.pack('<4I', 16, 16, 16, 8))
                    with open(mbox_path, 'w', encoding='ascii') as f:
                        f.write('000000c1 00010000 00000022\n')
                elif 'send 0x900d' in cmds:
                    with open(shm_path, 'r+b') as f:
                        f.seek(cp_boot.RB_C2A_BASE)
                        f.write(cp_boot.BOOT_FRAME_HDR + struct.pack('<I', 0x0000a00d))
                        f.seek(cp_boot.RB_PTRS_OFF)
                        f.write(struct.pack('<4I', 8, 8, 8, 0))

            cp_boot.time.sleep = fake_sleep
            try:
                logs = []
                cp_boot.run_boot2(dbg=tmp, log=logs.append)
            finally:
                cp_boot._load_radio_fn = orig_loader
                cp_boot.time.sleep = orig_sleep

            with open(ctl_path, 'rb') as f:
                cmds = f.read().decode('ascii').splitlines()
            self.assertEqual(
                cmds,
                ['mbox', 'zero', 'pktproc', 'ctrl', 'pwr', 'auth', 'cfg',
                 'send 0x900d', 'recv', 'send 0x9f00', 'recv', 'status'])
            with open(shm_path, 'rb') as f:
                f.seek(cp_boot.IPC_OFF)
                self.assertEqual(f.read(4), b'TOOB')

    def test_run_sbd_skips_reinit_and_arms_irq_when_magic_present(self):
        with tempfile.TemporaryDirectory() as tmp:
            shm_path, ctl_path, mbox_path = self._make_dbg(tmp)
            with open(mbox_path, 'w', encoding='ascii') as f:
                f.write('00000083 00010000 00000023\n')
            sentinel = b'\x5a' * 16
            with open(shm_path, 'r+b') as f:
                f.seek(cp_boot.IPC_OFF)
                f.write(cp_boot.SBD_MAGIC + sentinel)

            logs = []
            evt_missing = os.path.join(tmp, 'no-s10modem-evt')
            cp_boot.run_sbd(dbg=tmp, evt_path=evt_missing, log=logs.append)

            with open(ctl_path, 'rb') as f:
                cmds = f.read().decode('ascii').splitlines()
            self.assertEqual(cmds, ['irq_on'])
            with open(shm_path, 'rb') as f:
                f.seek(cp_boot.IPC_OFF + 8)
                self.assertEqual(f.read(16), sentinel)
            self.assertTrue(any('skipping initsbd' in line for line in logs))

    def test_ensure_irq_on_noop_when_evt_exists_and_writes_when_missing(self):
        with tempfile.TemporaryDirectory() as tmp:
            _, ctl_path, _ = self._make_dbg(tmp)
            evt_path = os.path.join(tmp, 's10modem-evt')
            with open(evt_path, 'wb'):
                pass

            self.assertFalse(cp_boot.ensure_irq_on(dbg=tmp, evt_path=evt_path, log=lambda _m: None))
            with open(ctl_path, 'rb') as f:
                self.assertEqual(f.read(), b'')

            os.unlink(evt_path)
            self.assertTrue(cp_boot.ensure_irq_on(dbg=tmp, evt_path=evt_path, log=lambda _m: None))
            with open(ctl_path, 'rb') as f:
                self.assertEqual(f.read().decode('ascii').splitlines(), ['irq_on'])


if __name__ == '__main__':
    unittest.main()
