#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""
s10-bt-setup - Bluetooth patchram + stable public BD_ADDR setup for beyond2lte.

On Samsung Galaxy S10+ (SM-G975F, beyond2lte):
  1. CONFIG_BT_HCIUART_BCM=y probes serdev serial0-0 in early boot before
     switch_root, missing /lib/firmware/brcm/BCM4362A2.samsung,beyond2lte.hcd
     and leaving hci0 on unpatched ROM build 0000 (hci_revision=0, default
     BD_ADDR AA:AA:AA:AA:AA:AA). Rebinding serial0-0 after rootfs mount loads
     the device-private .hcd patchram (build 0173, hci_revision=173).
  2. Even after patchram, BCM4375B1 has no per-unit OTP/efuse BD_ADDR and
     reports Broadcom chip default 43:75:B1:00:1F:AC. Stock firmware stores the
     unit's public BD_ADDR in PARTLABEL=efs (/bluetooth/bt_addr, 17-byte ASCII)
     and writes it via Broadcom HCI vendor command 0xFC01 (btbcm_set_bdaddr).

This helper uses only the Python 3 standard library and the Linux Bluetooth
MGMT kernel socket (AF_BLUETOOTH, HCI_CHANNEL_CONTROL) — no btmgmt, hciconfig,
or hciattach binary is required.

