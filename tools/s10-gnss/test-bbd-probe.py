#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""
Unit tests for tools/s10-gnss/s10-bbd-probe.py.

Covers:
  - Stock Broadcom BBD golden frame vectors (bcm_gps_regs.c, bbd_rpc_lh.c)
  - CRC-8 table, nibble-swap, byte stuffing/unstuffing, XON/XOFF stripping
  - Extended payload size (>255 B) and extended 16-bit flags
  - RPC 1-byte and 2-byte varint encoding/decoding and VersionResponse parsing
  - Live PTY mock ROM tests:
      * full autobaud + SeqId sync + reliable GetVersion -> VersionResponse
      * fragmented/trickled bytes with leading garbage and stuffed 0xB0/0x11/0x13
      * sync timeout (silent ROM) respecting strict hard deadline
      * version timeout (syncs, then goes silent on GetVersion)
      * remote-initiated SeqIdRequest handling
      * CLI --json invocation against PTY mock
  - Sysfs non-looping single-write guard (never loops on 0-byte or short write)
"""

import importlib.util
import json
import os
import select
import struct
import subprocess
import sys
import tempfile
import threading
import time
import tty
import unittest
from pathlib import Path
from unittest import mock

PROBE_PATH = Path(__file__).resolve().parent / "s10-bbd-probe.py"
spec = importlib.util.spec_from_file_location("s10_bbd_probe", str(PROBE_PATH))
assert spec is not None and spec.loader is not None
probe = importlib.util.module_from_spec(spec)
sys.modules["s10_bbd_probe"] = probe
spec.loader.exec_module(probe)


# Golden vectors from Stock LineageOS/android_kernel_samsung_exynos9820 @ 4bcfb0263b21:
#   drivers/sensorhub/brcm/bbdpl/bcm_gps_regs.c lines 71 & 76
STOCK_SYNC_REQ_HEX = "b0000002800300000001b1b001"
STOCK_SYNC_RESP_HEX = "b000000880010001010000ff0000ff43b001"

#   drivers/sensorhub/brcm/bbdpl/bbd_rpc_lh.c lines 682-684 (FW4773-368 sample1,
#   prefixed with 2 leading garbage bytes 0x00 0x2e)
STOCK_SAMPLE1_HEX = (
    "002eb0008526002124220002001e00370ed300cbff5000de005600c7ff02000000"
    "370090fe18ffb74602000000b2b001"
)


class MockBcm4775Rom:
    """In-process BCM47752 ROM protocol mock attached to a PTY master fd."""

    def __init__(
        self,
        asic_version: int = 0x034775B0,
        rom_version: int = 0x00010203,
        patch_level: int = 0,
        answer_sync: bool = True,
        answer_version: bool = True,
        send_reliable_version: bool = True,
        leading_garbage: bytes = b"",
        trickle_bytes: int = 0,
        initiate_remote_sync: bool = False,
        extra_version_tail: bytes = b"",
    ) -> None:
        self.master_fd, self.slave_fd = os.openpty()
        tty.setraw(self.master_fd)
        tty.setraw(self.slave_fd)
        self.slave_path = os.ttyname(self.slave_fd)

        self.asic_version = asic_version
        self.rom_version = rom_version
        self.patch_level = patch_level
        self.answer_sync = answer_sync
        self.answer_version = answer_version
        self.send_reliable_version = send_reliable_version
        self.leading_garbage = leading_garbage
        self.trickle_bytes = trickle_bytes
        self.initiate_remote_sync = initiate_remote_sync
        self.extra_version_tail = extra_version_tail

        self.decoder = probe.BbdStreamDecoder()
        self.raw_rx = bytearray()
        self.frames_rx = []
        self.rom_tx_seq = 0
        self.rom_tx_rel = 0
        self.rom_last_rx_rel = 0xFF
        self.saw_autobaud = False
        self.saw_rel_ack_for_version = False
        self.version_rel_seq = None
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._loop, daemon=True)

    def start(self) -> None:
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        self._thread.join(timeout=2.0)
        for fd in (self.master_fd, self.slave_fd):
            try:
                os.close(fd)
            except OSError:
                pass

    def _write_out(self, data: bytes) -> None:
        if self.trickle_bytes > 0:
            for i in range(0, len(data), self.trickle_bytes):
                os.write(self.master_fd, data[i : i + self.trickle_bytes])
                time.sleep(0.002)
        else:
            os.write(self.master_fd, data)

    def _send_frame(self, flags: int, payload: bytes = b"", details=None) -> None:
        raw = probe.build_frame(self.rom_tx_seq, flags, payload, details)
        self.rom_tx_seq = (self.rom_tx_seq + 1) & 0xFF
        self._write_out(raw)

    def _loop(self) -> None:
        poller = select.poll()
        poller.register(self.master_fd, select.POLLIN)
        sent_garbage = False
        sent_remote_sync = False

        while not self._stop.is_set():
            events = poller.poll(20)
            if not events:
                continue
            _, ev = events[0]
            if not (ev & select.POLLIN):
                continue
            try:
                data = os.read(self.master_fd, 4096)
            except OSError:
                break
            if not data:
                break

            self.raw_rx.extend(data)
            if bytes((0x80,)) * 16 in self.raw_rx:
                self.saw_autobaud = True

            for frame in self.decoder.feed(data):
                self.frames_rx.append(frame)
                self._on_frame(frame, sent_garbage, sent_remote_sync)
                if self.leading_garbage and not sent_garbage:
                    sent_garbage = True
                if self.initiate_remote_sync and not sent_remote_sync:
                    sent_remote_sync = True

    def _on_frame(self, frame, sent_garbage: bool, sent_remote_sync: bool) -> None:
        if (
            self.version_rel_seq is not None
            and (frame.flags & probe.FLAG_RELIABLE_ACK)
            and frame.details.get(probe.FLAG_RELIABLE_ACK) == self.version_rel_seq
        ):
            self.saw_rel_ack_for_version = True

        if frame.flags & probe.FLAG_INTERNAL_PACKET:
            pl = frame.payload
            if len(pl) == 2 and pl[0] == probe.TL_INTERNAL_SEQID_REQ and self.answer_sync:
                if self.leading_garbage and not sent_garbage:
                    self._write_out(self.leading_garbage)
                if self.initiate_remote_sync and not sent_remote_sync:
                    self._send_frame(
                        probe.FLAG_INTERNAL_PACKET | probe.FLAG_IGNORE_SEQID,
                        bytes((probe.TL_INTERNAL_SEQID_REQ, 7)),
                    )
                resp = bytes(
                    (
                        probe.TL_INTERNAL_SEQID_RESP,
                        pl[1],
                        frame.seq,
                        0,
                        self.rom_last_rx_rel,
                        self.rom_tx_seq,
                        self.rom_tx_rel,
                        (self.rom_tx_rel - 1) & 0xFF,
                    )
                )
                self._send_frame(probe.FLAG_INTERNAL_PACKET, resp)
            return

        if frame.flags & probe.FLAG_RELIABLE_PACKET:
            rel_id = frame.details[probe.FLAG_RELIABLE_PACKET]
            self.rom_last_rx_rel = rel_id
            # Send reliable ACK
            self._send_frame(
                probe.FLAG_PACKET_ACK | probe.FLAG_RELIABLE_ACK,
                b"",
                {probe.FLAG_PACKET_ACK: frame.seq, probe.FLAG_RELIABLE_ACK: rel_id},
            )

        if not frame.payload:
            return
        rpcs = probe.decode_rpcs(frame.payload)
        if not rpcs:
            return
        for rpc_id, _body in rpcs:
            if rpc_id == probe.RPC_GET_VERSION and self.answer_version:
                ver_body = (
                    struct.pack(
                        "<III",
                        self.asic_version,
                        self.rom_version,
                        self.patch_level,
                    )
                    + self.extra_version_tail
                )
                rpc_payload = probe.encode_rpc(probe.RPC_VERSION_RESPONSE, ver_body)
                if self.send_reliable_version:
                    rel_seq = self.rom_tx_rel
                    self.rom_tx_rel = (self.rom_tx_rel + 1) & 0xFF
                    self.version_rel_seq = rel_seq
                    self._send_frame(
                        probe.FLAG_RELIABLE_PACKET,
                        rpc_payload,
                        {probe.FLAG_RELIABLE_PACKET: rel_seq},
                    )
                else:
                    self._send_frame(0, rpc_payload)


class TestBbdFramingAndVectors(unittest.TestCase):
    def test_stock_sync_request_vector(self):
        built = probe.build_frame(
            0,
            probe.FLAG_INTERNAL_PACKET | probe.FLAG_IGNORE_SEQID,
            bytes((probe.TL_INTERNAL_SEQID_REQ, 1)),
        )
        self.assertEqual(built.hex(), STOCK_SYNC_REQ_HEX)

        dec = probe.BbdStreamDecoder()
        frames = dec.feed(built)
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].seq, 0)
        self.assertEqual(
            frames[0].flags,
            probe.FLAG_INTERNAL_PACKET | probe.FLAG_IGNORE_SEQID,
        )
        self.assertEqual(frames[0].payload, b"\x00\x01")
        self.assertEqual(frames[0].crc, 0xB1)

    def test_stock_sync_response_vector(self):
        raw = bytes.fromhex(STOCK_SYNC_RESP_HEX)
        dec = probe.BbdStreamDecoder()
        frames = dec.feed(raw)
        self.assertEqual(len(frames), 1)
        f = frames[0]
        self.assertEqual(f.seq, 0)
        self.assertEqual(f.flags, probe.FLAG_INTERNAL_PACKET)
        self.assertEqual(f.payload, bytes.fromhex("01010000ff0000ff"))
        self.assertEqual(f.crc, 0x43)

        rebuilt = probe.build_frame(0, probe.FLAG_INTERNAL_PACKET, f.payload)
        self.assertEqual(rebuilt, raw)

    def test_stock_sample1_sensor_packet(self):
        raw = bytes.fromhex(STOCK_SAMPLE1_HEX)
        dec = probe.BbdStreamDecoder()
        frames = dec.feed(raw)
        self.assertEqual(len(frames), 1)
        self.assertEqual(dec.garbage_bytes, 2)
        self.assertEqual(dec.bad_frames, 0)
        f = frames[0]
        self.assertEqual(f.seq, 0x85)
        self.assertEqual(f.flags, 0)
        self.assertEqual(len(f.payload), 0x26)
        self.assertEqual(f.crc, 0xB2)

        rpcs = probe.decode_rpcs(f.payload)
        self.assertIsNotNone(rpcs)
        assert rpcs is not None
        self.assertEqual(len(rpcs), 1)
        self.assertEqual(rpcs[0][0], probe.RPC_SENSOR_RESPONSE)
        self.assertEqual(len(rpcs[0][1]), 0x24)

    def test_byte_stuffing_and_xon_xoff_stripping(self):
        # Include ESC (0xB0), XON (0x11), XOFF (0x13) in payload AND seq/detail
        payload = bytes((0xB0, 0x11, 0x13, 0x00, 0x01, 0xB0, 0x03))
        framed = probe.build_frame(
            0xB0,
            probe.FLAG_RELIABLE_PACKET,
            payload,
            {probe.FLAG_RELIABLE_PACKET: 0x11},
        )
        # No raw 0x11 or 0x13 may appear anywhere in the framed wire bytes
        self.assertNotIn(0x11, framed)
        self.assertNotIn(0x13, framed)
        # Inject raw XON/XOFF flow control bytes into the wire stream
        noisy = bytes((0x11,)) + framed[:5] + bytes((0x13, 0x11)) + framed[5:] + bytes((0x13,))
        dec = probe.BbdStreamDecoder()
        frames = dec.feed(noisy)
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].seq, 0xB0)
        self.assertEqual(frames[0].details[probe.FLAG_RELIABLE_PACKET], 0x11)
        self.assertEqual(frames[0].payload, payload)

    def test_extended_payload_length(self):
        payload = bytes((i & 0xFF for i in range(300)))
        framed = probe.build_frame(7, 0, payload)
        dec = probe.BbdStreamDecoder()
        frames = dec.feed(framed)
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].seq, 7)
        self.assertEqual(frames[0].payload, payload)

    def test_bad_crc_rejected(self):
        framed = bytearray(bytes.fromhex(STOCK_SYNC_RESP_HEX))
        framed[-3] ^= 0xFF  # corrupt CRC byte right before B0 01
        dec = probe.BbdStreamDecoder()
        self.assertEqual(dec.feed(bytes(framed)), [])
        self.assertEqual(dec.bad_frames, 1)

    def test_rpc_var15_roundtrip(self):
        body_big = b"A" * 200
        wire = probe.encode_rpc(0x00, b"") + probe.encode_rpc(0x123, body_big)
        decoded = probe.decode_rpcs(wire)
        self.assertEqual(decoded, [(0x00, b""), (0x123, body_big)])
        # Truncated RPC must return None
        self.assertIsNone(probe.decode_rpcs(wire[:-1]))

    def test_parse_version_response(self):
        body = struct.pack("<III", 0x044775B0, 0x00001234, 0)
        info = probe.parse_version_response(body)
        self.assertEqual(info["asic_version_hex"], "0x044775b0")
        self.assertEqual(info["rom_version_hex"], "0x00001234")
        self.assertEqual(info["patch_level"], 0)
        self.assertTrue(info["bcm4775_b0_family"])


class TestSysfsAndBoundedIo(unittest.TestCase):
    def test_write_sysfs_once_never_loops_on_zero_return(self):
        # Regression guard for gangg111 set_sensor_delay return-0 hang
        with tempfile.NamedTemporaryFile(delete=False) as tf:
            path = tf.name
        try:
            with mock.patch.object(os, "write", return_value=0) as m_write:
                with self.assertRaises(OSError):
                    probe.write_sysfs_once(path, "1")
                self.assertEqual(m_write.call_count, 1)
        finally:
            os.unlink(path)

    def test_write_sysfs_once_succeeds_single_write(self):
        with tempfile.NamedTemporaryFile(delete=False) as tf:
            path = tf.name
        try:
            probe.write_sysfs_once(path, "1")
            with open(path, "r", encoding="ascii") as fh:
                self.assertEqual(fh.read(), "1")
        finally:
            os.unlink(path)


class TestPtyMockProbe(unittest.TestCase):
    def test_full_sync_and_get_version_success(self):
        rom = MockBcm4775Rom(
            asic_version=0x034775B0,
            rom_version=0x00020100,
            patch_level=0,
            extra_version_tail=b"\xde\xad",
        )
        rom.start()
        try:
            cfg = probe.ProbeConfig(
                device=rom.slave_path,
                sysfs_dir=None,
                total_timeout=3.0,
                autobaud_delay=0.01,
                sync_interval=0.2,
                version_interval=0.2,
            )
            logs = []
            res = probe.run_probe(cfg, log=logs.append)
            self.assertEqual(res.rc, probe.RC_OK, "\n".join(logs))
            self.assertEqual(res.status, "OK")
            self.assertTrue(res.synced)
            self.assertTrue(rom.saw_autobaud)
            self.assertIsNotNone(res.version)
            assert res.version is not None
            self.assertEqual(res.version["asic_version_hex"], "0x034775b0")
            self.assertEqual(res.version["rom_version_hex"], "0x00020100")
            self.assertEqual(res.version["patch_level"], 0)
            self.assertTrue(res.version["bcm4775_b0_family"])
            self.assertEqual(res.version["extra_hex"], "dead")
            # Give mock thread a brief moment to observe our reliable ACK
            time.sleep(0.05)
            self.assertTrue(rom.saw_rel_ack_for_version)
        finally:
            rom.stop()

    def test_trickle_garbage_and_remote_sync_request(self):
        # ASIC/ROM values deliberately contain 0xB0, 0x11, 0x13 to test byte stuffing over PTY
        rom = MockBcm4775Rom(
            asic_version=0x114775B0,
            rom_version=0x13B01101,
            patch_level=0,
            leading_garbage=b"\xff\x00\xaa\x55",
            trickle_bytes=3,
            initiate_remote_sync=True,
        )
        rom.start()
        try:
            cfg = probe.ProbeConfig(
                device=rom.slave_path,
                sysfs_dir=None,
                total_timeout=4.0,
                autobaud_delay=0.01,
                sync_interval=0.4,
                version_interval=0.5,
            )
            res = probe.run_probe(cfg, log=lambda _: None)
            self.assertEqual(res.rc, probe.RC_OK)
            self.assertGreaterEqual(res.garbage_bytes, 4)
            assert res.version is not None
            self.assertEqual(res.version["asic_version_hex"], "0x114775b0")
            self.assertEqual(res.version["rom_version_hex"], "0x13b01101")
        finally:
            rom.stop()

    def test_sync_timeout_bounded_deadline(self):
        rom = MockBcm4775Rom(answer_sync=False)
        rom.start()
        try:
            t0 = time.monotonic()
            cfg = probe.ProbeConfig(
                device=rom.slave_path,
                sysfs_dir=None,
                total_timeout=0.5,
                autobaud_delay=0.01,
                sync_retries=10,
                sync_interval=0.2,
            )
            res = probe.run_probe(cfg, log=lambda _: None)
            elapsed = time.monotonic() - t0
            self.assertEqual(res.rc, probe.RC_SYNC_TIMEOUT)
            self.assertEqual(res.status, "SYNC_TIMEOUT")
            self.assertFalse(res.synced)
            self.assertLess(elapsed, 1.2)
        finally:
            rom.stop()

    def test_version_timeout_after_sync(self):
        rom = MockBcm4775Rom(answer_sync=True, answer_version=False)
        rom.start()
        try:
            t0 = time.monotonic()
            cfg = probe.ProbeConfig(
                device=rom.slave_path,
                sysfs_dir=None,
                total_timeout=0.8,
                autobaud_delay=0.01,
                sync_interval=0.15,
                version_retries=5,
                version_interval=0.2,
            )
            res = probe.run_probe(cfg, log=lambda _: None)
            elapsed = time.monotonic() - t0
            self.assertEqual(res.rc, probe.RC_VERSION_TIMEOUT)
            self.assertEqual(res.status, "VERSION_TIMEOUT")
            self.assertTrue(res.synced)
            self.assertIsNone(res.version)
            self.assertLess(elapsed, 1.5)
        finally:
            rom.stop()

    def test_cli_json_against_pty_mock(self):
        rom = MockBcm4775Rom(asic_version=0x054775B0, rom_version=0x0000ABCD, patch_level=0)
        rom.start()
        try:
            proc = subprocess.run(
                [
                    sys.executable,
                    str(PROBE_PATH),
                    "--device",
                    rom.slave_path,
                    "--no-sysfs",
                    "--timeout",
                    "3.0",
                    "--autobaud-delay",
                    "0.01",
                    "--sync-interval",
                    "0.2",
                    "--version-interval",
                    "0.2",
                    "--json",
                ],
                capture_output=True,
                text=True,
                timeout=10,
                check=False,
            )
            self.assertEqual(proc.returncode, 0, proc.stderr)
            payload = json.loads(proc.stdout)
            self.assertEqual(payload["status"], "OK")
            self.assertTrue(payload["synced"])
            self.assertEqual(payload["version"]["asic_version_hex"], "0x054775b0")
            self.assertEqual(payload["version"]["rom_version_hex"], "0x0000abcd")
        finally:
            rom.stop()

    def test_oneshot_shell_hook_appends_to_log(self):
        hook_path = PROBE_PATH.parent / "s10-bbd-probe.sh"
        rom = MockBcm4775Rom(asic_version=0x034775B0, rom_version=0x00010001, patch_level=0)
        rom.start()
        with tempfile.NamedTemporaryFile(delete=False) as tf:
            log_path = tf.name
        try:
            env = dict(os.environ)
            env.update(
                {
                    "GNSS_MEASURE_LOG": log_path,
                    "GNSS_TTY_DEV": rom.slave_path,
                    "GNSS_SPI_SYSFS": "/nonexistent/spi17.0",
                    "GNSS_BBD_PROBE": str(PROBE_PATH),
                    "GNSS_BBD_TIMEOUT": "3",
                    "GNSS_SKIP_MODPROBE": "1",
                    "GNSS_BBD_RAN_MARKER": log_path + ".marker",
                }
            )
            proc = subprocess.run(
                ["/bin/sh", str(hook_path)],
                env=env,
                capture_output=True,
                text=True,
                timeout=10,
                check=False,
            )
            log_text = Path(log_path).read_text(encoding="utf-8")
            self.assertEqual(proc.returncode, 0, log_text)
            self.assertIn("7b. BBD transport sync + GetVersion ROM probe", log_text)
            self.assertIn("0x034775b0", log_text)
            self.assertIn("s10-bbd-probe rc=0", log_text)
        finally:
            rom.stop()
            os.unlink(log_path)


class TestInstallAndGuard(unittest.TestCase):
    def test_oneshot_shell_hook_refuses_to_exec_self(self):
        hook_path = PROBE_PATH.parent / "s10-bbd-probe.sh"
        with tempfile.TemporaryDirectory() as tmpdir:
            fake_probe = Path(tmpdir) / "s10-bbd-probe"
            fake_probe.write_text(hook_path.read_text(encoding="utf-8"), encoding="utf-8")
            fake_probe.chmod(0o755)

            log_path = Path(tmpdir) / "measure.log"
            env = dict(os.environ)
            env.update(
                {
                    "GNSS_MEASURE_LOG": str(log_path),
                    "GNSS_TTY_DEV": "/dev/null",
                    "GNSS_BBD_PROBE": str(fake_probe),
                    "GNSS_SKIP_MODPROBE": "1",
                    "GNSS_BBD_FORCE": "1",
                    "GNSS_BBD_RAN_MARKER": str(Path(tmpdir) / "marker"),
                }
            )
            proc = subprocess.run(
                ["/bin/sh", str(hook_path)],
                env=env,
                capture_output=True,
                text=True,
                timeout=5,
                check=False,
            )
            self.assertEqual(proc.returncode, 1)
            self.assertIn("ERROR:", proc.stdout + proc.stderr)
            self.assertIn("is a copy of this hook, not the python probe", proc.stdout + proc.stderr)

    def test_makefile_install_warns_and_overwrites_shell_script(self):
        makefile_dir = PROBE_PATH.parent
        with tempfile.TemporaryDirectory() as tmpdir:
            bindir = Path(tmpdir) / "bin"
            bindir.mkdir(parents=True)
            target = bindir / "s10-bbd-probe"
            target.write_text("#!/bin/sh\necho I AM SHELL\nexit 1\n", encoding="utf-8")
            target.chmod(0o755)

            proc = subprocess.run(
                [
                    "make",
                    "-C",
                    str(makefile_dir),
                    "install",
                    f"DESTDIR={tmpdir}",
                    "PREFIX=",
                    "BINDIR=/bin",
                    "SBINDIR=/sbin",
                    "SYSTEMD_DROPIN_DIR=/systemd",
                ],
                capture_output=True,
                text=True,
                timeout=10,
                check=False,
            )
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIn("WARNING:", proc.stderr)
            self.assertIn("already exists as a shell script", proc.stderr)

            content = target.read_text(encoding="utf-8")
            self.assertTrue(content.startswith("#!/usr/bin/env python3") or "BBD" in content)
            self.assertNotIn("I AM SHELL", content)


class TestKernelBbdTlCodec(unittest.TestCase):
    def test_kernel_tl_header_vectors(self):
        repo_root = PROBE_PATH.resolve().parents[2]
        hdr_dir = repo_root / "drivers/iio/common/ssp_sensors"
        c_src = PROBE_PATH.parent / "test-bbd-tl-c.c"
        self.assertTrue((hdr_dir / "ssp_bcm477x_tl.h").is_file())
        self.assertTrue(c_src.is_file())

        cc = os.environ.get("CC", "cc")
        with tempfile.TemporaryDirectory() as tmpdir:
            bin_path = Path(tmpdir) / "test-bbd-tl-c"
            build = subprocess.run(
                [
                    cc,
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    f"-I{hdr_dir}",
                    str(c_src),
                    "-o",
                    str(bin_path),
                ],
                capture_output=True,
                text=True,
                timeout=30,
                check=False,
            )
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)

            run = subprocess.run(
                [str(bin_path)],
                capture_output=True,
                text=True,
                timeout=10,
                check=False,
            )
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
