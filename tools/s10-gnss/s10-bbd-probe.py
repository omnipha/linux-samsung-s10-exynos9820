#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""
s10-bbd-probe - Broadcom BCM4773/BCM47752 BBD/SSI ROM probe for beyond2lte.

Opens /dev/ttyBCM (exposed by drivers/iio/common/ssp_sensors/ssp_bcm477x.c),
performs the Broadcom BBD transport-layer autobaud + SeqId sync handshake, and
issues the firmware-free GetVersion RPC (0x00) to confirm live ROM identity
over SPI17.

Framing, CRC-8 table, flag definitions, and RPC encoding follow:
  - Stock GPL-2.0 vendor kernel (LineageOS/android_kernel_samsung_exynos9820
    commit 4bcfb0263b21: drivers/sensorhub/brcm/bbdpl/bbd_rpc_lh.c and
    bcm_gps_regs.c)
  - Reference SM-G973F userspace (butztill/s10-linux commit d8135b24:
    userspace/sensors/s10shub.py)
  - Reference SM-G975F hub daemon (gangg111/S10Plus_Linux commit b194b70a,
    Artur Szafraniec: tools/phone/hubd/hubd.py)

Safety guarantees:
  - Strict global monotonic deadline on every open/read/write/poll step.
  - Strictly bounded writes (chunk size, EAGAIN retry cap, no zero-write loops).
  - Single non-looping sysfs writes (guards against sysfs return-0 hang bugs).
  - Complete TX/RX raw hexdump logging so unexpected ROM responses are captured.