Privacy policy: raw BD_ADDR values are NEVER printed to stdout, stderr, or logs.
Only boolean classifications and equality comparisons are emitted.
Audio (A2DP/HFP/SCO) is explicitly out of scope and untouched.
"""

import argparse
import ctypes
import errno
import fcntl
import os
import re
import select
import stat
import struct
import subprocess
import sys
import tempfile
import time

PROG = "s10-bt-setup"

# Linux Bluetooth MGMT constants (include/net/bluetooth/bluetooth.h, mgmt.h)
AF_BLUETOOTH = 31
SOCK_RAW = 3
BTPROTO_HCI = 1
HCI_DEV_NONE = 0xFFFF
HCI_CHANNEL_CONTROL = 3

MGMT_EV_CMD_COMPLETE = 0x0001
MGMT_EV_CMD_STATUS = 0x0002

MGMT_STATUS_SUCCESS = 0x00
MGMT_STATUS_INVALID_INDEX = 0x11

MGMT_OP_READ_INFO = 0x0004
MGMT_OP_SET_POWERED = 0x0005
MGMT_OP_READ_CONFIG_INFO = 0x0037
MGMT_OP_SET_PUBLIC_ADDRESS = 0x0039

MGMT_SETTING_POWERED = 1 << 0

# Known Broadcom unconfigured / default BD_ADDRs (drivers/bluetooth/btbcm.c
# plus measured BCM4375B1 post-patchram default 43:75:B1:00:1F:AC).
KNOWN_DEFAULT_BDADDRS = {
    "00:00:00:00:00:00": "all-zero",
    "FF:FF:FF:FF:FF:FF": "broadcast",
    "00:20:70:02:A0:00": "bcm20702a0-default",
    "20:70:02:A0:00:00": "bcm20702a1-default",
    "20:76:A0:00:56:79": "bcm2076b1-default",
    "43:24:B3:00:00:00": "bcm4324b3-default",
    "43:30:B1:00:00:00": "bcm4330b1-default",
    "43:34:B0:00:00:00": "bcm4334b0-default",
    "43:45:C5:00:1F:AC": "bcm4345c5-default",
    "43:43:A0:12:1F:AC": "bcm43430a0-default",
    "AA:AA:AA:AA:AA:AA": "bcm43430a1-default",
    "43:34:1B:00:1F:AC": "bcm43341b-default",
    "43:75:B1:00:1F:AC": "bcm4375b1-default",
}

DEFAULT_BDADDR_FILE = "/etc/bluetooth/beyond2lte-bdaddr"
DEFAULT_FW_DIRS = "/lib/firmware/brcm:/usr/lib/firmware/brcm"
DEFAULT_FW_NAMES = (
    "BCM4362A2.samsung,beyond2lte.hcd",
    "BCM4362A2.hcd",
    "BCM.samsung,beyond2lte.hcd",
    "BCM.hcd",
)
BT_DRIVER_NAME = "hci_uart_bcm"
BT_OF_COMPAT = "brcm,bcm4329-bt"

DEFAULT_APPLY_ATTEMPTS = 3
DEFAULT_FALLBACK_APPLY_ATTEMPTS = 2
DEFAULT_ATTEMPT_TIMEOUT = 45.0
DEFAULT_POLL_INTERVAL = 0.05
DEFAULT_HCI_WAIT_TIMEOUT = 10.0
# Keep total setup runtime strictly below beyond2lte-bt-setup.service
# TimeoutStartSec=600 (60 s safety headroom).
DEFAULT_SETUP_BUDGET = 540.0
FALLBACK_RESERVE_SECONDS = 120.0
MIN_FALLBACK_BUDGET = 15.0

BDADDR_RE = re.compile(r"^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$")


class MgmtIndexUnavailableError(TimeoutError):
    """Raised when an HCI MGMT index remains unavailable (HCI_SETUP/HCI_CONFIG, status 0x11)."""


class BdaddrApplyError(RuntimeError):
    """Raised when apply_public_bdaddr exhausts all attempts."""

    def __init__(self, message: str, last_exc=None, mgmt_unavailable: bool = False):
        super().__init__(message)
        self.last_exc = last_exc
        self.mgmt_unavailable = mgmt_unavailable


def log(msg: str) -> None:
    print(f"{PROG}: {msg}", flush=True)


def err(msg: str) -> None:
    print(f"{PROG}: ERROR: {msg}", file=sys.stderr, flush=True)


def parse_bdaddr_ascii(text: str) -> bytes:
    """Parse canonical MSB-first 'XX:XX:XX:XX:XX:XX' into 6-byte LE bdaddr_t.

    Rejects malformed, all-zero, broadcast, multicast, or known Broadcom
    default addresses. Never includes the address text in raised errors.
    """
    cleaned = text.strip().upper()
    if not BDADDR_RE.match(cleaned):
        raise ValueError("malformed BD_ADDR (expected XX:XX:XX:XX:XX:XX)")
    if cleaned in KNOWN_DEFAULT_BDADDRS:
        raise ValueError(
            f"refusing known default/invalid BD_ADDR ({KNOWN_DEFAULT_BDADDRS[cleaned]})"
        )
    octets_be = [int(part, 16) for part in cleaned.split(":")]
    if octets_be[0] & 0x01:
        raise ValueError("refusing multicast BD_ADDR (LSB of MSB octet set)")
    return bytes(reversed(octets_be))


def bdaddr_le_to_canonical(bdaddr_le: bytes) -> str:
    if len(bdaddr_le) != 6:
        raise ValueError("bdaddr_t must be 6 bytes")
    return ":".join(f"{b:02X}" for b in reversed(bdaddr_le))


def classify_bdaddr_le(bdaddr_le: bytes) -> str:
    """Return a non-identifying classification label for a 6-byte LE bdaddr_t."""
    canonical = bdaddr_le_to_canonical(bdaddr_le)
    if canonical in KNOWN_DEFAULT_BDADDRS:
        return KNOWN_DEFAULT_BDADDRS[canonical]
    msb = bdaddr_le[5]
    if msb & 0x01:
        return "multicast-invalid"
    if msb & 0x02:
        return "valid-unicast-local"
    return "valid-unicast-global"


def is_default_bdaddr_le(bdaddr_le: bytes) -> bool:
    return bdaddr_le_to_canonical(bdaddr_le) in KNOWN_DEFAULT_BDADDRS


def read_bdaddr_file(path: str) -> bytes:
    """Read and validate a device-private ASCII BD_ADDR file."""
    with open(path, "r", encoding="ascii", errors="strict") as f:
        raw = f.read(64)
    return parse_bdaddr_ascii(raw)


def find_serdev(sysfs_root: str = "/sys", explicit: str = "") -> str:
    dev_root = os.path.join(sysfs_root, "bus", "serial", "devices")
    if explicit:
        if os.path.isdir(os.path.join(dev_root, explicit)):
            return explicit
        return ""
    if not os.path.isdir(dev_root):
        return ""
    candidates = sorted(os.listdir(dev_root))
    if "serial0-0" in candidates:
        candidates.remove("serial0-0")
        candidates.insert(0, "serial0-0")
    for name in candidates:
        uevent_path = os.path.join(dev_root, name, "uevent")
        if not os.path.isfile(uevent_path):
            continue
        try:
            with open(uevent_path, "r", encoding="utf-8", errors="ignore") as f:
                lines = f.read().splitlines()
        except OSError:
            continue
        if f"OF_COMPATIBLE_0={BT_OF_COMPAT}" in lines or f"DRIVER={BT_DRIVER_NAME}" in lines:
            return name
    return ""


def find_hci(serdev: str, sysfs_root: str = "/sys") -> str:
    bt_dir = os.path.join(sysfs_root, "bus", "serial", "devices", serdev, "bluetooth")
    if not os.path.isdir(bt_dir):
        return ""
    for name in sorted(os.listdir(bt_dir)):
        if name.startswith("hci") and name[3:].isdigit():
            return name
    return ""


def ensure_bt_driver_loaded(sysfs_root: str = "/sys") -> None:
    """Load modular hci_uart on live systems if not already registered."""
    if sysfs_root != "/sys":
        return
    drv_dir = os.path.join(sysfs_root, "bus", "serial", "drivers", BT_DRIVER_NAME)
    if os.path.isdir(drv_dir):
        return
    subprocess.run(["modprobe", "-q", "hci_uart"], capture_output=True, check=False)


def wait_for_hci(
    serdev: str,
    sysfs_root: str = "/sys",
    timeout: float = DEFAULT_HCI_WAIT_TIMEOUT,
    poll_interval: float = DEFAULT_POLL_INTERVAL,
) -> str:
    """Wait briefly for a bound serdev driver to finish registering hci<N>."""
    deadline = time.monotonic() + max(0.0, timeout)
    while True:
        hci = find_hci(serdev, sysfs_root)
        if hci:
            return hci
        rem = deadline - time.monotonic()
        if rem <= 0:
            return ""
        time.sleep(min(poll_interval, rem))


def hci_index_from_name(hci_name: str) -> int:
    if not hci_name.startswith("hci") or not hci_name[3:].isdigit():
        raise ValueError(f"invalid HCI device name: {hci_name}")
    return int(hci_name[3:])


def find_firmware(fw_dirs: str = DEFAULT_FW_DIRS) -> str:
    for d in fw_dirs.split(":"):
        if not d or not os.path.isdir(d):
            continue
        for name in DEFAULT_FW_NAMES:
            p = os.path.join(d, name)
            try:
                st = os.stat(p)
            except OSError:
                continue
            if stat.S_ISREG(st.st_mode) and st.st_size > 0 and os.access(p, os.R_OK):
                return p
    return ""


def read_hci_revision(hci_name: str, debugfs_root: str = "/sys/kernel/debug"):
    p = os.path.join(debugfs_root, "bluetooth", hci_name, "hci_revision")
    try:
        with open(p, "r", encoding="ascii") as f:
            raw = f.read().strip()
        if raw.isdigit():
            return int(raw)
    except OSError:
        pass
    return None


def wait_for_hci_revision(
    hci_name: str,
    debugfs_root: str = "/sys/kernel/debug",
    timeout: int = 30,
    poll_interval: float = 0.1,
):
    """Wait for hci_revision debugfs file when HCI_SETUP is still running."""
    if not os.path.isdir(os.path.join(debugfs_root, "bluetooth")):
        return None
    deadline = time.monotonic() + timeout
    while True:
        rev = read_hci_revision(hci_name, debugfs_root)
        if rev is not None:
            return rev
        if time.monotonic() >= deadline:
            return None
        time.sleep(poll_interval)


def rebind_serdev(
    serdev: str,
    sysfs_root: str = "/sys",
    debugfs_root: str = "/sys/kernel/debug",
    timeout: int = 60,
    poll_interval: float = 1.0,
    unbind_settle: float = 1.0,
):
    drv_dir = os.path.join(sysfs_root, "bus", "serial", "drivers", BT_DRIVER_NAME)
    unbind_path = os.path.join(drv_dir, "unbind")
    bind_path = os.path.join(drv_dir, "bind")
    bound_link = os.path.join(drv_dir, serdev)

    if os.path.exists(bound_link):
        with open(unbind_path, "w", encoding="ascii") as f:
            f.write(serdev)
        waited = 0.0
        while os.path.exists(bound_link):
            if waited >= 10.0:
                raise TimeoutError(f"timed out waiting for {serdev} to unbind")
            time.sleep(poll_interval)
            waited += poll_interval
        if unbind_settle > 0:
            time.sleep(unbind_settle)

    with open(bind_path, "w", encoding="ascii") as f:
        f.write(serdev)

    debugfs_bt = os.path.isdir(os.path.join(debugfs_root, "bluetooth"))
    deadline = time.monotonic() + timeout
    while time.monotonic() <= deadline:
        hci = find_hci(serdev, sysfs_root)
        if hci:
            if debugfs_bt:
                rev = read_hci_revision(hci, debugfs_root)
                if rev is not None and rev > 0:
                    return hci, rev
            else:
                return hci, None
        time.sleep(poll_interval)
    raise TimeoutError(f"timed out waiting for patched {serdev} after {timeout}s")


class MgmtClient:
    """Minimal Linux Bluetooth MGMT control socket client using libc."""

    def __init__(self, timeout: float = 10.0):
        self.timeout = timeout
        self._libc = ctypes.CDLL("libc.so.6", use_errno=True)
        self._fd = self._libc.socket(AF_BLUETOOTH, SOCK_RAW, BTPROTO_HCI)
        if self._fd < 0:
            code = ctypes.get_errno()
            raise OSError(code, os.strerror(code), "socket(AF_BLUETOOTH)")
        addr = struct.pack("<HHH", AF_BLUETOOTH, HCI_DEV_NONE, HCI_CHANNEL_CONTROL)
        if self._libc.bind(self._fd, addr, len(addr)) != 0:
            code = ctypes.get_errno()
            os.close(self._fd)
            self._fd = -1
            raise OSError(code, os.strerror(code), "bind(HCI_CHANNEL_CONTROL)")

    def close(self) -> None:
        if self._fd >= 0:
            os.close(self._fd)
            self._fd = -1

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc, tb):
        self.close()

    def cmd(self, opcode: int, index: int, params: bytes = b""):
        pkt = struct.pack("<HHH", opcode, index, len(params)) + params
        written = os.write(self._fd, pkt)
        # Note: in Linux net/bluetooth/hci_sock.c:hci_mgmt_cmd(), early rejections
        # (such as MGMT_STATUS_INVALID_INDEX while HCI_SETUP/HCI_CONFIG is active)
        # enqueue MGMT_EV_CMD_STATUS and return 0 from write() rather than len(pkt).
        if written not in (0, len(pkt)):
            raise OSError(errno.EIO, f"short write on MGMT socket ({written}/{len(pkt)})")
        deadline = time.monotonic() + self.timeout
        while True:
            rem = deadline - time.monotonic()
            if rem <= 0:
                raise TimeoutError(f"MGMT opcode 0x{opcode:04x} timed out")
            rlist, _, _ = select.select([self._fd], [], [], rem)
            if not rlist:
                raise TimeoutError(f"MGMT opcode 0x{opcode:04x} timed out")
            data = os.read(self._fd, 2048)
            if len(data) < 9:
                continue
            ev, idx, plen = struct.unpack("<HHH", data[:6])
            if idx != index:
                continue
            if ev == MGMT_EV_CMD_COMPLETE:
                cmd_op, status = struct.unpack("<HB", data[6:9])
                if cmd_op == opcode:
                    return status, data[9 : 6 + plen]
            elif ev == MGMT_EV_CMD_STATUS:
                cmd_op, status = struct.unpack("<HB", data[6:9])
                if cmd_op == opcode:
                    return status, b""

    def read_info(self, index: int, allow_transient: bool = False):
        status, data = self.cmd(MGMT_OP_READ_INFO, index)
        if allow_transient and status == MGMT_STATUS_INVALID_INDEX:
            return None
        if status != MGMT_STATUS_SUCCESS or len(data) < 17:
            raise RuntimeError(f"MGMT_OP_READ_INFO failed (status=0x{status:02x})")
        bdaddr_le = data[0:6]
        version, manufacturer, sup_settings, cur_settings = struct.unpack("<BHII", data[6:17])
        return {
            "bdaddr_le": bdaddr_le,
            "version": version,
            "manufacturer": manufacturer,
            "supported_settings": sup_settings,
            "current_settings": cur_settings,
            "powered": bool(cur_settings & MGMT_SETTING_POWERED),
        }

    def set_powered(self, index: int, powered: bool) -> int:
        status, _ = self.cmd(MGMT_OP_SET_POWERED, index, struct.pack("<B", 1 if powered else 0))
        return status

    def set_public_address(self, index: int, bdaddr_le: bytes) -> int:
        if len(bdaddr_le) != 6:
            raise ValueError("bdaddr_t must be 6 bytes")
        status, _ = self.cmd(MGMT_OP_SET_PUBLIC_ADDRESS, index, bdaddr_le)
        return status


def _effective_timeout(base_timeout: float, deadline) -> float:
    if deadline is None:
        return base_timeout
    return max(0.0, min(base_timeout, deadline - time.monotonic()))


def wait_read_info(mgmt, index: int, timeout: float = 8.0, poll_interval: float = 0.25) -> dict:
    """Wait until MGMT_OP_READ_INFO succeeds (tolerating transient HCI_SETUP/HCI_CONFIG)."""
    deadline = time.monotonic() + max(0.0, timeout)
    while True:
        info = mgmt.read_info(index, allow_transient=True)
        if info is not None:
            return info
        rem = deadline - time.monotonic()
        if rem <= 0:
            raise MgmtIndexUnavailableError(
                f"hci{index} remained unavailable on MGMT (HCI_SETUP/HCI_CONFIG)"
            )
        time.sleep(min(poll_interval, rem))


def apply_public_bdaddr(
    mgmt,
    index: int,
    target_le: bytes,
    settle_timeout: float = 10.0,
    poll_interval: float = DEFAULT_POLL_INTERVAL,
    restore_power: bool = True,
    attempts: int = DEFAULT_APPLY_ATTEMPTS,
    attempt_timeout: float = DEFAULT_ATTEMPT_TIMEOUT,
    deadline=None,
    wait_auto_off: float = 0.0,
) -> dict:
    """Ensure hci<index> uses target_le via MGMT_OP_SET_PUBLIC_ADDRESS (0x0039).

    The BCM4375B1 needs a full power cycle after the patchram download, and
    hci_uart_bcm only re-reads the address once the controller answers again.
    Measured on beyond2lte: ~19 s between 'build 0173' and the controller
    becoming answerable. A single short poll window therefore failed on every
    boot even though the address was applied successfully.

    Returns a non-identifying result dict (never contains raw BD_ADDR).
    """
    last_exc = None
    attempts_run = 0
    for attempt in range(1, attempts + 1):
        if deadline is not None and attempt > 1 and time.monotonic() >= deadline:
            log(f"BD_ADDR retry budget exhausted on hci{index} before attempt {attempt}/{attempts}")
            break
        attempts_run = attempt
        try:
            return _apply_public_bdaddr_once(
                mgmt,
                index,
                target_le,
                settle_timeout=settle_timeout,
                poll_interval=poll_interval,
                restore_power=restore_power,
                attempt_timeout=attempt_timeout,
                deadline=deadline,
                wait_auto_off=wait_auto_off,
            )
        except Exception as exc:  # noqa: BLE001 - retried below
            last_exc = exc
            if attempt < attempts:
                sleep_for = attempt_timeout
                if deadline is not None:
                    rem = deadline - time.monotonic()
                    if rem <= attempt_timeout:
                        log(
                            f"BD_ADDR attempt {attempt}/{attempts} on hci{index} failed: {exc}; "
                            "retry budget exhausted"
                        )
                        break
                    sleep_for = attempt_timeout
                log(
                    f"BD_ADDR attempt {attempt}/{attempts} on hci{index} failed: {exc}; "
                    "waiting for controller power cycle"
                )
                time.sleep(sleep_for)
            else:
                log(f"BD_ADDR attempt {attempt}/{attempts} on hci{index} failed: {exc}")
    mgmt_unavailable = isinstance(last_exc, (MgmtIndexUnavailableError, TimeoutError))
    raise BdaddrApplyError(
        f"BD_ADDR not applied after {attempts_run} attempts: {last_exc}",
        last_exc=last_exc,
        mgmt_unavailable=mgmt_unavailable,
    ) from last_exc


def _apply_public_bdaddr_once(
    mgmt,
    index: int,
    target_le: bytes,
    settle_timeout: float = 10.0,
    poll_interval: float = DEFAULT_POLL_INTERVAL,
    restore_power: bool = True,
    attempt_timeout: float = DEFAULT_ATTEMPT_TIMEOUT,
    deadline=None,
    wait_auto_off: float = 0.0,
) -> dict:
    before = wait_read_info(
        mgmt,
        index,
        timeout=_effective_timeout(attempt_timeout, deadline),
        poll_interval=poll_interval,
    )
    was_powered = before["powered"]
    before_cls = classify_bdaddr_le(before["bdaddr_le"])

    if before["bdaddr_le"] == target_le:
        return {
            "read": True,
            "changed": False,
            "before_eq_after": True,
            "matches_target": True,
            "before_class": before_cls,
            "after_class": before_cls,
            "powered": was_powered,
        }

    if was_powered:
        st = mgmt.set_powered(index, False)
        if st == MGMT_STATUS_INVALID_INDEX:
            raise MgmtIndexUnavailableError(f"MGMT_OP_SET_POWERED(0) failed (status=0x{st:02x})")
        if st != 0:
            raise RuntimeError(f"MGMT_OP_SET_POWERED(0) failed (status=0x{st:02x})")
        time.sleep(poll_interval)

    st = mgmt.set_public_address(index, target_le)
    if st == MGMT_STATUS_INVALID_INDEX:
        raise MgmtIndexUnavailableError(f"MGMT_OP_SET_PUBLIC_ADDRESS failed (status=0x{st:02x})")
    if st != 0:
        raise RuntimeError(f"MGMT_OP_SET_PUBLIC_ADDRESS failed (status=0x{st:02x})")

    # Kernel sets HCI_CONFIG and queues hdev->power_on -> btbcm_set_bdaddr (0xFC01)
    # and re-reads HCI_OP_READ_BD_ADDR. Poll past transient INVALID_INDEX until
    # readback succeeds and reflects target_le.
    readback_deadline = time.monotonic() + _effective_timeout(attempt_timeout, deadline)
    after = None
    while True:
        info = mgmt.read_info(index, allow_transient=True)
        if info is not None:
            after = info
            if info["bdaddr_le"] == target_le:
                break
        rem = readback_deadline - time.monotonic()
        if rem <= 0:
            break
        time.sleep(min(poll_interval, rem))

    if after is None:
        raise MgmtIndexUnavailableError(
            "controller BD_ADDR did not update to target after SET_PUBLIC_ADDRESS (MGMT unavailable)"
        )
    if after["bdaddr_le"] != target_le:
        raise RuntimeError("controller BD_ADDR did not update to target after SET_PUBLIC_ADDRESS")

    if restore_power and was_powered and not after["powered"]:
        st = mgmt.set_powered(index, True)
        if st == MGMT_STATUS_INVALID_INDEX:
            raise MgmtIndexUnavailableError(
                f"MGMT_OP_SET_POWERED(1) restore failed (status=0x{st:02x})"
            )
        if st != 0:
            raise RuntimeError(f"MGMT_OP_SET_POWERED(1) restore failed (status=0x{st:02x})")
        after = wait_read_info(
            mgmt,
            index,
            timeout=_effective_timeout(attempt_timeout, deadline),
            poll_interval=poll_interval,
        )
    elif not was_powered and after["powered"] and wait_auto_off > 0:
        # Optionally wait for kernel HCI_AUTO_OFF when controller started powered off
        auto_deadline = time.monotonic() + _effective_timeout(wait_auto_off, deadline)
        while after["powered"]:
            rem = auto_deadline - time.monotonic()
            if rem <= 0:
                break
            time.sleep(min(poll_interval, rem))
            info = mgmt.read_info(index, allow_transient=True)
            if info is not None:
                after = info

    return {
        "read": True,
        "changed": before["bdaddr_le"] != after["bdaddr_le"],
        "before_eq_after": before["bdaddr_le"] == after["bdaddr_le"],
        "matches_target": after["bdaddr_le"] == target_le,
        "before_class": before_cls,
        "after_class": classify_bdaddr_le(after["bdaddr_le"]),
        "powered": after["powered"],
    }


def init_bdaddr_from_efs(
    out_path: str,
    efs_dev: str = "/dev/disk/by-partlabel/efs",
    efs_rel_path: str = "bluetooth/bt_addr",
) -> None:
    """One-time read-only extraction of stock efs:/bluetooth/bt_addr to mode 0600 file."""
    if not os.path.exists(efs_dev):
        raise FileNotFoundError(f"EFS block device not found: {efs_dev}")

    mnt = tempfile.mkdtemp(prefix="s10_bt_efs_ro_")
    mounted = False
    try:
        res = subprocess.run(
            ["mount", "-o", "ro,noload", efs_dev, mnt],
            capture_output=True,
            text=True,
            check=False,
        )
        if res.returncode != 0:
            res = subprocess.run(
                ["mount", "-o", "ro", efs_dev, mnt],
                capture_output=True,
                text=True,
                check=False,
            )
            if res.returncode != 0:
                raise RuntimeError(f"read-only mount of {efs_dev} failed: {res.stderr.strip()}")
        mounted = True

        src = os.path.join(mnt, efs_rel_path)
        if not os.path.isfile(src):
            raise FileNotFoundError(f"stock BD_ADDR file missing inside EFS: {efs_rel_path}")
        with open(src, "r", encoding="ascii", errors="strict") as f:
            raw = f.read().strip().upper()
        # Validate before writing
        parse_bdaddr_ascii(raw)
    finally:
        if mounted:
            subprocess.run(["umount", mnt], capture_output=True, check=False)
        try:
            os.rmdir(mnt)
        except OSError:
            pass

    out_dir = os.path.dirname(os.path.abspath(out_path))
    os.makedirs(out_dir, exist_ok=True)
    tmp_path = f"{out_path}.tmp.{os.getpid()}"
    fd = os.open(tmp_path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    try:
        os.fchmod(fd, 0o600)
        os.write(fd, (raw + "\n").encode("ascii"))
        os.fsync(fd)
    finally:
        os.close(fd)
    os.replace(tmp_path, out_path)
    os.chmod(out_path, 0o600)
    log(f"initialized device-private BD_ADDR file {out_path} (mode 0600, validated=yes)")


def build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog=PROG,
        description="Load BCM4375 patchram (serdev rebind) and configure stable public BD_ADDR on beyond2lte.",
    )
    p.add_argument("--status", action="store_true", help="Print redacted controller/firmware/BD_ADDR status and exit.")
    p.add_argument("--force-rebind", action="store_true", help="Rebind serdev even if hci_revision > 0.")
    p.add_argument("--no-rebind", action="store_true", help="Skip serdev firmware rebind step.")
    p.add_argument(
        "--bdaddr-file",
        default=os.environ.get("BT_BDADDR_FILE", DEFAULT_BDADDR_FILE),
        help=f"Path to device-private ASCII BD_ADDR file (default: {DEFAULT_BDADDR_FILE}).",
    )
    p.add_argument(
        "--init-bdaddr-from-efs",
        action="store_true",
        help="Read-only copy stock PARTLABEL=efs bluetooth/bt_addr to --bdaddr-file (mode 0600) and exit.",
    )
    p.add_argument(
        "--serdev",
        default=os.environ.get("BT_SERDEV", ""),
        help="Explicit serdev device name (default: auto-detect serial0-0).",
    )
    p.add_argument(
        "--fw-dirs",
        default=os.environ.get("BT_FW_DIRS", DEFAULT_FW_DIRS),
        help="Colon-separated Broadcom firmware search directories.",
    )
    p.add_argument(
        "--sysfs-root",
        default=os.environ.get("BT_SYSFS_ROOT", "/sys"),
        help=argparse.SUPPRESS,
    )
    p.add_argument(
        "--debugfs-root",
        default=os.environ.get("BT_DEBUGFS_ROOT", "/sys/kernel/debug"),
        help=argparse.SUPPRESS,
    )
    p.add_argument(
        "--timeout",
        type=int,
        default=int(os.environ.get("BT_TIMEOUT", "60")),
        help="Seconds to wait for patchram download after serdev bind (default: 60).",
    )
    return p


def main(argv=None) -> int:
    args = build_arg_parser().parse_args(argv)

    if args.init_bdaddr_from_efs:
        try:
            init_bdaddr_from_efs(args.bdaddr_file)
            return 0
        except Exception as exc:
            err(str(exc))
            return 1

    if not args.status:
        ensure_bt_driver_loaded(args.sysfs_root)

    serdev = find_serdev(args.sysfs_root, args.serdev)
    fw_path = find_firmware(args.fw_dirs)
    hci = find_hci(serdev, args.sysfs_root) if serdev else ""
    rev = read_hci_revision(hci, args.debugfs_root) if hci else None

    target_le = None
    bdaddr_file_state = "missing"
    if os.path.isfile(args.bdaddr_file):
        try:
            target_le = read_bdaddr_file(args.bdaddr_file)
            bdaddr_file_state = "valid"
        except Exception as exc:
            bdaddr_file_state = f"invalid({exc})"

    if args.status:
        patched = "unknown"
        if rev is not None:
            patched = "yes" if rev > 0 else "no"
        print(f"serdev={serdev or 'none'}")
        print(f"hci={hci or 'none'}")
        print(f"firmware={fw_path or 'missing'}")
        print(f"hci_revision={rev if rev is not None else 'unavailable'}")
        print(f"patched={patched}")
        print(f"bdaddr_file={args.bdaddr_file} ({bdaddr_file_state})")
        if hci:
            try:
                idx = hci_index_from_name(hci)
                with MgmtClient() as mgmt:
                    info = mgmt.read_info(idx)
                cls = classify_bdaddr_le(info["bdaddr_le"])
                is_def = is_default_bdaddr_le(info["bdaddr_le"])
                matches = "unknown"
                if target_le is not None:
                    matches = "yes" if info["bdaddr_le"] == target_le else "no"
                print("bdaddr_read=yes")
                print(f"bdaddr_class={cls}")
                print(f"bdaddr_is_default={'yes' if is_def else 'no'}")
                print(f"bdaddr_matches_file={matches}")
                print(f"powered={'yes' if info['powered'] else 'no'}")
            except Exception as exc:
                print(f"bdaddr_read=no ({exc})")
        return 0

    if not serdev:
        err(f"no Broadcom BT serdev ({BT_OF_COMPAT}/{BT_DRIVER_NAME}) found under {args.sysfs_root}")
        return 1

    # Serialize concurrent invocations (e.g. manual --force-rebind vs systemd).
    lock_fd = None
    lock_path = os.environ.get("BT_LOCK_FILE", "/run/s10-bt-setup.lock")
    try:
        lock_fd = open(lock_path, "w", encoding="ascii")
        fcntl.flock(lock_fd.fileno(), fcntl.LOCK_EX)
    except OSError:
        # Non-fatal when running in restricted/mock environments without /run
        if lock_fd is not None:
            lock_fd.close()
            lock_fd = None

    try:
        return _run_setup(args, serdev, fw_path, hci, rev, target_le, bdaddr_file_state)
    finally:
        if lock_fd is not None:
            try:
                fcntl.flock(lock_fd.fileno(), fcntl.LOCK_UN)
            finally:
                lock_fd.close()


def _apply_bdaddr_with_client(
    hci: str,
    target_le: bytes,
    attempts: int = DEFAULT_APPLY_ATTEMPTS,
    attempt_timeout: float = DEFAULT_ATTEMPT_TIMEOUT,
    poll_interval: float = DEFAULT_POLL_INTERVAL,
    deadline=None,
) -> dict:
    idx = hci_index_from_name(hci)
    with MgmtClient() as mgmt:
        return apply_public_bdaddr(
            mgmt,
            idx,
            target_le,
            poll_interval=poll_interval,
            attempts=attempts,
            attempt_timeout=attempt_timeout,
            deadline=deadline,
        )


def _fallback_rebind_and_apply(
    args,
    serdev: str,
    fw_path: str,
    hci: str,
    target_le: bytes,
    cause: Exception,
    setup_deadline: float,
):
    """Last-resort serdev unbind/rebind + patchram reload when MGMT stays unavailable.

    Invoked at most once as an explicit Step 3 from _run_setup() (never
    recursively), keeping the service caller path unambiguous and bounded
    within beyond2lte-bt-setup.service's TimeoutStartSec=600 budget.
    """
    if args.no_rebind:
        raise RuntimeError(
            f"MGMT index unavailable on {hci} and serdev rebind fallback disabled (--no-rebind): {cause}"
        ) from cause
    if not fw_path:
        raise RuntimeError(
            f"MGMT index unavailable on {hci} and no Broadcom .hcd firmware found in {args.fw_dirs}; "
            f"refusing fallback unbind of {serdev}"
        ) from cause

    rem = setup_deadline - time.monotonic()
    if rem < MIN_FALLBACK_BUDGET:
        raise TimeoutError(
            f"setup timeout budget exhausted ({rem:.1f}s remaining) before fallback serdev rebind"
        ) from cause

    # Reserve room for unbind settle + at least one post-rebind BD_ADDR attempt.
    rebind_reserve = DEFAULT_ATTEMPT_TIMEOUT + 11.0
    if rem - rebind_reserve >= MIN_FALLBACK_BUDGET:
        rebind_timeout = min(args.timeout, int(rem - rebind_reserve))
    else:
        rebind_timeout = min(args.timeout, max(10, int(rem * 0.5)))
    rebind_timeout = max(1, rebind_timeout)

    log(
        f"{hci} MGMT index remained unavailable after retries ({cause}); "
        f"falling back to serdev rebind on {serdev} using {os.path.basename(fw_path)} "
        f"(timeout={rebind_timeout}s)"
    )
    new_hci, new_rev = rebind_serdev(
        serdev,
        sysfs_root=args.sysfs_root,
        debugfs_root=args.debugfs_root,
        timeout=rebind_timeout,
    )
    log(
        f"fallback rebind ready: {new_hci} on {serdev} "
        f"(hci_revision={new_rev if new_rev is not None else 'unavailable'})"
    )

    if time.monotonic() >= setup_deadline:
        raise TimeoutError("setup timeout budget exhausted after fallback serdev rebind")

    res = _apply_bdaddr_with_client(
        new_hci,
        target_le,
        attempts=DEFAULT_FALLBACK_APPLY_ATTEMPTS,
        attempt_timeout=DEFAULT_ATTEMPT_TIMEOUT,
        poll_interval=DEFAULT_POLL_INTERVAL,
        deadline=setup_deadline,
    )
    return new_hci, res


def _run_setup(args, serdev, fw_path, hci, rev, target_le, bdaddr_file_state) -> int:
    setup_deadline = time.monotonic() + DEFAULT_SETUP_BUDGET

    # Refresh state after acquiring lock (a prior run may have finished patching).
    hci = find_hci(serdev, args.sysfs_root)
    if not hci and os.path.exists(
        os.path.join(args.sysfs_root, "bus", "serial", "drivers", BT_DRIVER_NAME, serdev)
    ):
        hci = wait_for_hci(
            serdev,
            args.sysfs_root,
            timeout=min(float(args.timeout), DEFAULT_HCI_WAIT_TIMEOUT),
            poll_interval=DEFAULT_POLL_INTERVAL,
        )
    rev = read_hci_revision(hci, args.debugfs_root) if hci else None
    if hci and rev is None:
        rev = wait_for_hci_revision(hci, args.debugfs_root, timeout=min(args.timeout, 30))

    # Step 1: Ensure .hcd patchram is loaded (serdev rebind if needed)
    if not args.no_rebind:
        need_rebind = args.force_rebind or (rev is not None and rev == 0) or (not hci)
        if need_rebind:
            if not fw_path:
                err(f"no Broadcom .hcd firmware found in {args.fw_dirs}; refusing to unbind {serdev}")
                return 1
            log(
                f"rebinding {serdev} on {BT_DRIVER_NAME} using {os.path.basename(fw_path)} "
                f"(previous hci={hci or 'none'}, hci_revision={rev if rev is not None else 'unavailable'})"
            )
            try:
                hci, rev = rebind_serdev(
                    serdev,
                    sysfs_root=args.sysfs_root,
                    debugfs_root=args.debugfs_root,
                    timeout=args.timeout,
                )
            except Exception as exc:
                err(f"serdev rebind failed: {exc}")
                return 1
            log(f"{hci} on {serdev} ready (hci_revision={rev if rev is not None else 'unavailable'})")
        else:
            log(f"{hci} on {serdev} already patched (hci_revision={rev}); skipping rebind")

    if not hci:
        hci = find_hci(serdev, args.sysfs_root)
    if not hci:
        err(f"no hci device registered under {serdev}")
        return 1

    # Step 2: Apply stable public BD_ADDR from device-private file if present
    if target_le is None:
        if bdaddr_file_state == "missing":
            err(
                f"device-private BD_ADDR file missing: {args.bdaddr_file} "
                f"(run '{PROG} --init-bdaddr-from-efs' once as root)"
            )
        else:
            err(f"invalid BD_ADDR file {args.bdaddr_file}: {bdaddr_file_state}")
        return 1

    can_fallback_rebind = (not args.no_rebind) and bool(fw_path)
    step2_deadline = (
        setup_deadline - FALLBACK_RESERVE_SECONDS if can_fallback_rebind else setup_deadline
    )

    try:
        res = _apply_bdaddr_with_client(
            hci,
            target_le,
            attempts=DEFAULT_APPLY_ATTEMPTS,
            attempt_timeout=DEFAULT_ATTEMPT_TIMEOUT,
            poll_interval=DEFAULT_POLL_INTERVAL,
            deadline=step2_deadline,
        )
    except BdaddrApplyError as exc:
        if not exc.mgmt_unavailable:
            err(f"failed to apply public BD_ADDR on {hci}: {exc}")
            return 1
        # Step 3: One-shot serdev rebind fallback when MGMT index stays unavailable
        try:
            hci, res = _fallback_rebind_and_apply(
                args,
                serdev,
                fw_path,
                hci,
                target_le,
                cause=exc.last_exc or exc,
                setup_deadline=setup_deadline,
            )
        except Exception as fb_exc:
            err(f"failed to apply public BD_ADDR on {hci} after fallback rebind: {fb_exc}")
            return 1
    except Exception as exc:
        err(f"failed to apply public BD_ADDR on {hci}: {exc}")
        return 1

    log(
        f"{hci} BD_ADDR: read={'yes' if res['read'] else 'no'} "
        f"changed={'yes' if res['changed'] else 'no'} "
        f"before_eq_after={'yes' if res['before_eq_after'] else 'no'} "
        f"matches_target={'yes' if res['matches_target'] else 'no'} "
        f"class={res['before_class']}->{res['after_class']}"
    )
    return 0 if res["matches_target"] else 1


if __name__ == "__main__":
    sys.exit(main())
