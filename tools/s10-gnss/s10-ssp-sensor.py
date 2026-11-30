#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Standalone BCM47752 Samsung SSP SensorHub client over lhd LheBbdSensor + ttyBCM tap.

Implements the stock Samsung Exynos 9820 BBD/SSP wire semantics (reference:
LineageOS/android_kernel_samsung_exynos9820 drivers/sensorhub/brcm/{ssp_bbd.c,
ssp_i2c.c,ssp_data.c,bbdpl/bbd.c,bbdpl/bbd_rpc_lh.c}):
  - Host -> lhd (LheBbdSensor): [uint16_t len_le][payload] -> lhd transmits BBD RPC 0x20.
  - MCU -> Host (BBD RPC 0x21 on /dev/ttyBCM RX):
      [uint16_t inner_len_le][uint16_t opts_le][uint16_t msg_len_le][data...]
  - Samsung SSP 9-byte request header (struct ssp_msg): <BHHI (cmd, length, options, data).
  - Supports WHOAMI (0x0F), FIRMWARE_REV (0xF0), SENSOR_SCANNING (0xF4),
    AP_STATUS_WAKEUP/RESUME (0xD1/0xD3), and 2-phase AP2HUB_WRITE ADD_SENSOR (0xA1)
    decoding bypass (0x37) Accelerometer (type 0: 3xi16 + u64) and Gyroscope
    (type 1: 3xi32 + u64) hardware streams.