"""

import argparse
import dataclasses
import errno
import json
import os
import select
import struct
import sys
import tty
import time
from typing import Callable, Dict, List, Optional, Sequence, Tuple

# ---------------------------------------------------------------------------
# BBD Transport Layer constants (Stock: bbd_rpc_lh.c)
# ---------------------------------------------------------------------------

XON_CHAR = 0x11
XOFF_CHAR = 0x13

ESC_CHAR = 0xB0
SOP_CHAR = 0x00
EOP_CHAR = 0x01
ESC_ESCAPE = 0x03
ESC_XON = 0x04
ESC_XOFF = 0x05

STUFF_MAP = {
    ESC_CHAR: ESC_ESCAPE,
    XON_CHAR: ESC_XON,
    XOFF_CHAR: ESC_XOFF,
}
UNSTUFF_MAP = {v: k for k, v in STUFF_MAP.items()}

FLAG_PACKET_ACK = 1 << 0       # 0x0001: detail = acked SeqId
FLAG_RELIABLE_PACKET = 1 << 1  # 0x0002: detail = reliable SeqId
FLAG_RELIABLE_ACK = 1 << 2     # 0x0004: detail = acked reliable SeqId
FLAG_RELIABLE_NACK = 1 << 3    # 0x0008: detail = last valid reliable SeqId
FLAG_MSG_LOST = 1 << 4         # 0x0010: detail = remote lost count
FLAG_MSG_GARBAGE = 1 << 5      # 0x0020: detail = remote garbage count
FLAG_SIZE_EXTENDED = 1 << 6    # 0x0040: detail = payload size MSB
FLAG_EXTENDED = 1 << 7         # 0x0080: detail = flags MSB
FLAG_INTERNAL_PACKET = 1 << 8  # 0x0100: detail = 0x00 (internal TL message)
FLAG_IGNORE_SEQID = 1 << 9     # 0x0200: detail = 0x00 (ignore SeqId jump)
KNOWN_FLAGS_MASK = 0x03FF

MAX_TL_PAYLOAD = 2048
MAX_TL_HEADER = 14
MAX_TL_FRAME = MAX_TL_PAYLOAD + MAX_TL_HEADER

# Internal TL message types (Stock: bcm_gps_regs.c; Reference: s10shub.py, hubd.py)
TL_INTERNAL_SEQID_REQ = 0x00
TL_INTERNAL_SEQID_RESP = 0x01

# RPC IDs (Stock: bbd_rpc_lh.c enum; Reference: s10shub.py, hubd.py)
RPC_GET_VERSION = 0x00
RPC_VERSION_RESPONSE = 0x03
RPC_SENSOR_REQUEST = 0x20
RPC_SENSOR_RESPONSE = 0x21

# Autobaud wake sequence (Stock: 32 x 0x80 in bcm_gps_regs.c; Ref: 36 x 0x80)
AUTOBAUD_BYTE = 0x80
DEFAULT_AUTOBAUD_LEN = 36

# Known BCM4775x B0 silicon family mask (Reference: gangg111 hubd.py)
BCM4775_FAMILY_MASK = 0x00FFFFFF
BCM4775_B0_FAMILY = 0x004775B0

# Sysfs attributes exposed by drivers/iio/common/ssp_sensors/ssp_bcm477x.c
DEFAULT_DEVICE = "/dev/ttyBCM"
DEFAULT_SYSFS_DIR = "/sys/bus/spi/devices/spi17.0"
SYSFS_ATTRS = (
    "gps_pwr_en",
    "mcu_req",
    "mcu_resp",
    "host_req",
    "shub_int",
    "batch_wake",
    "irq_count",
)

# Exit codes
RC_OK = 0
RC_ERROR = 1
RC_SYNC_TIMEOUT = 2
RC_VERSION_TIMEOUT = 3


def _build_crc8_table(poly: int = 0x4D) -> bytes:
    """Generate Broadcom BBD CRC-8 lookup table (poly 0x4D, MSB-first)."""
    table = bytearray(256)
    for i in range(256):
        crc = i
        for _ in range(8):
            if crc & 0x80:
                crc = ((crc << 1) ^ poly) & 0xFF
            else:
                crc = (crc << 1) & 0xFF
        table[i] = crc
    return bytes(table)


CRC8_TABLE = _build_crc8_table()
# Cross-check against first 16 bytes of Stock bbd_rpc_lh.c crc_table[]
assert CRC8_TABLE[:16] == bytes.fromhex("004d9ad77934e3aef2bf68258bc6115c")


def tl_crc8(data: bytes) -> int:
    """Compute BBD transport CRC-8 with final nibble swap (Stock: bbd_rpc_lh.c)."""
    crc = 0
    for b in data:
        crc = CRC8_TABLE[crc ^ b]
    return ((crc & 0x0F) << 4) | ((crc & 0xF0) >> 4)


@dataclasses.dataclass
class BbdFrame:
    """Decoded Broadcom BBD Transport Layer frame."""

    seq: int
    flags: int
    details: Dict[int, int]
    payload: bytes
    crc: int

    def flag_names(self) -> List[str]:
        names = []
        mapping = (
            (FLAG_PACKET_ACK, "ACK"),
            (FLAG_RELIABLE_PACKET, "REL"),
            (FLAG_RELIABLE_ACK, "REL_ACK"),
            (FLAG_RELIABLE_NACK, "REL_NACK"),
            (FLAG_MSG_LOST, "LOST"),
            (FLAG_MSG_GARBAGE, "GARBAGE"),
            (FLAG_INTERNAL_PACKET, "INTERNAL"),
            (FLAG_IGNORE_SEQID, "IGNORE_SEQ"),
        )
        for bit, label in mapping:
            if self.flags & bit:
                names.append(label)
        return names


def build_frame(
    seq: int,
    flags: int,
    payload: bytes = b"",
    details: Optional[Dict[int, int]] = None,
) -> bytes:
    """Encode and byte-stuff a BBD Transport Layer frame (B0 00 ... B0 01)."""
    n = len(payload)
    if n > MAX_TL_PAYLOAD:
        raise ValueError(f"payload length {n} exceeds max {MAX_TL_PAYLOAD}")

    det = details or {}
    wire_flags = flags & ~(FLAG_SIZE_EXTENDED | FLAG_EXTENDED)
    if wire_flags & ~KNOWN_FLAGS_MASK:
        raise ValueError(f"unsupported BBD TL flags: 0x{wire_flags:04x}")

    if n > 0xFF:
        wire_flags |= FLAG_SIZE_EXTENDED
    if wire_flags > 0xFF:
        wire_flags |= FLAG_EXTENDED

    crc_region = bytearray((n & 0xFF, wire_flags & 0xFF))
    for bit in range(16):
        mask = 1 << bit
        if not (wire_flags & mask):
            continue
        if mask == FLAG_SIZE_EXTENDED:
            crc_region.append((n >> 8) & 0xFF)
        elif mask == FLAG_EXTENDED:
            crc_region.append((wire_flags >> 8) & 0xFF)
        else:
            crc_region.append(det.get(mask, 0) & 0xFF)
    crc_region.extend(payload)

    crc = tl_crc8(crc_region)
    unstuffed = bytes((seq & 0xFF,)) + bytes(crc_region) + bytes((crc,))

    framed = bytearray((ESC_CHAR, SOP_CHAR))
    for b in unstuffed:
        esc = STUFF_MAP.get(b)
        if esc is not None:
            framed.append(ESC_CHAR)
            framed.append(esc)
        else:
            framed.append(b)
    framed.append(ESC_CHAR)
    framed.append(EOP_CHAR)
    return bytes(framed)


def parse_frame(unstuffed: bytes) -> Optional[BbdFrame]:
    """Validate and decode an unstuffed BBD frame (Stock: TransportLayer_PacketReceived)."""
    if len(unstuffed) < 4:
        return None
    expected_crc = tl_crc8(unstuffed[1:-1])
    actual_crc = unstuffed[-1]
    if expected_crc != actual_crc:
        return None

    seq = unstuffed[0]
    payload_len = unstuffed[1]
    rem_flags = unstuffed[2]
    all_flags = rem_flags
    pos = 3
    rem_bytes = len(unstuffed) - 4  # excludes seq, size_lo, flags_lo, crc
    details: Dict[int, int] = {}

    for bit in range(16):
        if rem_flags == 0 or rem_bytes <= 0:
            break
        mask = 1 << bit
        if not (rem_flags & mask):
            continue
        rem_flags &= ~mask
        val = unstuffed[pos]
        pos += 1
        rem_bytes -= 1
        if mask == FLAG_SIZE_EXTENDED:
            payload_len |= val << 8
        elif mask == FLAG_EXTENDED:
            rem_flags |= val << 8
            all_flags |= val << 8
        elif mask & KNOWN_FLAGS_MASK:
            details[mask] = val
        else:
            return None

    if rem_flags != 0 or payload_len != rem_bytes:
        return None

    clean_flags = all_flags & ~(FLAG_SIZE_EXTENDED | FLAG_EXTENDED)
    return BbdFrame(
        seq=seq,
        flags=clean_flags,
        details=details,
        payload=bytes(unstuffed[pos : pos + rem_bytes]),
        crc=actual_crc,
    )


class BbdStreamDecoder:
    """Streaming BBD frame decoder matching Stock bbd_parse_asic_data()."""

    WAIT_FOR_ESC_SOP = 0
    WAIT_FOR_SOP = 1
    WAIT_FOR_MSG = 2
    WAIT_FOR_EOP = 3

    def __init__(self) -> None:
        self.state = self.WAIT_FOR_ESC_SOP
        self.buf = bytearray()
        self.garbage_bytes = 0
        self.bad_frames = 0
        self.frames_decoded = 0

    def feed(self, data: bytes) -> List[BbdFrame]:
        out: List[BbdFrame] = []
        for b in data:
            if b == XON_CHAR or b == XOFF_CHAR:
                continue

            if self.state == self.WAIT_FOR_ESC_SOP:
                if b == ESC_CHAR:
                    self.state = self.WAIT_FOR_SOP
                else:
                    self.garbage_bytes += 1
            elif self.state == self.WAIT_FOR_SOP:
                if b == SOP_CHAR:
                    self.state = self.WAIT_FOR_MSG
                    self.buf.clear()
                elif b == ESC_CHAR:
                    self.garbage_bytes += 1
                else:
                    self.garbage_bytes += 2
                    self.state = self.WAIT_FOR_ESC_SOP
            elif self.state == self.WAIT_FOR_MSG:
                if b == ESC_CHAR:
                    self.state = self.WAIT_FOR_EOP
                elif len(self.buf) < MAX_TL_FRAME:
                    self.buf.append(b)
                else:
                    self.bad_frames += 1
                    self.buf.clear()
                    self.state = self.WAIT_FOR_ESC_SOP
            else:  # WAIT_FOR_EOP
                if b == EOP_CHAR:
                    frame = parse_frame(bytes(self.buf))
                    if frame is None:
                        self.bad_frames += 1
                    else:
                        self.frames_decoded += 1
                        out.append(frame)
                    self.buf.clear()
                    self.state = self.WAIT_FOR_ESC_SOP
                elif b in UNSTUFF_MAP:
                    if len(self.buf) < MAX_TL_FRAME:
                        self.buf.append(UNSTUFF_MAP[b])
                        self.state = self.WAIT_FOR_MSG
                    else:
                        self.bad_frames += 1
                        self.buf.clear()
                        self.state = self.WAIT_FOR_ESC_SOP
                elif b == SOP_CHAR:
                    # Missed previous EOP; start new packet cleanly
                    self.bad_frames += 1
                    self.buf.clear()
                    self.state = self.WAIT_FOR_MSG
                elif b == ESC_CHAR:
                    self.bad_frames += 1
                    self.buf.clear()
                    self.state = self.WAIT_FOR_SOP
                else:
                    self.bad_frames += 1
                    self.buf.clear()
                    self.state = self.WAIT_FOR_ESC_SOP
        return out


# ---------------------------------------------------------------------------
# BBD RPC encoding / decoding (Stock: bbd_rpc_lh.c)
# ---------------------------------------------------------------------------

def _encode_var15(val: int) -> bytes:
    if val < 0 or val >= 0x8000:
        raise ValueError(f"RPC 15-bit value out of range: {val}")
    if val < 0x80:
        return bytes((val,))
    return bytes((0x80 | (val >> 8), val & 0xFF))


def encode_rpc(rpc_id: int, body: bytes = b"") -> bytes:
    """Encode a single BBD RPC record: [RpcId][RpcLen][Body]."""
    return _encode_var15(rpc_id) + _encode_var15(len(body)) + body


def decode_rpcs(payload: bytes) -> Optional[List[Tuple[int, bytes]]]:
    """Decode concatenated RPC records (Stock: BbdBridge_CheckPacketSanity)."""
    rpcs: List[Tuple[int, bytes]] = []
    pos = 0
    n = len(payload)
    while pos < n:
        rpc_id = payload[pos]
        pos += 1
        if rpc_id & 0x80:
            if pos >= n:
                return None
            rpc_id = ((rpc_id & 0x7F) << 8) | payload[pos]
            pos += 1
        if pos >= n:
            return None
        rpc_len = payload[pos]
        pos += 1
        if rpc_len & 0x80:
            if pos >= n:
                return None
            rpc_len = ((rpc_len & 0x7F) << 8) | payload[pos]
            pos += 1
        if pos + rpc_len > n:
            return None
        rpcs.append((rpc_id, bytes(payload[pos : pos + rpc_len])))
        pos += rpc_len
    return rpcs


def parse_version_response(body: bytes) -> Dict[str, object]:
    """Decode RPC 0x03 VersionResponse body (Reference: s10shub.py, hubd.py)."""
    result: Dict[str, object] = {
        "raw_len": len(body),
        "raw_hex": body.hex(),
    }
    if len(body) >= 12:
        asic_ver, rom_ver, patch_level = struct.unpack_from("<III", body, 0)
        result["asic_version"] = asic_ver
        result["asic_version_hex"] = f"0x{asic_ver:08x}"
        result["rom_version"] = rom_ver
        result["rom_version_hex"] = f"0x{rom_ver:08x}"
        result["patch_level"] = patch_level
        result["bcm4775_b0_family"] = (
            (asic_ver & BCM4775_FAMILY_MASK) == BCM4775_B0_FAMILY
        )
        if len(body) > 12:
            result["extra_hex"] = body[12:].hex()
    elif len(body) >= 4:
        asic_ver = struct.unpack_from("<I", body, 0)[0]
        result["asic_version"] = asic_ver
        result["asic_version_hex"] = f"0x{asic_ver:08x}"
        result["short_response"] = True
    else:
        result["short_response"] = True
    return result


# ---------------------------------------------------------------------------
# Hexdump & strictly bounded sysfs / device I/O
# ---------------------------------------------------------------------------

def format_hexdump(data: bytes, prefix: str = "", max_bytes: int = 256) -> str:
    """Format bytes as a compact offset + hex + ASCII dump."""
    if not data:
        return f"{prefix}<empty>"
    shown = data[:max_bytes]
    lines: List[str] = []
    for off in range(0, len(shown), 16):
        chunk = shown[off : off + 16]
        hex_part = " ".join(f"{b:02x}" for b in chunk)
        ascii_part = "".join(chr(b) if 0x20 <= b <= 0x7E else "." for b in chunk)
        lines.append(f"{prefix}{off:04x}: {hex_part:<47}  |{ascii_part}|")
    if len(data) > max_bytes:
        lines.append(f"{prefix}... ({len(data) - max_bytes} more bytes truncated)")
    return "\n".join(lines)


def read_sysfs_attrs(sysfs_dir: str) -> Dict[str, str]:
    """Read ssp_bcm477x sysfs diagnostic attributes with single bounded reads."""
    out: Dict[str, str] = {}
    if not sysfs_dir or not os.path.isdir(sysfs_dir):
        return out
    for name in SYSFS_ATTRS:
        path = os.path.join(sysfs_dir, name)
        if not os.path.exists(path):
            continue
        fd = -1
        try:
            fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK)
            raw = os.read(fd, 64)
            out[name] = raw.decode("ascii", errors="replace").strip()
        except OSError as exc:
            out[name] = f"<err:{exc.errno}>"
        finally:
            if fd >= 0:
                os.close(fd)
    return out


def write_sysfs_once(path: str, value: str) -> None:
    """Perform exactly one non-looping write to a sysfs attribute.

    Never retries or loops on short/zero writes (guards against kernel sysfs
    stores returning 0, which caused unbounded retry hangs on SM-G975F).
    """
    payload = value.encode("ascii")
    fd = os.open(path, os.O_WRONLY)
    try:
        written = os.write(fd, payload)
        if written <= 0 or written != len(payload):
            raise OSError(
                errno.EIO,
                f"sysfs write to {path} returned {written}/{len(payload)}",
            )
    finally:
        os.close(fd)


def bounded_sleep(seconds: float, deadline: float, clock: Callable[[], float] = time.monotonic) -> None:
    """Sleep up to `seconds`, never exceeding `deadline`."""
    rem = deadline - clock()
    if rem <= 0:
        return
    time.sleep(min(seconds, rem))


def write_bounded(
    fd: int,
    data: bytes,
    deadline: float,
    max_chunk: int = 1024,
    max_eagain_retries: int = 8,
    clock: Callable[[], float] = time.monotonic,
) -> int:
    """Write `data` to non-blocking fd with strict chunk, retry, and deadline caps."""
    if not data:
        return 0
    poller = select.poll()
    poller.register(fd, select.POLLOUT)

    total = 0
    view = memoryview(data)
    while total < len(data):
        rem_time = deadline - clock()
        if rem_time <= 0:
            raise TimeoutError(f"write deadline exceeded after {total}/{len(data)} bytes")

        chunk = view[total : total + max_chunk]
        retries = 0
        while True:
            rem_time = deadline - clock()
            if rem_time <= 0:
                raise TimeoutError(f"write deadline exceeded after {total}/{len(data)} bytes")
            wait_ms = max(1, min(100, int(rem_time * 1000)))
            events = poller.poll(wait_ms)
            if not events:
                continue
            _, ev = events[0]
            if ev & (select.POLLERR | select.POLLHUP | select.POLLNVAL):
                raise OSError(errno.EIO, f"poll error on write (revents=0x{ev:x})")
            try:
                n = os.write(fd, chunk)
            except BlockingIOError:
                retries += 1
                if retries > max_eagain_retries:
                    raise TimeoutError(
                        f"write EAGAIN cap ({max_eagain_retries}) reached at {total}/{len(data)} bytes"
                    )
                bounded_sleep(0.02, deadline, clock=clock)
                continue
            except OSError as exc:
                if exc.errno in (errno.EAGAIN, errno.EWOULDBLOCK):
                    retries += 1
                    if retries > max_eagain_retries:
                        raise TimeoutError(
                            f"write EAGAIN cap ({max_eagain_retries}) reached at {total}/{len(data)} bytes"
                        )
                    bounded_sleep(0.02, deadline, clock=clock)
                    continue
                raise

            if n <= 0:
                raise OSError(errno.EIO, f"zero-byte write at {total}/{len(data)}")
            total += n
            break
    return total


def read_chunk(
    fd: int,
    deadline: float,
    slice_timeout: float = 0.05,
    max_bytes: int = 4096,
    clock: Callable[[], float] = time.monotonic,
) -> bytes:
    """Wait up to min(slice_timeout, remaining deadline) and read available bytes."""
    rem_time = deadline - clock()
    if rem_time <= 0:
        return b""
    wait_s = min(slice_timeout, rem_time)
    wait_ms = max(1, int(wait_s * 1000))

    poller = select.poll()
    poller.register(fd, select.POLLIN)
    events = poller.poll(wait_ms)
    if not events:
        return b""
    _, ev = events[0]
    if ev & select.POLLIN:
        try:
            return os.read(fd, max_bytes)
        except BlockingIOError:
            return b""
        except OSError as exc:
            if exc.errno in (errno.EAGAIN, errno.EWOULDBLOCK):
                return b""
            if exc.errno == errno.EIO:
                return b""
            raise
    if ev & (select.POLLHUP | select.POLLERR | select.POLLNVAL):
        return b""
    return b""


# ---------------------------------------------------------------------------
# Probe runner
# ---------------------------------------------------------------------------

@dataclasses.dataclass
class ProbeConfig:
    device: str = DEFAULT_DEVICE
    sysfs_dir: Optional[str] = DEFAULT_SYSFS_DIR
    total_timeout: float = 8.0
    autobaud_len: int = DEFAULT_AUTOBAUD_LEN
    autobaud_delay: float = 0.05
    sync_retries: int = 6
    sync_interval: float = 0.25
    version_retries: int = 4
    version_interval: float = 0.40
    power_cycle: bool = False
    reset_on_retry: bool = False
    power_low_delay: float = 0.10
    power_high_delay: float = 0.30
    verbose_hex: bool = True


@dataclasses.dataclass
class ProbeResult:
    rc: int
    status: str
    synced: bool = False
    sync_id: Optional[int] = None
    sync_payload_hex: Optional[str] = None
    version: Optional[Dict[str, object]] = None
    tx_bytes: int = 0
    rx_bytes: int = 0
    frames_decoded: int = 0
    bad_frames: int = 0
    garbage_bytes: int = 0
    rx_raw_hex_sample: str = ""
    rpcs_seen: List[Dict[str, object]] = dataclasses.field(default_factory=list)
    sysfs_before: Dict[str, str] = dataclasses.field(default_factory=dict)
    sysfs_after: Dict[str, str] = dataclasses.field(default_factory=dict)
    elapsed_ms: int = 0
    error: Optional[str] = None


def _power_cycle_sysfs(
    sysfs_dir: str,
    deadline: float,
    low_delay: float,
    high_delay: float,
    log: Callable[[str], None],
) -> None:
    pwr_path = os.path.join(sysfs_dir, "gps_pwr_en")
    log(f"sysfs: power-cycling {pwr_path} (0 -> {low_delay:.2f}s -> 1 -> {high_delay:.2f}s)")
    write_sysfs_once(pwr_path, "0")
    bounded_sleep(low_delay, deadline)
    write_sysfs_once(pwr_path, "1")
    bounded_sleep(high_delay, deadline)


def _ensure_power_enabled(
    sysfs_dir: str,
    before: Dict[str, str],
    cfg: ProbeConfig,
    deadline: float,
    log: Callable[[str], None],
) -> bool:
    """Ensure gps_pwr_en is high if sysfs is present; return True if toggled."""
    if not sysfs_dir or not os.path.isdir(sysfs_dir):
        return False
    pwr_path = os.path.join(sysfs_dir, "gps_pwr_en")
    if not os.path.exists(pwr_path):
        return False

    if cfg.power_cycle:
        _power_cycle_sysfs(sysfs_dir, deadline, cfg.power_low_delay, cfg.power_high_delay, log)
        return True

    if before.get("gps_pwr_en") == "0":
        log(f"sysfs: {pwr_path} is 0; asserting 1 and waiting {cfg.power_high_delay:.2f}s")
        write_sysfs_once(pwr_path, "1")
        bounded_sleep(cfg.power_high_delay, deadline)
        return True

    return False


def run_probe(
    cfg: ProbeConfig,
    log: Callable[[str], None] = lambda msg: print(msg, flush=True),
) -> ProbeResult:
    """Execute BBD autobaud + transport sync + GetVersion probe on cfg.device."""
    t_start = time.monotonic()
    deadline = t_start + max(0.2, cfg.total_timeout)
    res = ProbeResult(rc=RC_ERROR, status="ERROR")

    sysfs_dir = cfg.sysfs_dir if (cfg.sysfs_dir and os.path.isdir(cfg.sysfs_dir)) else None
    if sysfs_dir:
        res.sysfs_before = read_sysfs_attrs(sysfs_dir)
        log(f"sysfs before: {res.sysfs_before}")

    did_reset = False
    try:
        if sysfs_dir:
            did_reset = _ensure_power_enabled(sysfs_dir, res.sysfs_before, cfg, deadline, log)
    except OSError as exc:
        res.error = f"sysfs power setup failed: {exc}"
        res.elapsed_ms = int((time.monotonic() - t_start) * 1000)
        log(f"ERROR: {res.error}")
        return res

    fd = -1
    raw_rx_capture = bytearray()
    decoder = BbdStreamDecoder()
    tx_seq = 0
    tx_rel = 0
    rx_seq: Optional[int] = None
    rx_rel: Optional[int] = None

    def send_bytes(label: str, data: bytes) -> None:
        nonlocal res
        n = write_bounded(fd, data, deadline)
        res.tx_bytes += n
        log(f"TX [{label}] ({n} B): {data.hex()}")
        if cfg.verbose_hex and len(data) > 32:
            log(format_hexdump(data, prefix="  tx "))

    def send_tl_frame(
        label: str,
        flags: int,
        payload: bytes = b"",
        details: Optional[Dict[int, int]] = None,
    ) -> bytes:
        nonlocal tx_seq
        frame = build_frame(tx_seq, flags, payload, details)
        seq_used = tx_seq
        tx_seq = (tx_seq + 1) & 0xFF
        send_bytes(f"{label} seq={seq_used} flags=0x{flags:03x}", frame)
        return frame

    def handle_incoming_frame(frame: BbdFrame) -> None:
        nonlocal rx_seq, rx_rel
        rx_seq = frame.seq
        det_str = {f"0x{k:x}": v for k, v in frame.details.items()}
        log(
            f"RX FRAME: seq={frame.seq} flags=0x{frame.flags:03x} "
            f"({','.join(frame.flag_names()) or 'DATA'}) details={det_str} "
            f"len={len(frame.payload)} crc=0x{frame.crc:02x} "
            f"payload={frame.payload.hex()}"
        )
        if frame.flags & FLAG_RELIABLE_PACKET:
            rel_nr = frame.details.get(FLAG_RELIABLE_PACKET, 0)
            rx_rel = rel_nr
            send_tl_frame(
                "REL_ACK",
                FLAG_PACKET_ACK | FLAG_RELIABLE_ACK,
                b"",
                {FLAG_PACKET_ACK: frame.seq, FLAG_RELIABLE_ACK: rel_nr},
            )
        if frame.flags & FLAG_INTERNAL_PACKET:
            if len(frame.payload) == 2 and frame.payload[0] == TL_INTERNAL_SEQID_REQ:
                # Polite reply if ROM initiates a SeqIdRequest
                req_id = frame.payload[1]
                last_rx_rel = 0xFF if rx_rel is None else rx_rel
                resp_pl = bytes(
                    (
                        TL_INTERNAL_SEQID_RESP,
                        req_id,
                        frame.seq,
                        0,
                        last_rx_rel,
                        tx_seq,
                        tx_rel,
                        (tx_rel - 1) & 0xFF,
                    )
                )
                send_tl_frame("SEQID_RESP", FLAG_INTERNAL_PACKET, resp_pl)

    def poll_and_decode(wait_until: float) -> List[BbdFrame]:
        frames: List[BbdFrame] = []
        stop_at = min(wait_until, deadline)
        while time.monotonic() < stop_at:
            chunk = read_chunk(fd, stop_at, slice_timeout=0.05)
            if not chunk:
                continue
            res.rx_bytes += len(chunk)
            if len(raw_rx_capture) < 4096:
                raw_rx_capture.extend(chunk[: 4096 - len(raw_rx_capture)])
            log(f"RX RAW ({len(chunk)} B):")
            log(format_hexdump(chunk, prefix="  rx "))
            decoded = decoder.feed(chunk)
            for f in decoded:
                handle_incoming_frame(f)
                frames.append(f)
            if frames:
                break
        return frames

    def attempt_sync_pass(pass_label: str) -> bool:
        nonlocal tx_seq, tx_rel, rx_seq, rx_rel
        # Send autobaud wake sequence (0x80 x N)
        if cfg.autobaud_len > 0:
            send_bytes(f"AUTOBAUD({pass_label})", bytes((AUTOBAUD_BYTE,)) * cfg.autobaud_len)
            bounded_sleep(cfg.autobaud_delay, deadline)

        sent_sync_ids: List[int] = []
        sync_id = 1
        for attempt in range(1, cfg.sync_retries + 1):
            if time.monotonic() >= deadline:
                break
            sent_sync_ids.append(sync_id)
            send_tl_frame(
                f"SYNC({pass_label})#{attempt} id={sync_id}",
                FLAG_INTERNAL_PACKET | FLAG_IGNORE_SEQID,
                bytes((TL_INTERNAL_SEQID_REQ, sync_id)),
            )
            step_end = min(time.monotonic() + cfg.sync_interval, deadline)
            while time.monotonic() < step_end:
                frames = poll_and_decode(step_end)
                for f in frames:
                    pl = f.payload
                    if (
                        (f.flags & FLAG_INTERNAL_PACKET)
                        and len(pl) >= 7
                        and pl[0] == TL_INTERNAL_SEQID_RESP
                        and pl[1] in sent_sync_ids
                    ):
                        tx_seq = (pl[2] + 1) & 0xFF
                        tx_rel = (pl[4] + 1) & 0xFF
                        if len(pl) >= 7:
                            rx_seq = pl[5]
                            rx_rel = (pl[6] - 1) & 0xFF
                        res.synced = True
                        res.sync_id = pl[1]
                        res.sync_payload_hex = pl.hex()
                        log(
                            f"SYNC OK: sync_id={pl[1]} next_tx_seq={tx_seq} "
                            f"next_tx_rel={tx_rel} remote_tx_seq={rx_seq}"
                        )
                        return True
            sync_id = (sync_id % 255) + 1
        return False

    try:
        log(f"opening {cfg.device} (O_RDWR|O_NONBLOCK|O_NOCTTY, timeout={cfg.total_timeout:.2f}s)")
        fd = os.open(cfg.device, os.O_RDWR | os.O_NONBLOCK | os.O_NOCTTY)
        if os.isatty(fd):
            tty.setraw(fd)
            log(f"configured raw mode on tty/pty {cfg.device}")

        # Drain any stale bytes already queued in kfifo / PTY
        drain_end = min(time.monotonic() + 0.03, deadline)
        stale = read_chunk(fd, drain_end, slice_timeout=0.03)
        if stale:
            res.rx_bytes += len(stale)
            raw_rx_capture.extend(stale[:4096])
            log(f"RX STALE ({len(stale)} B):")
            log(format_hexdump(stale, prefix="  stale "))
            for f in decoder.feed(stale):
                handle_incoming_frame(f)

        # Phase 1: Autobaud + Transport Sync
        synced = attempt_sync_pass("pass1")
        if (
            not synced
            and cfg.reset_on_retry
            and sysfs_dir
            and not did_reset
            and (deadline - time.monotonic()) >= 1.5
        ):
            log("sync pass1 failed; performing single bounded gps_pwr_en reset and retrying once")
            _power_cycle_sysfs(
                sysfs_dir, deadline, cfg.power_low_delay, cfg.power_high_delay, log
            )
            did_reset = True
            tx_seq = 0
            tx_rel = 0
            synced = attempt_sync_pass("pass2")

        if not synced:
            res.rc = RC_SYNC_TIMEOUT
            res.status = "SYNC_TIMEOUT"
            log("RESULT: SYNC_TIMEOUT (no valid BBD SeqIdResponse received)")
            return res

        # Phase 2: Send GetVersion RPC (0x00) inside a RELIABLE frame
        get_ver_rpc = encode_rpc(RPC_GET_VERSION, b"")
        rel_id = tx_rel
        tx_rel = (tx_rel + 1) & 0xFF
        rel_acked = False

        for attempt in range(1, cfg.version_retries + 1):
            if time.monotonic() >= deadline:
                break
            if not rel_acked:
                send_tl_frame(
                    f"GET_VERSION#{attempt} rel={rel_id}",
                    FLAG_RELIABLE_PACKET,
                    get_ver_rpc,
                    {FLAG_RELIABLE_PACKET: rel_id},
                )
            step_end = min(time.monotonic() + cfg.version_interval, deadline)
            while time.monotonic() < step_end:
                frames = poll_and_decode(step_end)
                for f in frames:
                    if (
                        (f.flags & FLAG_RELIABLE_ACK)
                        and f.details.get(FLAG_RELIABLE_ACK) == rel_id
                    ):
                        rel_acked = True
                        log(f"GET_VERSION reliable ACK received (rel={rel_id})")
                    if (f.flags & FLAG_INTERNAL_PACKET) or not f.payload:
                        continue
                    rpcs = decode_rpcs(f.payload)
                    if rpcs is None:
                        log(f"WARN: non-RPC payload in frame seq={f.seq}: {f.payload.hex()}")
                        continue
                    for rpc_id, body in rpcs:
                        log(f"RX RPC: id=0x{rpc_id:02x} len={len(body)} body={body.hex()}")
                        res.rpcs_seen.append(
                            {"rpc_id": rpc_id, "len": len(body), "body_hex": body.hex()}
                        )
                        if rpc_id == RPC_VERSION_RESPONSE:
                            ver = parse_version_response(body)
                            res.version = ver
                            res.rc = RC_OK
                            res.status = "OK"
                            log(f"RESULT: OK version={ver}")
                            return res

        res.rc = RC_VERSION_TIMEOUT
        res.status = "VERSION_TIMEOUT"
        log("RESULT: VERSION_TIMEOUT (synced, but no VersionResponse RPC 0x03 received)")
        return res

    except TimeoutError as exc:
        res.error = str(exc)
        res.rc = RC_SYNC_TIMEOUT if not res.synced else RC_VERSION_TIMEOUT
        res.status = "SYNC_TIMEOUT" if not res.synced else "VERSION_TIMEOUT"
        log(f"RESULT: {res.status} ({res.error})")
        return res
    except OSError as exc:
        res.error = f"OS error ({errno.errorcode.get(exc.errno, exc.errno)}): {exc}"
        res.rc = RC_ERROR
        res.status = "ERROR"
        log(f"RESULT: ERROR ({res.error})")
        return res
    finally:
        if fd >= 0:
            try:
                os.close(fd)
            except OSError:
                pass
        res.frames_decoded = decoder.frames_decoded
        res.bad_frames = decoder.bad_frames
        res.garbage_bytes = decoder.garbage_bytes
        res.rx_raw_hex_sample = raw_rx_capture[:256].hex()
        res.elapsed_ms = int((time.monotonic() - t_start) * 1000)
        if sysfs_dir:
            res.sysfs_after = read_sysfs_attrs(sysfs_dir)
            log(f"sysfs after: {res.sysfs_after}")
        log(
            f"summary: status={res.status} rc={res.rc} elapsed_ms={res.elapsed_ms} "
            f"tx_bytes={res.tx_bytes} rx_bytes={res.rx_bytes} "
            f"frames={res.frames_decoded} bad_frames={res.bad_frames} "
            f"garbage={res.garbage_bytes}"
        )


def build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog="s10-bbd-probe",
        description="Firmware-free BCM4773/BCM47752 BBD sync + GetVersion ROM probe.",
    )
    p.add_argument(
        "--device",
        default=DEFAULT_DEVICE,
        help=f"SSI character device or PTY path (default: {DEFAULT_DEVICE})",
    )
    p.add_argument(
        "--sysfs-dir",
        default=DEFAULT_SYSFS_DIR,
        help=f"ssp_bcm477x sysfs directory (default: {DEFAULT_SYSFS_DIR})",
    )
    p.add_argument(
        "--no-sysfs",
        action="store_true",
        help="Do not read or touch ssp_bcm477x sysfs attributes",
    )
    p.add_argument(
        "--timeout",
        type=float,
        default=8.0,
        help="Hard overall deadline in seconds (default: 8.0)",
    )
    p.add_argument(
        "--autobaud-len",
        type=int,
        default=DEFAULT_AUTOBAUD_LEN,
        help=f"Number of 0x80 autobaud bytes to send (default: {DEFAULT_AUTOBAUD_LEN})",
    )
    p.add_argument(
        "--autobaud-delay",
        type=float,
        default=0.05,
        help="Delay after autobaud bytes in seconds (default: 0.05)",
    )
    p.add_argument(
        "--sync-retries",
        type=int,
        default=6,
        help="Maximum SeqIdRequest attempts per pass (default: 6)",
    )
    p.add_argument(
        "--sync-interval",
        type=float,
        default=0.25,
        help="Per-attempt wait for SeqIdResponse in seconds (default: 0.25)",
    )
    p.add_argument(
        "--version-retries",
        type=int,
        default=4,
        help="Maximum GetVersion RPC attempts (default: 4)",
    )
    p.add_argument(
        "--version-interval",
        type=float,
        default=0.40,
        help="Per-attempt wait for VersionResponse in seconds (default: 0.40)",
    )
    p.add_argument(
        "--power-cycle",
        action="store_true",
        help="Toggle gps_pwr_en 0 -> 1 before probing (requires --sysfs-dir)",
    )
    p.add_argument(
        "--reset-on-retry",
        action="store_true",
        help="If first sync pass times out, perform one bounded gps_pwr_en reset and retry",
    )
    p.add_argument(
        "--json",
        action="store_true",
        help="Emit machine-readable JSON summary to stdout (logs go to stderr)",
    )
    p.add_argument(
        "--quiet-hex",
        action="store_true",
        help="Suppress verbose multi-line TX hexdumps",
    )
    return p


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = build_arg_parser().parse_args(argv)
    cfg = ProbeConfig(
        device=args.device,
        sysfs_dir=None if args.no_sysfs else args.sysfs_dir,
        total_timeout=args.timeout,
        autobaud_len=args.autobaud_len,
        autobaud_delay=args.autobaud_delay,
        sync_retries=args.sync_retries,
        sync_interval=args.sync_interval,
        version_retries=args.version_retries,
        version_interval=args.version_interval,
        power_cycle=args.power_cycle,
        reset_on_retry=args.reset_on_retry,
        verbose_hex=not args.quiet_hex,
    )

    log_stream = sys.stderr if args.json else sys.stdout
    result = run_probe(cfg, log=lambda m: print(m, file=log_stream, flush=True))

    if args.json:
        print(json.dumps(dataclasses.asdict(result), indent=2), flush=True)

    return result.rc


if __name__ == "__main__":
    sys.exit(main())
