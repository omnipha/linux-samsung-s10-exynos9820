#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Broadcom GPS HAL Named Pipe IPC session client for Samsung Galaxy S10+ (beyond2lte).

Drives a live GNSS navigation session against stock gpsd over the Android GPS HAL
named pipes (/data/vendor/gps/.gps.interface.pipe.{to_gpsd,to_jni}).

Binary wire framing (verified from stock gps.default.so IpcOutgoingMessage /
IpcIncomingMessage):
  - uint32 total_len (LE, includes these 4 bytes; valid range 4..0x400000)
  - WriteInt(v):    uint32 0x5245FF02 + int32 v
  - WriteBytes(b):  uint64 len + b + zero-pad to 4-byte boundary (no type marker)
  - Header fields:  WriteInt(category), WriteInt(msg_id)
      category 0 (HAL -> gpsd): 0x00 init, 0x01 start, 0x02 stop, 0x08 set_position_mode
      category 1 (gpsd -> HAL): 0x100 location, 0x101 status, 0x102 gps_sv_status,
                                0x103 nmea, 0x104 capabilities, 0x107 req_utc,
                                0x108 xtra_req, 0x109 agps_status, 0x117 gnss_sv_status,
                                0x118 system_info
"""
from __future__ import annotations

import argparse
import os
import select
import struct
import sys
import time
from typing import Any

DEFAULT_NV_DIR = "/data/vendor/gps"
IPC_TYPE_INT = 0x5245FF02
IPC_TYPE_INT32 = 0x5245FF03
IPC_TYPE_SHORT = 0x5245FF04
IPC_TYPE_BOOL = 0x5245FF05
IPC_TYPE_PTR = 0x5245FF06
IPC_TYPE_DOUBLE = 0x5245FF07
IPC_TYPE_FLOAT = 0x5245FF08
IPC_TYPE_STRING = 0x5245FF09
IPC_MAX_MSG_LEN = 0x400000

CAT_HAL_CMD = 0
CAT_HAL_CB = 1
CAT_EXT_CMD = 2
CAT_EXT_CB = 3

CMD_GPS_INIT = 0x00
CMD_GPS_START = 0x01
CMD_GPS_STOP = 0x02
CMD_GPS_SET_POSITION_MODE = 0x08

CB_LOCATION = 0x100
CB_STATUS = 0x101
CB_GPS_SV_STATUS = 0x102
CB_NMEA = 0x103
CB_SET_CAPABILITIES = 0x104
CB_REQUEST_UTC_TIME = 0x107
CB_XTRA_DOWNLOAD_REQ = 0x108
CB_AGPS_STATUS = 0x109
CB_GNSS_SV_STATUS = 0x117
CB_SET_SYSTEM_INFO = 0x118

STATUS_NAMES = {
    0: "GPS_STATUS_NONE",
    1: "GPS_STATUS_SESSION_BEGIN",
    2: "GPS_STATUS_SESSION_END",
    3: "GPS_STATUS_ENGINE_ON",
    4: "GPS_STATUS_ENGINE_OFF",
}

CONSTELLATION_NAMES = {
    0: "UNK",
    1: "GPS",
    2: "SBAS",
    3: "GLO",
    4: "QZSS",
    5: "BDS",
    6: "GAL",
    7: "IRNSS",
}


def pack_int(value: int) -> bytes:
    return struct.pack("<Ii", IPC_TYPE_INT, value)


def pack_bytes(data: bytes) -> bytes:
    pad = (-len(data)) & 3
    return struct.pack("<Q", len(data)) + data + (b"\x00" * pad)


def pack_ipc_message(category: int, msg_id: int, payload: bytes = b"") -> bytes:
    body = pack_int(category) + pack_int(msg_id) + payload
    return struct.pack("<I", 4 + len(body)) + body


def build_init_cmd() -> bytes:
    return pack_ipc_message(CAT_HAL_CMD, CMD_GPS_INIT)


def build_set_position_mode_cmd(
    mode: int = 0,
    recurrence: int = 0,
    min_interval_ms: int = 1000,
    preferred_accuracy_m: int = 0,
    preferred_time_ms: int = 0,
    low_power_mode: bool = False,
) -> bytes:
    payload = (
        pack_bytes(struct.pack("<I", mode))
        + pack_bytes(struct.pack("<I", recurrence))
        + pack_bytes(struct.pack("<I", min_interval_ms))
        + pack_bytes(struct.pack("<I", preferred_accuracy_m))
        + pack_bytes(struct.pack("<I", preferred_time_ms))
        + pack_bytes(struct.pack("<B", 1 if low_power_mode else 0))
    )
    return pack_ipc_message(CAT_HAL_CMD, CMD_GPS_SET_POSITION_MODE, payload)


def build_start_cmd() -> bytes:
    return pack_ipc_message(CAT_HAL_CMD, CMD_GPS_START)


def build_stop_cmd() -> bytes:
    return pack_ipc_message(CAT_HAL_CMD, CMD_GPS_STOP)


class IpcMsgReader:
    def __init__(self, body: bytes) -> None:
        self.body = body
        self.off = 0

    def read_int(self) -> int:
        if self.off + 8 > len(self.body):
            raise ValueError("truncated int field")
        marker, value = struct.unpack_from("<Ii", self.body, self.off)
        if marker != IPC_TYPE_INT:
            raise ValueError(f"unexpected int marker 0x{marker:08x} at offset {self.off}")
        self.off += 8
        return value

    def read_bytes(self) -> bytes:
        if self.off + 8 > len(self.body):
            raise ValueError("truncated bytes length")
        (length,) = struct.unpack_from("<Q", self.body, self.off)
        self.off += 8
        aligned = (length + 3) & ~3
        if self.off + aligned > len(self.body):
            raise ValueError(f"truncated bytes payload ({length}B)")
        out = self.body[self.off : self.off + length]
        self.off += aligned
        return out


def decode_ipc_body(body: bytes) -> dict[str, Any]:
    reader = IpcMsgReader(body)
    cat = reader.read_int()
    mid = reader.read_int()
    event: dict[str, Any] = {"category": cat, "msg_id": mid}

    if cat == CAT_HAL_CB and mid == CB_STATUS:
        raw = reader.read_bytes()
        sz, status = struct.unpack_from("<QH", raw, 0)
        event.update(
            type="status",
            size=sz,
            status=status,
            status_name=STATUS_NAMES.get(status, str(status)),
        )
    elif cat == CAT_HAL_CB and mid == CB_SET_CAPABILITIES:
        raw = reader.read_bytes()
        (caps,) = struct.unpack_from("<I", raw, 0)
        event.update(type="capabilities", capabilities=caps)
    elif cat == CAT_HAL_CB and mid == CB_SET_SYSTEM_INFO:
        raw = reader.read_bytes()
        sz, year = struct.unpack_from("<QH", raw, 0)
        event.update(type="system_info", size=sz, year_of_hw=year)
    elif cat == CAT_HAL_CB and mid == CB_NMEA:
        ts_raw = reader.read_bytes()
        (timestamp_ms,) = struct.unpack_from("<q", ts_raw, 0)
        nlen = reader.read_int()
        nmea_bytes = reader.read_bytes() if nlen > 0 else b""
        event.update(
            type="nmea",
            timestamp_ms=timestamp_ms,
            sentence=nmea_bytes.decode("ascii", errors="replace").strip(),
        )
    elif cat == CAT_HAL_CB and mid == CB_GNSS_SV_STATUS:
        raw = reader.read_bytes()
        sz, num_svs = struct.unpack_from("<Qi", raw, 0)
        svs = []
        for i in range(min(num_svs, 64)):
            off = 16 + i * 32
            if off + 25 <= len(raw):
                _, svid, constel, cn0, elev, azim, flags = struct.unpack_from(
                    "<QhBxfffB", raw, off
                )
                svs.append(
                    {
                        "svid": svid,
                        "constellation": CONSTELLATION_NAMES.get(constel, str(constel)),
                        "cn0_dbhz": round(cn0, 2),
                        "elevation_deg": round(elev, 1),
                        "azimuth_deg": round(azim, 1),
                        "flags": flags,
                    }
                )
        event.update(type="gnss_sv_status", size=sz, num_svs=num_svs, svs=svs)
    elif cat == CAT_HAL_CB and mid == CB_LOCATION:
        raw = reader.read_bytes()
        sz, flags = struct.unpack_from("<QH", raw, 0)
        lat, lon, alt = struct.unpack_from("<ddd", raw, 16)
        spd, brg, acc = struct.unpack_from("<fff", raw, 40)
        event.update(
            type="location",
            size=sz,
            flags=flags,
            has_fix=bool(flags & 0x1),
            accuracy_m=round(acc, 2),
            altitude_m=round(alt, 1),
            speed_mps=round(spd, 2),
            bearing_deg=round(brg, 1),
            lat=lat,
            lon=lon,
        )
    elif cat == CAT_HAL_CB and mid == CB_XTRA_DOWNLOAD_REQ:
        event.update(type="xtra_download_request")
    elif cat == CAT_HAL_CB and mid == CB_REQUEST_UTC_TIME:
        event.update(type="request_utc_time")
    else:
        event.update(type="other", body_len=len(body))
    return event


def read_exact(fd: int, n: int, timeout: float = 2.0) -> bytes:
    buf = bytearray()
    deadline = time.monotonic() + timeout
    while len(buf) < n:
        rem = deadline - time.monotonic()
        if rem <= 0:
            raise TimeoutError(f"timeout reading {n}B (got {len(buf)}B)")
        ready, _, _ = select.select([fd], [], [], rem)
        if not ready:
            continue
        chunk = os.read(fd, n - len(buf))
        if not chunk:
            raise EOFError(f"EOF after {len(buf)}/{n}B")
        buf.extend(chunk)
    return bytes(buf)


def run_session(nv_dir: str, duration_s: int, redact_location: bool = True) -> int:
    pipe_to_gpsd = os.path.join(nv_dir, ".gps.interface.pipe.to_gpsd")
    pipe_to_jni = os.path.join(nv_dir, ".gps.interface.pipe.to_jni")

    for path in (pipe_to_gpsd, pipe_to_jni):
        if not os.path.exists(path):
            os.mkfifo(path, 0o660)

    print(f"[gnss] Opening {pipe_to_gpsd} O_WRONLY...", flush=True)
    fd_w = os.open(pipe_to_gpsd, os.O_WRONLY)
    print(f"[gnss] Opening {pipe_to_jni} O_RDONLY...", flush=True)
    fd_r = os.open(pipe_to_jni, os.O_RDONLY)
    print(f"[gnss] Handshake complete (fd_w={fd_w}, fd_r={fd_r})", flush=True)

    os.write(fd_w, build_init_cmd())
    time.sleep(0.2)
    os.write(fd_w, build_set_position_mode_cmd())
    time.sleep(0.2)
    os.write(fd_w, build_start_cmd())
    print(f"[gnss] Session started (STANDALONE/PERIODIC/1000ms), listening {duration_s}s...", flush=True)

    counts: dict[str, int] = {}
    end_time = time.monotonic() + duration_s
    try:
        while time.monotonic() < end_time:
            rem = max(0.05, min(1.0, end_time - time.monotonic()))
            ready, _, _ = select.select([fd_r], [], [], rem)
            if not ready:
                continue
            hdr = read_exact(fd_r, 4, timeout=2.0)
            (tlen,) = struct.unpack("<I", hdr)
            if tlen < 4 or tlen > IPC_MAX_MSG_LEN:
                print(f"[gnss] Invalid IPC length {tlen}", flush=True)
                break
            body = read_exact(fd_r, tlen - 4, timeout=2.0)
            ev = decode_ipc_body(body)
            key = ev["type"]
            counts[key] = counts.get(key, 0) + 1
            ts = time.strftime("%H:%M:%S")
            if key == "nmea":
                print(f"[{ts}] NMEA: {ev['sentence']}", flush=True)
            elif key == "gnss_sv_status":
                sv_str = " ".join(
                    f"{s['constellation']}{s['svid']}(cn0={s['cn0_dbhz']})"
                    for s in ev["svs"]
                )
                print(f"[{ts}] GNSS_SV_STATUS: num_svs={ev['num_svs']} {sv_str}", flush=True)
            elif key == "location":
                if redact_location:
                    print(
                        f"[{ts}] LOCATION: has_fix={ev['has_fix']} acc={ev['accuracy_m']}m [coords redacted]",
                        flush=True,
                    )
                else:
                    print(f"[{ts}] LOCATION: {ev}", flush=True)
            else:
                print(f"[{ts}] {ev}", flush=True)
    except EOFError as exc:
        print(f"[gnss] Peer closed pipe: {exc}", flush=True)
    finally:
        try:
            os.write(fd_w, build_stop_cmd())
            print("[gnss] Sent gps_stop", flush=True)
        except OSError:
            pass
        os.close(fd_w)
        os.close(fd_r)
        print(f"[gnss] Summary: {counts}", flush=True)
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Broadcom gpsd HAL IPC session client")
    parser.add_argument("--nv-dir", default=DEFAULT_NV_DIR, help="gpsd NvStorageDir")
    parser.add_argument("--duration", type=int, default=30, help="Session duration in seconds")
    parser.add_argument(
        "--show-coords",
        action="store_true",
        help="Print raw coordinates if a fix is obtained (redacted by default)",
    )
    args = parser.parse_args()
    return run_session(args.nv_dir, args.duration, redact_location=not args.show_coords)


if __name__ == "__main__":
    sys.exit(main())