"""
from __future__ import annotations

import argparse
import os
import pty
import select
import struct
import subprocess
import sys
import time
import tty
from typing import Any, Callable

# Stock BBD CRC-8 table (poly 0x4D, MSB-first, matches ssp_bcm477x_tl.h)
CRC8_TABLE = (
    0x00, 0x4D, 0x9A, 0xD7, 0x79, 0x34, 0xE3, 0xAE,
    0xF2, 0xBF, 0x68, 0x25, 0x8B, 0xC6, 0x11, 0x5C,
    0xA9, 0xE4, 0x33, 0x7E, 0xD0, 0x9D, 0x4A, 0x07,
    0x5B, 0x16, 0xC1, 0x8C, 0x22, 0x6F, 0xB8, 0xF5,
    0x1F, 0x52, 0x85, 0xC8, 0x66, 0x2B, 0xFC, 0xB1,
    0xED, 0xA0, 0x77, 0x3A, 0x94, 0xD9, 0x0E, 0x43,
    0xB6, 0xFB, 0x2C, 0x61, 0xCF, 0x82, 0x55, 0x18,
    0x44, 0x09, 0xDE, 0x93, 0x3D, 0x70, 0xA7, 0xEA,
    0x3E, 0x73, 0xA4, 0xE9, 0x47, 0x0A, 0xDD, 0x90,
    0xCC, 0x81, 0x56, 0x1B, 0xB5, 0xF8, 0x2F, 0x62,
    0x97, 0xDA, 0x0D, 0x40, 0xEE, 0xA3, 0x74, 0x39,
    0x65, 0x28, 0xFF, 0xB2, 0x1C, 0x51, 0x86, 0xCB,
    0x21, 0x6C, 0xBB, 0xF6, 0x58, 0x15, 0xC2, 0x8F,
    0xD3, 0x9E, 0x49, 0x04, 0xAA, 0xE7, 0x30, 0x7D,
    0x88, 0xC5, 0x12, 0x5F, 0xF1, 0xBC, 0x6B, 0x26,
    0x7A, 0x37, 0xE0, 0xAD, 0x03, 0x4E, 0x99, 0xD4,
    0x7C, 0x31, 0xE6, 0xAB, 0x05, 0x48, 0x9F, 0xD2,
    0x8E, 0xC3, 0x14, 0x59, 0xF7, 0xBA, 0x6D, 0x20,
    0xD5, 0x98, 0x4F, 0x02, 0xAC, 0xE1, 0x36, 0x7B,
    0x27, 0x6A, 0xBD, 0xF0, 0x5E, 0x13, 0xC4, 0x89,
    0x63, 0x2E, 0xF9, 0xB4, 0x1A, 0x57, 0x80, 0xCD,
    0x91, 0xDC, 0x0B, 0x46, 0xE8, 0xA5, 0x72, 0x3F,
    0xCA, 0x87, 0x50, 0x1D, 0xB3, 0xFE, 0x29, 0x64,
    0x38, 0x75, 0xA2, 0xEF, 0x41, 0x0C, 0xDB, 0x96,
    0x42, 0x0F, 0xD8, 0x95, 0x3B, 0x76, 0xA1, 0xEC,
    0xB0, 0xFD, 0x2A, 0x67, 0xC9, 0x84, 0x53, 0x1E,
    0xEB, 0xA6, 0x71, 0x3C, 0x92, 0xDF, 0x08, 0x45,
    0x19, 0x54, 0x83, 0xCE, 0x60, 0x2D, 0xFA, 0xB7,
    0x5D, 0x10, 0xC7, 0x8A, 0x24, 0x69, 0xBE, 0xF3,
    0xAF, 0xE2, 0x35, 0x78, 0xD6, 0x9B, 0x4C, 0x01,
    0xF4, 0xB9, 0x6E, 0x23, 0x8D, 0xC0, 0x17, 0x5A,
    0x06, 0x4B, 0x9C, 0xD1, 0x7F, 0x32, 0xE5, 0xA8,
)

RPC_SENSOR_REQUEST = 0x20
RPC_SENSOR_RESPONSE = 0x21

AP2HUB_READ = 0
AP2HUB_WRITE = 1
HUB2AP_WRITE = 2

MSG2SSP_AP_WHOAMI = 0x0F
MSG2SSP_AP_FIRMWARE_REV = 0xF0
MSG2SSP_AP_SENSOR_SCANNING = 0xF4
MSG2SSP_AP_STATUS_WAKEUP = 0xD1
MSG2SSP_AP_STATUS_RESUME = 0xD3
MSG2SSP_INST_BYPASS_SENSOR_ADD = 0xA1
MSG2SSP_INST_BYPASS_SENSOR_REMOVE = 0xA2

MSG2AP_INST_DEBUG_DATA = 0x03
MSG2AP_INST_BYPASS_DATA = 0x37

SENSOR_ACCELEROMETER = 0
SENSOR_GYROSCOPE = 1

SENSOR_NAMES = {
    0: "ACCELEROMETER",
    1: "GYROSCOPE",
    2: "GEOMAGNETIC_UNCALIB",
    3: "GEOMAGNETIC_RAW",
    4: "GEOMAGNETIC",
    5: "PRESSURE",
    6: "GESTURE",
    7: "PROXIMITY",
    8: "TEMP_HUMIDITY",
    9: "LIGHT",
    10: "PROXIMITY_RAW",
    11: "ORIENTATION",
    12: "STEP_DETECTOR",
    13: "SIG_MOTION",
    14: "GYRO_UNCALIB",
    15: "GAME_ROTATION_VECTOR",
    16: "ROTATION_VECTOR",
    17: "STEP_COUNTER",
    24: "LINEAR_ACCEL",
    27: "PICK_UP_GESTURE",
    28: "TILT_DETECTOR",
    32: "WAKE_UP_MOTION",
    33: "PROXIMITY_ALERT",
    34: "PROXIMITY_LIGHT_RAW",
    36: "GYRO_TEMPERATURE",
}


def bbd_crc8(data: bytes) -> int:
    crc = 0
    for b in data:
        crc = CRC8_TABLE[crc ^ b]
    return ((crc & 0x0F) << 4) | ((crc & 0xF0) >> 4)


def pack_bbd_sensor_pkt(payload: bytes) -> bytes:
    """Wrap SSP payload in stock bbd_send_packet() [u16 len_le][payload] frame."""
    return struct.pack("<H", len(payload)) + payload


def build_ssp_header(cmd: int, length: int, options: int, data: int = 0) -> bytes:
    """Build 9-byte packed struct ssp_msg header (<BHHI)."""
    return struct.pack("<BHHI", cmd, length, options, data)


def build_add_sensor_payload(
    sensor_type: int, delay_ms: int = 50, batch_latency_ms: int = 0, batch_opt: int = 0
) -> bytes:
    """Build 10-byte 2nd-phase AP2HUB_WRITE payload for MSG2SSP_INST_BYPASS_SENSOR_ADD."""
    return struct.pack("<BIIB", sensor_type, delay_ms, batch_latency_ms, batch_opt)


def unwrap_rpc_sensor_response(rpc_body: bytes) -> bytes:
    """Strip the 2-byte LE inner length prefix from BBD RPC 0x21 body."""
    if len(rpc_body) < 2:
        return b""
    (inner_len,) = struct.unpack_from("<H", rpc_body, 0)
    if 2 + inner_len <= len(rpc_body):
        return rpc_body[2 : 2 + inner_len]
    return rpc_body[2:]


def parse_bypass_payload(payload: bytes) -> list[dict[str, Any]]:
    """Decode MSG2AP_INST_BYPASS_DATA (0x37) accelerometer/gyroscope samples."""
    samples: list[dict[str, Any]] = []
    if not payload or payload[0] != MSG2AP_INST_BYPASS_DATA:
        return samples
    idx = 1
    while idx < len(payload):
        stype = payload[idx]
        idx += 1
        if stype == MSG2AP_INST_BYPASS_DATA:
            continue
        if stype == SENSOR_ACCELEROMETER and idx + 14 <= len(payload):
            x, y, z = struct.unpack_from("<hhh", payload, idx)
            (ts_delta,) = struct.unpack_from("<Q", payload, idx + 6)
            idx += 14
            samples.append(
                {
                    "sensor": "accelerometer",
                    "raw": (x, y, z),
                    "g": (round(x / 4096.0, 4), round(y / 4096.0, 4), round(z / 4096.0, 4)),
                    "ts_delta": ts_delta,
                }
            )
        elif stype == SENSOR_GYROSCOPE and idx + 20 <= len(payload):
            x, y, z = struct.unpack_from("<iii", payload, idx)
            (ts_delta,) = struct.unpack_from("<Q", payload, idx + 12)
            idx += 20
            samples.append(
                {
                    "sensor": "gyroscope",
                    "raw_mdps": (x, y, z),
                    "ts_delta": ts_delta,
                }
            )
        elif stype == MSG2AP_INST_DEBUG_DATA and idx + 2 <= len(payload):
            (dlen,) = struct.unpack_from("<H", payload, idx)
            idx += 2 + dlen
        else:
            break
    return samples


class BbdTlParser:
    def __init__(self, on_rpc: Callable[[int, bytes], None]) -> None:
        self.in_frame = False
        self.escaped = False
        self.buf = bytearray()
        self.on_rpc = on_rpc

    def feed(self, data: bytes) -> None:
        for b in data:
            if b in (0x11, 0x13):
                continue
            if self.escaped:
                self.escaped = False
                if b == 0x00:
                    self.in_frame = True
                    self.buf.clear()
                    continue
                if b == 0x01:
                    if self.in_frame:
                        self.in_frame = False
                        self._decode(bytes(self.buf))
                    self.buf.clear()
                    continue
                if b == 0x03:
                    val = 0xB0
                elif b == 0x04:
                    val = 0x11
                elif b == 0x05:
                    val = 0x13
                else:
                    self.in_frame = False
                    self.buf.clear()
                    continue
                if self.in_frame:
                    self.buf.append(val)
                continue
            if b == 0xB0:
                self.escaped = True
                continue
            if self.in_frame:
                self.buf.append(b)

    def _decode(self, raw: bytes) -> None:
        if len(raw) < 4 or bbd_crc8(raw[1:-1]) != raw[-1]:
            return
        plen = raw[1]
        rem_flags = raw[2]
        all_flags = rem_flags
        pos = 3
        rem_bytes = len(raw) - 4
        for bit in range(16):
            if rem_flags == 0:
                break
            mask = 1 << bit
            if not (rem_flags & mask):
                continue
            if rem_bytes <= 0:
                return
            rem_flags &= ~mask
            val = raw[pos]
            pos += 1
            rem_bytes -= 1
            if mask == 0x0040:
                plen |= val << 8
            elif mask == 0x0080:
                rem_flags |= val << 8
                all_flags |= val << 8
        if rem_flags != 0 or plen != rem_bytes or (all_flags & 0x0100):
            return
        payload = raw[pos : pos + plen]
        p = 0
        while p < len(payload):
            rid = payload[p]
            p += 1
            if rid & 0x80:
                if p >= len(payload):
                    break
                rid = ((rid & 0x7F) << 8) | payload[p]
                p += 1
            if p >= len(payload):
                break
            rlen = payload[p]
            p += 1
            if rlen & 0x80:
                if p >= len(payload):
                    break
                rlen = ((rlen & 0x7F) << 8) | payload[p]
                p += 1
            if p + rlen > len(payload):
                break
            self.on_rpc(rid, payload[p : p + rlen])
            p += rlen


def read_sysfs(path: str) -> str:
    try:
        with open(path, encoding="utf-8") as handle:
            return handle.read().strip()
    except OSError as exc:
        return f"<err:{exc}>"


def run_live_capture(
    android_root: str,
    lhd_conf_src: str,
    propshim: str,
    stream_sec: float,
    delay_ms: int,
) -> int:
    tty_tap_link = "/tmp/ttyBCM_tap"
    sensor_pty_link = "/tmp/bbd_sensor_pty"
    lhd_conf_dst = "/tmp/lhd.s10-ssp.conf"

    tty_fd = os.open("/dev/ttyBCM", os.O_RDWR | os.O_NONBLOCK)
    tap_m, tap_s = pty.openpty()
    tty.setraw(tap_m)
    tty.setraw(tap_s)
    os.set_blocking(tap_m, False)
    if os.path.lexists(tty_tap_link):
        os.unlink(tty_tap_link)
    os.symlink(os.ttyname(tap_s), tty_tap_link)
    os.chmod(os.ttyname(tap_s), 0o660)

    sens_m, sens_s = pty.openpty()
    tty.setraw(sens_m)
    tty.setraw(sens_s)
    if os.path.lexists(sensor_pty_link):
        os.unlink(sensor_pty_link)
    os.symlink(os.ttyname(sens_s), sensor_pty_link)
    os.chmod(os.ttyname(sens_s), 0o660)

    with open(lhd_conf_src, encoding="utf-8") as handle:
        conf = handle.read()
    conf = conf.replace("LheBbdPacket=/dev/ttyBCM", f"LheBbdPacket={tty_tap_link}")
    conf = conf.replace("LheBbdSensor=/dev/bbd_sensor", f"LheBbdSensor={sensor_pty_link}")
    with open(lhd_conf_dst, "w", encoding="utf-8") as handle:
        handle.write(conf)

    parse_enabled = [False]
    rx_stream = bytearray()
    pending_writes: dict[int, list[bytes]] = {}
    counts = {"rpc_0x21": 0, "accel": 0, "gyro": 0}

    def handle_ssp_stream() -> None:
        while len(rx_stream) >= 4:
            opts, mlen = struct.unpack_from("<HH", rx_stream, 0)
            mtype = opts & 0x3
            if mtype == AP2HUB_WRITE:
                del rx_stream[:4]
                if mlen in pending_writes and pending_writes[mlen]:
                    buf = pending_writes[mlen].pop(0)
                    os.write(sens_m, pack_bbd_sensor_pkt(buf))
            elif mtype == AP2HUB_READ:
                if len(rx_stream) < 4 + mlen:
                    break
                data = bytes(rx_stream[4 : 4 + mlen])
                del rx_stream[: 4 + mlen]
                if mlen == 1:
                    print(f"[ssp] WHOAMI = 0x{data[0]:02x}", flush=True)
                elif mlen == 4:
                    (rev,) = struct.unpack("<I", data)
                    print(f"[ssp] FIRMWARE_REV = {rev} (0x{rev:08x})", flush=True)
                elif mlen == 8:
                    (mask,) = struct.unpack("<Q", data)
                    present = [
                        f"{i}:{SENSOR_NAMES.get(i, f'TYPE_{i}')}"
                        for i in range(64)
                        if (mask >> i) & 1
                    ]
                    print(
                        f"[ssp] SENSOR_SCANNING = 0x{mask:016x} ({len(present)} sensors)",
                        flush=True,
                    )
            elif mtype == HUB2AP_WRITE:
                if len(rx_stream) < 4 + mlen:
                    break
                data = bytes(rx_stream[4 : 4 + mlen])
                del rx_stream[: 4 + mlen]
                if data and data[0] == MSG2AP_INST_BYPASS_DATA:
                    for sample in parse_bypass_payload(data):
                        if sample["sensor"] == "accelerometer":
                            counts["accel"] += 1
                            if counts["accel"] <= 5 or counts["accel"] % 25 == 0:
                                print(
                                    f"[ACCEL #{counts['accel']:3d}] raw={sample['raw']} g={sample['g']}",
                                    flush=True,
                                )
                        elif sample["sensor"] == "gyroscope":
                            counts["gyro"] += 1
                            if counts["gyro"] <= 5 or counts["gyro"] % 25 == 0:
                                print(
                                    f"[GYRO  #{counts['gyro']:3d}] raw_mdps={sample['raw_mdps']}",
                                    flush=True,
                                )
            else:
                rx_stream.clear()
                break

    def on_rpc(rid: int, body: bytes) -> None:
        if rid == RPC_SENSOR_RESPONSE and parse_enabled[0]:
            counts["rpc_0x21"] += 1
            rx_stream.extend(unwrap_rpc_sensor_response(body))
            handle_ssp_stream()

    parser = BbdTlParser(on_rpc)

    def pump(duration: float) -> None:
        end = time.monotonic() + duration
        while time.monotonic() < end:
            rem = max(0.005, min(0.05, end - time.monotonic()))
            r, _, _ = select.select([tty_fd, tap_m], [], [], rem)
            if tty_fd in r:
                try:
                    chunk = os.read(tty_fd, 16384)
                    if chunk:
                        os.write(tap_m, chunk)
                        if parse_enabled[0]:
                            parser.feed(chunk)
                except BlockingIOError:
                    pass
            if tap_m in r:
                try:
                    chunk = os.read(tap_m, 16384)
                    off = 0
                    while off < len(chunk):
                        try:
                            off += os.write(tty_fd, chunk[off:])
                        except BlockingIOError:
                            select.select([], [tty_fd], [], 0.05)
                except BlockingIOError:
                    pass

    env = os.environ.copy()
    env["LD_LIBRARY_PATH"] = (
        f"{android_root}/system/system/apex/com.android.runtime/lib64:"
        f"{android_root}/system/system/apex/com.android.runtime/lib64/bionic:"
        f"{android_root}/system/system/lib64:{android_root}/vendor/lib64"
    )
    env["LD_PRELOAD"] = propshim
    linker = f"{android_root}/system/system/apex/com.android.runtime/bin/linker64"

    lhd_proc = subprocess.Popen(
        [linker, f"{android_root}/vendor/lhd", lhd_conf_dst],
        env=env,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        # Phase 8 timing rule: wait for ESW:READY before issuing sensor RPCs.
        t0 = time.monotonic()
        ready = False
        while time.monotonic() - t0 < 15.0:
            pump(0.2)
            if lhd_proc.poll() is not None:
                print(f"[ssp] lhd exited early rc={lhd_proc.returncode}", flush=True)
                return 1
            st = read_sysfs("/sys/bbd/bbd")
            if "esw_ready=1" in st and "last_cmd=ESW:READY" in st:
                print(f"[ssp] ESW:READY reached in {time.monotonic() - t0:.2f}s", flush=True)
                ready = True
                break
        if not ready:
            print("[ssp] Timeout waiting for ESW:READY", flush=True)
            return 1

        pump(1.0)
        parse_enabled[0] = True
        print("[ssp] BEFORE pl:", read_sysfs("/sys/bbd/pl"), flush=True)

        for hdr in (
            build_ssp_header(MSG2SSP_AP_WHOAMI, 1, AP2HUB_READ),
            build_ssp_header(MSG2SSP_AP_FIRMWARE_REV, 4, AP2HUB_READ),
            build_ssp_header(MSG2SSP_AP_SENSOR_SCANNING, 8, AP2HUB_READ),
        ):
            os.write(sens_m, pack_bbd_sensor_pkt(hdr))
            pump(0.6)

        for cmd in (MSG2SSP_AP_STATUS_WAKEUP, MSG2SSP_AP_STATUS_RESUME):
            os.write(sens_m, pack_bbd_sensor_pkt(build_ssp_header(cmd, 0, AP2HUB_WRITE)))
            pump(0.2)

        for stype in (SENSOR_ACCELEROMETER, SENSOR_GYROSCOPE):
            buf = build_add_sensor_payload(stype, delay_ms=delay_ms)
            pending_writes.setdefault(len(buf), []).append(buf)
            hdr = build_ssp_header(MSG2SSP_INST_BYPASS_SENSOR_ADD, len(buf), AP2HUB_WRITE)
            os.write(sens_m, pack_bbd_sensor_pkt(hdr))
            pump(0.5)

        pump(stream_sec)
        print("[ssp] AFTER  pl:", read_sysfs("/sys/bbd/pl"), flush=True)
        print(f"[ssp] Summary: {counts}", flush=True)
    finally:
        lhd_proc.terminate()
        try:
            lhd_proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            lhd_proc.kill()
        for fd in (tty_fd, tap_m, tap_s, sens_m, sens_s):
            try:
                os.close(fd)
            except OSError:
                pass
        for path in (tty_tap_link, sensor_pty_link):
            if os.path.lexists(path):
                os.unlink(path)
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Standalone BCM47752 SSP sensor client")
    parser.add_argument("--android-root", default="/opt/android-root")
    parser.add_argument("--lhd-conf", default="/opt/android-root/vendor/lhd.gpsd.conf")
    parser.add_argument("--propshim", default="/usr/local/sbin/lhd-libpropshim.so")
    parser.add_argument("--duration", type=float, default=3.0)
    parser.add_argument("--delay-ms", type=int, default=50)
    args = parser.parse_args()
    return run_live_capture(
        args.android_root, args.lhd_conf, args.propshim, args.duration, args.delay_ms
    )


if __name__ == "__main__":
    sys.exit(main())
