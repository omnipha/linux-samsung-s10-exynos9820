#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""
s10-bt-health - Read-only BlueZ recovery health check & BD_ADDR persistence guard.

Issue #19 Phase 5 helper for Samsung Galaxy S10+ (SM-G975F, beyond2lte):
  1. Strictly read-only BlueZ D-Bus inspection (`GetManagedObjects` via `busctl`):
     reports adapter presence, `Powered`, `PowerState`, `Pairable`,
     `bdaddr_class` (category only, NEVER the raw BD_ADDR), `Powered` flip count
     since boot/start, and age since the last successful `beyond2lte-bt-setup`
     run.
  2. Unattended-boot proof markers under `/run/` (never `/root`, never the repo):
     writes a redacted unhealthy marker on exit 1/2 and clears it / writes a
     redacted healthy marker on exit 0 when `--marker-dir` or `--unhealthy-marker`
     is passed (used by `beyond2lte-bt-health.service`).
  3. Persistence guard (`--persistence-guard` / `--record-baseline`):
     verifies BD_ADDR category stability across reboots (`before_eq_after`,
     `matches_target`), emitting a clear ANSI-red, redacted error channel on
     stderr and a non-zero exit code on any drift or mismatch.

Exit codes:
  0 = controller healthy and usable (`Powered: yes`, `PowerState: on`, valid
      BD_ADDR class, target match OK, and persistence guard satisfied if enabled)
  1 = controller present but unusable / degraded / persistence guard failed /
      BlueZ D-Bus error
  2 = no Bluetooth adapter found on BlueZ D-Bus

Privacy & scope policy:
  - Strictly read-only on BlueZ D-Bus: no pairing, no discovery, no power toggle,
    and no audio (A2DP/HFP/HSP/SCO/LE Audio).
  - Raw BD/MAC addresses, BlueZ `dev_XX_XX_...` paths, `/dev/...` paths, SSIDs,
    IMEIs, IP addresses, and serial numbers are NEVER emitted to stdout, stderr,
    JSON output, state files, baseline files, or marker files.
  - Pure Python 3 standard library + system `busctl` / `systemctl`.
"""

import argparse
import datetime
import json
import os
import re
import subprocess
import sys
import tempfile
import time
from typing import Any, Callable, Dict, Iterable, List, Optional, Tuple

PROG = "s10-bt-health"

EXIT_HEALTHY = 0
EXIT_UNUSABLE = 1
EXIT_NO_ADAPTER = 2

DEFAULT_ADAPTER = "hci0"
DEFAULT_BDADDR_FILE = "/etc/bluetooth/beyond2lte-bdaddr"
DEFAULT_SETUP_UNIT = "beyond2lte-bt-setup.service"
DEFAULT_SETUP_LOG = "/var/log/s10-bt-setup-boot.log"
DEFAULT_STATE_FILE = "/run/s10-bt-health/state.json"
DEFAULT_BASELINE_FILE = "/var/lib/s10-bt/bdaddr-guard.json"

BLUEZ_BUS = "org.bluez"
BLUEZ_ADAPTER_IFACE = "org.bluez.Adapter1"
DBUS_OBJECT_MANAGER_IFACE = "org.freedesktop.DBus.ObjectManager"

ANSI_RED_BOLD = "\033[1;31m"
ANSI_RESET = "\033[0m"

# Known Broadcom unconfigured / invalid default BD_ADDRs (big-endian 6 bytes),
# matching drivers/bluetooth/btbcm.c, s10-bt-setup.py, and s10-bt-pairing.py.
KNOWN_DEFAULT_BDADDRS_BE: Dict[bytes, str] = {
    b"\x00\x00\x00\x00\x00\x00": "all-zero",
    b"\xff\xff\xff\xff\xff\xff": "broadcast",
    b"\x00\x20\x70\x02\xa0\x00": "bcm20702a0-default",
    b"\x20\x70\x02\xa0\x00\x00": "bcm20702a1-default",
    b"\x20\x76\xa0\x00\x56\x79": "bcm2076b1-default",
    b"\x43\x24\xb3\x00\x00\x00": "bcm4324b3-default",
    b"\x43\x30\xb1\x00\x00\x00": "bcm4330b1-default",
    b"\x43\x34\xb0\x00\x00\x00": "bcm4334b0-default",
    b"\x43\x45\xc5\x00\x1f\xac": "bcm4345c5-default",
    b"\x43\x43\xa0\x12\x1f\xac": "bcm43430a0-default",
    b"\xaa\xaa\xaa\xaa\xaa\xaa": "bcm43430a1-default",
    b"\x43\x34\x1b\x00\x1f\xac": "bcm43341b-default",
    b"\x43\x75\xb1\x00\x1f\xac": "bcm4375b1-default",
}

VALID_USABLE_BDADDR_CLASSES = frozenset({
    "valid-unicast-global",
    "valid-unicast-local",
})

BDADDR_RE = re.compile(r"^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$")
MAC_COLON_RE = re.compile(r"\b(?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}\b")
MAC_DASH_RE = re.compile(r"\b(?:[0-9A-Fa-f]{2}-){5}[0-9A-Fa-f]{2}\b")
BLUEZ_DEV_PATH_RE = re.compile(r"(?:/org/bluez/[A-Za-z0-9_.-]+/)?dev_(?:[0-9A-Fa-f]{2}_){5}[0-9A-Fa-f]{2}")
DEV_PATH_RE = re.compile(r"/dev/[A-Za-z0-9_./-]+")
IMEI_RE = re.compile(r"\b\d{15}\b")
SSID_RE = re.compile(r"\b(ssid\s*[:=]\s*)(\"[^\"]*\"|'[^']*'|\S+)", re.IGNORECASE)
IPV4_RE = re.compile(r"\b(?:(?:25[0-5]|2[0-4]\d|1?\d?\d)\.){3}(?:25[0-5]|2[0-4]\d|1?\d?\d)\b")
BOOT_LOG_SUCCESS_RE = re.compile(
    r"^(\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(?:\.\d+)?Z)\s+setup succeeded\b"
)


def redact_text(text: str, extra_secrets: Iterable[str] = ()) -> str:
    """Scrub MAC/BD addresses, BlueZ dev_ paths, /dev/ paths, SSIDs, IMEIs, IPs."""
    if not text:
        return ""
    out = str(text)
    for secret in extra_secrets:
        if secret:
            out = re.sub(re.escape(str(secret)), "<redacted>", out, flags=re.IGNORECASE)
    out = BLUEZ_DEV_PATH_RE.sub("dev_<redacted>", out)
    out = DEV_PATH_RE.sub("<redacted-dev>", out)
    out = MAC_COLON_RE.sub("<redacted-addr>", out)
    out = MAC_DASH_RE.sub("<redacted-addr>", out)
    out = SSID_RE.sub(r"\1<redacted-ssid>", out)
    out = IMEI_RE.sub("<redacted-id>", out)
    out = IPV4_RE.sub("<redacted-ip>", out)
    return out


def parse_bdaddr_be(text: str, allow_default: bool = False) -> bytes:
    """Parse canonical 'XX:XX:XX:XX:XX:XX' into 6-byte big-endian bytes."""
    cleaned = text.strip().upper()
    if not BDADDR_RE.match(cleaned):
        raise ValueError("malformed BD_ADDR")
    addr_be = bytes(int(part, 16) for part in cleaned.split(":"))
    if not allow_default:
        if addr_be in KNOWN_DEFAULT_BDADDRS_BE:
            raise ValueError(
                f"refusing known default/invalid BD_ADDR ({KNOWN_DEFAULT_BDADDRS_BE[addr_be]})"
            )
        if addr_be[0] & 0x01:
            raise ValueError("refusing multicast BD_ADDR")
    return addr_be


def classify_bdaddr_be(addr_be: Optional[bytes]) -> str:
    """Return a non-identifying classification label for a 6-byte BE address."""
    if addr_be is None or len(addr_be) != 6:
        return "unknown"
    if addr_be in KNOWN_DEFAULT_BDADDRS_BE:
        return KNOWN_DEFAULT_BDADDRS_BE[addr_be]
    if addr_be[0] & 0x01:
        return "multicast-invalid"
    if addr_be[0] & 0x02:
        return "valid-unicast-local"
    return "valid-unicast-global"


def is_default_bdaddr_be(addr_be: Optional[bytes]) -> bool:
    if addr_be is None or len(addr_be) != 6:
        return False
    return addr_be in KNOWN_DEFAULT_BDADDRS_BE


def read_bdaddr_file(path: str) -> Tuple[Optional[bytes], str, List[str]]:
    """Read and validate a device-private ASCII BD_ADDR file.

    Returns (addr_be_or_None, state_label, secrets_list). Never exposes raw address.
    """
    if not path or not os.path.isfile(path):
        return None, "missing", []
    raw = ""
    try:
        with open(path, "r", encoding="ascii", errors="strict") as fh:
            raw = fh.read(64)
        secret = raw.strip()
        secrets = [secret] if secret else []
        return parse_bdaddr_be(raw, allow_default=False), "valid", secrets
    except PermissionError:
        return None, "unreadable(permission-denied)", []
    except Exception as exc:
        secrets = [raw.strip()] if raw.strip() else []
        return None, f"invalid({redact_text(str(exc), secrets)})", secrets


def _unwrap_busctl_variant(val: Any) -> Any:
    """Unwrap `busctl --json=short` variant envelopes `{"type": ..., "data": ...}`."""
    if (
        isinstance(val, dict)
        and set(val.keys()) == {"type", "data"}
        and isinstance(val["type"], str)
    ):
        return _unwrap_busctl_variant(val["data"])
    if isinstance(val, list):
        return [_unwrap_busctl_variant(item) for item in val]
    if isinstance(val, dict):
        return {k: _unwrap_busctl_variant(v) for k, v in val.items()}
    return val


def parse_managed_objects(payload: Any) -> Dict[str, Dict[str, Dict[str, Any]]]:
    """Normalize BlueZ ObjectManager.GetManagedObjects output (busctl JSON or plain dict)."""
    if isinstance(payload, str):
        payload = json.loads(payload)
    if isinstance(payload, dict) and "data" in payload and isinstance(payload["data"], list):
        if not payload["data"]:
            return {}
        root = payload["data"][0]
    elif isinstance(payload, dict):
        root = payload
    else:
        raise ValueError("unexpected GetManagedObjects payload structure")

    if not isinstance(root, dict):
        raise ValueError("GetManagedObjects root must be a dict")

    objects: Dict[str, Dict[str, Dict[str, Any]]] = {}
    for obj_path, ifaces in root.items():
        if not isinstance(ifaces, dict):
            continue
        parsed_ifaces: Dict[str, Dict[str, Any]] = {}
        for iface_name, props in ifaces.items():
            if not isinstance(props, dict):
                continue
            parsed_ifaces[iface_name] = {
                k: _unwrap_busctl_variant(v) for k, v in props.items()
            }
        objects[obj_path] = parsed_ifaces
    return objects


def parse_properties_map(payload: Any) -> Dict[str, Any]:
    """Normalize `busctl --json=short` `Properties.GetAll` output or a plain dict."""
    if isinstance(payload, str):
        payload = json.loads(payload)
    if isinstance(payload, dict) and "data" in payload and isinstance(payload["data"], list):
        if not payload["data"]:
            return {}
        root = payload["data"][0]
    elif isinstance(payload, dict):
        root = payload
    else:
        raise ValueError("unexpected GetAll payload structure")

    if not isinstance(root, dict):
        raise ValueError("GetAll root must be a dict")

    return {k: _unwrap_busctl_variant(v) for k, v in root.items()}


class ReadOnlyBluezBackend:
    """Strictly read-only BlueZ D-Bus query interface (no mutation methods)."""

    def get_managed_objects(self) -> Dict[str, Dict[str, Dict[str, Any]]]:
        raise NotImplementedError

    def get_adapter_objects(self, adapter: str) -> Dict[str, Dict[str, Dict[str, Any]]]:
        """Return adapter objects needed by `find_adapter_object()`.

        Subclasses may override this to query `org.bluez.Adapter1` directly and
        avoid `GetManagedObjects` on discovered BLE devices whose integer-keyed
        maps (e.g. `ManufacturerData` `a{qv}`) break `busctl --json=short`.
        """
        return self.get_managed_objects()


class BusctlReadOnlyBluezBackend(ReadOnlyBluezBackend):
    """Read-only system D-Bus BlueZ backend using systemd `busctl`."""

    ADAPTER_NAME_RE = re.compile(r"^[A-Za-z0-9_.-]+$")

    def __init__(self, busctl_bin: str = "busctl", timeout: float = 15.0):
        self.busctl_bin = busctl_bin
        self.timeout = timeout

    def _run_busctl(self, args: List[str]) -> subprocess.CompletedProcess:
        cmd = [self.busctl_bin, "--system"] + args
        try:
            return subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                timeout=self.timeout,
                check=False,
            )
        except FileNotFoundError as exc:
            raise RuntimeError(f"required D-Bus CLI '{self.busctl_bin}' not found") from exc

    @staticmethod
    def _is_busctl_json_error(stderr: str) -> bool:
        low = (stderr or "").lower()
        return "failed to create new json object" in low or "invalid argument" in low

    def _list_bluez_paths(self) -> List[str]:
        cp = self._run_busctl(["tree", "--list", BLUEZ_BUS])
        if cp.returncode != 0:
            raise RuntimeError(
                f"busctl read failed (rc={cp.returncode}): {redact_text(cp.stderr.strip())}"
            )
        return [line.strip() for line in cp.stdout.splitlines() if line.strip()]

    def _get_adapter_props(self, adapter_path: str) -> Optional[Dict[str, Any]]:
        cp = self._run_busctl([
            "--json=short",
            "call",
            BLUEZ_BUS,
            adapter_path,
            "org.freedesktop.DBus.Properties",
            "GetAll",
            "s",
            BLUEZ_ADAPTER_IFACE,
        ])
        if cp.returncode == 0:
            return parse_properties_map(cp.stdout)

        # Distinguish a genuinely missing adapter from BlueZ being unreachable/broken.
        paths = self._list_bluez_paths()
        if adapter_path not in paths:
            return None
        raise RuntimeError(
            f"busctl read failed (rc={cp.returncode}): {redact_text(cp.stderr.strip())}"
        )

    def get_adapter_objects(self, adapter: str) -> Dict[str, Dict[str, Dict[str, Any]]]:
        if not self.ADAPTER_NAME_RE.match(adapter or ""):
            return self.get_managed_objects()
        adapter_path = f"/org/bluez/{adapter}"
        props = self._get_adapter_props(adapter_path)
        if props is None:
            return {}
        return {adapter_path: {BLUEZ_ADAPTER_IFACE: props}}

    def get_managed_objects(self) -> Dict[str, Dict[str, Dict[str, Any]]]:
        cp = self._run_busctl([
            "--json=short",
            "call",
            BLUEZ_BUS,
            "/",
            DBUS_OBJECT_MANAGER_IFACE,
            "GetManagedObjects",
        ])
        if cp.returncode == 0:
            return parse_managed_objects(cp.stdout)

        if self._is_busctl_json_error(cp.stderr):
            objects: Dict[str, Dict[str, Dict[str, Any]]] = {}
            for path in self._list_bluez_paths():
                if not path.startswith("/org/bluez/") or path == "/org/bluez/test":
                    continue
                if "/" in path[len("/org/bluez/"):]:
                    continue
                props = self._get_adapter_props(path)
                if props is not None:
                    objects[path] = {BLUEZ_ADAPTER_IFACE: props}
            return objects

        raise RuntimeError(
            f"busctl read failed (rc={cp.returncode}): {redact_text(cp.stderr.strip())}"
        )


def parse_timestamp_utc(text: str) -> Optional[float]:
    """Parse systemd UTC timestamps or ISO-8601 UTC strings into epoch seconds."""
    if not text:
        return None
    s = text.strip()
    if not s or s.lower() in ("n/a", "0", "none"):
        return None

    # ISO-8601 with trailing Z or explicit +00:00
    iso_s = s[:-1] + "+00:00" if s.endswith("Z") else s
    try:
        dt = datetime.datetime.fromisoformat(iso_s)
        if dt.tzinfo is None:
            dt = dt.replace(tzinfo=datetime.timezone.utc)
        return dt.timestamp()
    except ValueError:
        pass

    # Standard systemd `systemctl show` format: "Wed 2026-12-02 11:23:50 UTC"
    for fmt in (
        "%a %Y-%m-%d %H:%M:%S %Z",
        "%a %Y-%m-%d %H:%M:%S.%f %Z",
        "%Y-%m-%d %H:%M:%S %Z",
        "%Y-%m-%d %H:%M:%S.%f %Z",
    ):
        try:
            dt = datetime.datetime.strptime(s, fmt)
            dt = dt.replace(tzinfo=datetime.timezone.utc)
            return dt.timestamp()
        except ValueError:
            continue
    return None


def format_utc(epoch_ts: Optional[float]) -> str:
    if epoch_ts is None:
        return "unknown"
    return datetime.datetime.fromtimestamp(
        epoch_ts, tz=datetime.timezone.utc
    ).strftime("%Y-%m-%dT%H:%M:%SZ")


class SetupStatusProvider:
    """Read-only provider for last successful `beyond2lte-bt-setup.service` timestamp."""

    def get_setup_status(self, now_ts: float) -> Dict[str, Any]:
        raise NotImplementedError


class SystemdSetupStatusProvider(SetupStatusProvider):
    """Queries `systemctl show` (read-only) and falls back to the boot wrapper log."""

    def __init__(
        self,
        unit_name: str = DEFAULT_SETUP_UNIT,
        systemctl_bin: str = "systemctl",
        boot_log_path: str = DEFAULT_SETUP_LOG,
        timeout: float = 10.0,
    ):
        self.unit_name = unit_name
        self.systemctl_bin = systemctl_bin
        self.boot_log_path = boot_log_path
        self.timeout = timeout

    def _query_systemctl(self) -> Dict[str, str]:
        props: Dict[str, str] = {}
        cmd = [
            self.systemctl_bin,
            "show",
            self.unit_name,
            "--no-pager",
            "--property=ActiveState,SubState,Result,ActiveEnterTimestamp,ExecMainExitTimestamp",
        ]
        try:
            cp = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                timeout=self.timeout,
                check=False,
            )
        except (FileNotFoundError, OSError, subprocess.TimeoutExpired):
            return props
        if cp.returncode != 0:
            return props
        for line in cp.stdout.splitlines():
            if "=" not in line:
                continue
            k, v = line.split("=", 1)
            props[k.strip()] = v.strip()
        return props

    def _query_boot_log_last_success(self) -> Optional[float]:
        if not self.boot_log_path or not os.path.isfile(self.boot_log_path):
            return None
        last_ts: Optional[float] = None
        try:
            with open(self.boot_log_path, "r", encoding="utf-8", errors="replace") as fh:
                for line in fh:
                    m = BOOT_LOG_SUCCESS_RE.match(line.strip())
                    if m:
                        parsed = parse_timestamp_utc(m.group(1))
                        if parsed is not None:
                            last_ts = parsed
        except OSError:
            return None
        return last_ts

    def get_setup_status(self, now_ts: float) -> Dict[str, Any]:
        props = self._query_systemctl()
        active_state = props.get("ActiveState") or "unknown"
        result = props.get("Result") or "unknown"
        success_ts: Optional[float] = None
        source = "none"

        if active_state == "active" and result == "success":
            for key in ("ExecMainExitTimestamp", "ActiveEnterTimestamp"):
                parsed = parse_timestamp_utc(props.get(key, ""))
                if parsed is not None:
                    success_ts = parsed
                    source = "systemd"
                    break

        if success_ts is None:
            log_ts = self._query_boot_log_last_success()
            if log_ts is not None:
                success_ts = log_ts
                source = "boot-log"

        age_s: Optional[int] = None
        if success_ts is not None:
            age_s = max(0, int(round(now_ts - success_ts)))

        return {
            "setup_unit_state": active_state,
            "setup_unit_result": result,
            "last_setup_success_utc": format_utc(success_ts),
            "setup_last_success_age_s": age_s,
            "setup_source": source,
        }


def read_boot_id() -> str:
    try:
        with open("/proc/sys/kernel/random/boot_id", "r", encoding="ascii") as fh:
            return fh.read().strip() or "unknown"
    except OSError:
        return "unknown"


def read_uptime_seconds() -> Optional[float]:
    try:
        with open("/proc/uptime", "r", encoding="ascii") as fh:
            first = fh.read().split()[0]
            return round(float(first), 1)
    except (OSError, ValueError, IndexError):
        return None


def _is_forbidden_write_path(path: str) -> Optional[str]:
    """Refuse writing marker/state files to /root or inside a git repository."""
    abs_path = os.path.abspath(path)
    if abs_path == "/root" or abs_path.startswith("/root/"):
        return "refusing to write under /root"
    cur = os.path.dirname(abs_path)
    while True:
        if os.path.exists(os.path.join(cur, ".git")):
            return "refusing to write inside a git repository"
        parent = os.path.dirname(cur)
        if parent == cur:
            break
        cur = parent
    return None


def _atomic_write_text(path: str, content: str, mode: int = 0o644) -> None:
    reason = _is_forbidden_write_path(path)
    if reason:
        raise ValueError(f"{reason}: {redact_text(path)}")
    parent = os.path.dirname(os.path.abspath(path))
    os.makedirs(parent, exist_ok=True)
    fd, tmp_path = tempfile.mkstemp(prefix=".s10-bt-health.", dir=parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as fh:
            fh.write(content)
            fh.flush()
            os.fsync(fh.fileno())
        os.chmod(tmp_path, mode)
        os.replace(tmp_path, path)
    except Exception:
        try:
            os.unlink(tmp_path)
        except OSError:
            pass
        raise


def load_health_state(state_file: Optional[str], boot_id: str) -> Dict[str, Any]:
    """Read per-boot flip/health tracking state (strictly read-only)."""
    empty = {
        "boot_id": boot_id,
        "checks_count": 0,
        "last_powered": None,
        "powered_flips": 0,
        "last_bdaddr_class": "unknown",
        "first_check_utc": None,
        "last_check_utc": None,
        "first_healthy_utc": None,
        "first_healthy_uptime_s": None,
    }
    if not state_file or not os.path.isfile(state_file):
        return empty
    try:
        with open(state_file, "r", encoding="utf-8") as fh:
            data = json.load(fh)
        if not isinstance(data, dict):
            return empty
        if data.get("boot_id") != boot_id:
            return empty
        state = dict(empty)
        state["checks_count"] = int(data.get("checks_count") or 0)
        lp = data.get("last_powered")
        state["last_powered"] = lp if isinstance(lp, bool) else None
        state["powered_flips"] = max(0, int(data.get("powered_flips") or 0))
        state["last_bdaddr_class"] = str(data.get("last_bdaddr_class") or "unknown")
        state["first_check_utc"] = data.get("first_check_utc")
        state["last_check_utc"] = data.get("last_check_utc")
        state["first_healthy_utc"] = data.get("first_healthy_utc")
        fhu = data.get("first_healthy_uptime_s")
        state["first_healthy_uptime_s"] = float(fhu) if isinstance(fhu, (int, float)) else None
        return state
    except (OSError, ValueError, TypeError):
        return empty


def load_persistence_baseline(baseline_file: Optional[str]) -> Tuple[Optional[str], str]:
    """Read previously recorded redacted BD_ADDR class from baseline file."""
    if not baseline_file or not os.path.isfile(baseline_file):
        return None, "missing"
    try:
        with open(baseline_file, "r", encoding="utf-8") as fh:
            data = json.load(fh)
        if not isinstance(data, dict):
            return None, "invalid"
        cls = data.get("bdaddr_class")
        if not isinstance(cls, str) or not cls.strip():
            return None, "invalid"
        return redact_text(cls.strip()), "valid"
    except (OSError, ValueError, TypeError):
        return None, "unreadable"


def save_persistence_baseline(baseline_file: str, bdaddr_class: str, now_ts: float) -> None:
    """Persist ONLY redacted BD_ADDR class (never raw address) as reboot baseline."""
    payload = {
        "bdaddr_class": redact_text(bdaddr_class),
        "matches_target": "yes",
        "recorded_utc": format_utc(now_ts),
    }
    _atomic_write_text(baseline_file, json.dumps(payload, indent=2, sort_keys=True) + "\n")


def find_adapter_object(
    objects: Dict[str, Dict[str, Dict[str, Any]]],
    adapter_name: str,
) -> Tuple[Optional[str], Optional[Dict[str, Any]]]:
    """Find the BlueZ Adapter1 object matching adapter_name (e.g. 'hci0')."""
    wanted_path = f"/org/bluez/{adapter_name}"
    if wanted_path in objects and BLUEZ_ADAPTER_IFACE in objects[wanted_path]:
        return wanted_path, objects[wanted_path][BLUEZ_ADAPTER_IFACE]
    for path, ifaces in sorted(objects.items()):
        if BLUEZ_ADAPTER_IFACE in ifaces and path.rstrip("/").endswith(f"/{adapter_name}"):
            return path, ifaces[BLUEZ_ADAPTER_IFACE]
    return None, None


def evaluate_health(
    backend: ReadOnlyBluezBackend,
    setup_provider: SetupStatusProvider,
    adapter: str = DEFAULT_ADAPTER,
    bdaddr_file: str = DEFAULT_BDADDR_FILE,
    state_file: Optional[str] = DEFAULT_STATE_FILE,
    update_state: bool = False,
    expected_bdaddr_class: Optional[str] = None,
    persistence_guard: bool = False,
    baseline_file: Optional[str] = DEFAULT_BASELINE_FILE,
    now_fn: Callable[[], float] = time.time,
    boot_id_fn: Callable[[], str] = read_boot_id,
    uptime_fn: Callable[[], Optional[float]] = read_uptime_seconds,
) -> Tuple[int, Dict[str, Any], List[str]]:
    """Run read-only BlueZ health check (and optional persistence guard).

    Returns (exit_code, redacted_report_dict, extra_secrets_for_redaction).
    """
    now_ts = float(now_fn())
    now_utc = format_utc(now_ts)
    boot_id = boot_id_fn()
    uptime_s = uptime_fn()

    secrets: List[str] = []
    reasons: List[str] = []

    target_be, target_file_state, target_secrets = read_bdaddr_file(bdaddr_file)
    secrets.extend(target_secrets)

    setup_info = setup_provider.get_setup_status(now_ts)
    prev_state = load_health_state(state_file, boot_id)

    # Resolve persistence-guard baseline class if enabled
    before_class: Optional[str] = None
    baseline_source = "none"
    if expected_bdaddr_class:
        before_class = redact_text(expected_bdaddr_class.strip())
        baseline_source = "cli"
    elif persistence_guard:
        loaded_cls, loaded_state = load_persistence_baseline(baseline_file)
        if loaded_cls is not None:
            before_class = loaded_cls
            baseline_source = "baseline-file"
        else:
            before_class = "valid-unicast-global"
            baseline_source = f"default(baseline-{loaded_state})"

    # Query BlueZ D-Bus (strictly read-only)
    try:
        objects = backend.get_adapter_objects(adapter)
    except Exception as exc:
        msg = redact_text(str(exc), secrets)
        reasons.append(f"bluez-dbus-error({msg})")
        report = {
            "timestamp_utc": now_utc,
            "uptime_s": uptime_s,
            "adapter": adapter,
            "adapter_present": False,
            "powered": False,
            "power_state": "unknown",
            "pairable": False,
            "address_type": "unknown",
            "bdaddr_class": "unknown",
            "bdaddr_is_default": False,
            "target_file_state": target_file_state,
            "matches_target": "unknown",
            "powered_flips": prev_state["powered_flips"],
            "setup_unit_state": setup_info["setup_unit_state"],
            "setup_unit_result": setup_info["setup_unit_result"],
            "last_setup_success_utc": setup_info["last_setup_success_utc"],
            "setup_last_success_age_s": setup_info["setup_last_success_age_s"],
            "setup_source": setup_info["setup_source"],
            "first_healthy_uptime_s": prev_state["first_healthy_uptime_s"],
            "persistence_guard": persistence_guard,
            "before_class": before_class,
            "after_class": "unknown",
            "before_eq_after": "no" if before_class else "n/a",
            "baseline_source": baseline_source,
            "guard_status": "FAIL" if persistence_guard else "n/a",
            "status": "unusable",
            "exit_code": EXIT_UNUSABLE,
            "reasons": reasons,
        }
        return EXIT_UNUSABLE, report, secrets

    adapter_path, adapter_props = find_adapter_object(objects, adapter)
    if adapter_path is None or adapter_props is None:
        reasons.append("adapter-missing")
        powered_flips = prev_state["powered_flips"]
        report = {
            "timestamp_utc": now_utc,
            "uptime_s": uptime_s,
            "adapter": adapter,
            "adapter_present": False,
            "powered": False,
            "power_state": "absent",
            "pairable": False,
            "address_type": "unknown",
            "bdaddr_class": "unknown",
            "bdaddr_is_default": False,
            "target_file_state": target_file_state,
            "matches_target": "unknown",
            "powered_flips": powered_flips,
            "setup_unit_state": setup_info["setup_unit_state"],
            "setup_unit_result": setup_info["setup_unit_result"],
            "last_setup_success_utc": setup_info["last_setup_success_utc"],
            "setup_last_success_age_s": setup_info["setup_last_success_age_s"],
            "setup_source": setup_info["setup_source"],
            "first_healthy_uptime_s": prev_state["first_healthy_uptime_s"],
            "persistence_guard": persistence_guard,
            "before_class": before_class,
            "after_class": "unknown",
            "before_eq_after": "no" if before_class else "n/a",
            "baseline_source": baseline_source,
            "guard_status": "FAIL" if persistence_guard else "n/a",
            "status": "no-adapter",
            "exit_code": EXIT_NO_ADAPTER,
            "reasons": reasons,
        }
        if update_state and state_file:
            new_state = dict(prev_state)
            new_state["checks_count"] = prev_state["checks_count"] + 1
            new_state["first_check_utc"] = prev_state["first_check_utc"] or now_utc
            new_state["last_check_utc"] = now_utc
            _atomic_write_text(state_file, json.dumps(new_state, indent=2, sort_keys=True) + "\n")
        return EXIT_NO_ADAPTER, report, secrets

    raw_addr = adapter_props.get("Address")
    if isinstance(raw_addr, str) and raw_addr.strip():
        secrets.append(raw_addr.strip())
        secrets.append(raw_addr.strip().replace(":", "-"))
        secrets.append(raw_addr.strip().replace(":", "_"))

    ctrl_be: Optional[bytes] = None
    if isinstance(raw_addr, str):
        try:
            ctrl_be = parse_bdaddr_be(raw_addr, allow_default=True)
        except ValueError:
            ctrl_be = None

    bdaddr_class = classify_bdaddr_be(ctrl_be)
    bdaddr_is_default = is_default_bdaddr_be(ctrl_be)
    powered = bool(adapter_props.get("Powered", False))
    pairable = bool(adapter_props.get("Pairable", False))
    address_type = redact_text(str(adapter_props.get("AddressType") or "unknown"), secrets)

    raw_power_state = adapter_props.get("PowerState")
    if isinstance(raw_power_state, str) and raw_power_state.strip():
        power_state = redact_text(raw_power_state.strip().lower(), secrets)
    else:
        power_state = "on" if powered else "off"

    if target_be is not None and ctrl_be is not None:
        matches_target = "yes" if ctrl_be == target_be else "no"
    else:
        matches_target = "unknown"

    # Compute Powered flips since boot/start
    powered_flips = prev_state["powered_flips"]
    if prev_state["last_powered"] is not None and prev_state["last_powered"] != powered:
        powered_flips += 1

    # Evaluate health criteria (note: Pairable=no is normal and healthy)
    if not powered:
        reasons.append("adapter-not-powered")
    if power_state != "on":
        reasons.append(f"power-state-{power_state}")
    if bdaddr_class not in VALID_USABLE_BDADDR_CLASSES:
        reasons.append(f"invalid-bdaddr-class({bdaddr_class})")
    if matches_target == "no":
        reasons.append("bdaddr-target-mismatch")

    # Optional expected class check & persistence guard invariants
    before_eq_after = "n/a"
    if before_class is not None:
        before_eq_after = "yes" if bdaddr_class == before_class else "no"
        if bdaddr_class != before_class:
            reasons.append(f"bdaddr-class-mismatch({before_class}->{bdaddr_class})")

    if persistence_guard:
        if matches_target != "yes":
            if "bdaddr-target-mismatch" not in reasons:
                reasons.append(f"matches-target-{matches_target}({target_file_state})")

    exit_code = EXIT_HEALTHY if not reasons else EXIT_UNUSABLE
    status_label = "healthy" if exit_code == EXIT_HEALTHY else "unusable"
    guard_status = (
        ("PASS" if exit_code == EXIT_HEALTHY else "FAIL")
        if persistence_guard
        else "n/a"
    )

    first_healthy_utc = prev_state["first_healthy_utc"]
    first_healthy_uptime_s = prev_state["first_healthy_uptime_s"]
    if exit_code == EXIT_HEALTHY and first_healthy_utc is None:
        first_healthy_utc = now_utc
        first_healthy_uptime_s = uptime_s

    if update_state and state_file:
        new_state = {
            "boot_id": boot_id,
            "checks_count": prev_state["checks_count"] + 1,
            "last_powered": powered,
            "powered_flips": powered_flips,
            "last_bdaddr_class": bdaddr_class,
            "first_check_utc": prev_state["first_check_utc"] or now_utc,
            "last_check_utc": now_utc,
            "first_healthy_utc": first_healthy_utc,
            "first_healthy_uptime_s": first_healthy_uptime_s,
        }
        _atomic_write_text(state_file, json.dumps(new_state, indent=2, sort_keys=True) + "\n")

    report = {
        "timestamp_utc": now_utc,
        "uptime_s": uptime_s,
        "adapter": adapter,
        "adapter_present": True,
        "powered": powered,
        "power_state": power_state,
        "pairable": pairable,
        "address_type": address_type,
        "bdaddr_class": bdaddr_class,
        "bdaddr_is_default": bdaddr_is_default,
        "target_file_state": target_file_state,
        "matches_target": matches_target,
        "powered_flips": powered_flips,
        "setup_unit_state": setup_info["setup_unit_state"],
        "setup_unit_result": setup_info["setup_unit_result"],
        "last_setup_success_utc": setup_info["last_setup_success_utc"],
        "setup_last_success_age_s": setup_info["setup_last_success_age_s"],
        "setup_source": setup_info["setup_source"],
        "first_healthy_uptime_s": first_healthy_uptime_s,
        "persistence_guard": persistence_guard,
        "before_class": before_class,
        "after_class": bdaddr_class,
        "before_eq_after": before_eq_after,
        "baseline_source": baseline_source,
        "guard_status": guard_status,
        "status": status_label,
        "exit_code": exit_code,
        "reasons": reasons,
    }
    return exit_code, report, secrets


def format_report_lines(report: Dict[str, Any], secrets: Iterable[str] = ()) -> str:
    """Format health report as redacted single-key lines."""
    age = report["setup_last_success_age_s"]
    age_str = f"{age}s" if age is not None else "unknown"
    uptime = report["uptime_s"]
    uptime_str = f"{uptime}s" if uptime is not None else "unknown"
    first_ok = report["first_healthy_uptime_s"]
    first_ok_str = f"{first_ok}s" if first_ok is not None else "none"

    lines = [
        f"timestamp_utc={report['timestamp_utc']}",
        f"uptime={uptime_str}",
        f"adapter={report['adapter']}",
        f"adapter_present={'yes' if report['adapter_present'] else 'no'}",
        f"powered={'yes' if report['powered'] else 'no'}",
        f"power_state={report['power_state']}",
        f"pairable={'yes' if report['pairable'] else 'no'}",
        f"address_type={report['address_type']}",
        f"bdaddr_class={report['bdaddr_class']}",
        f"bdaddr_is_default={'yes' if report['bdaddr_is_default'] else 'no'}",
        f"matches_target={report['matches_target']}",
        f"powered_flips={report['powered_flips']}",
        f"setup_unit_state={report['setup_unit_state']}",
        f"setup_unit_result={report['setup_unit_result']}",
        f"last_setup_success_utc={report['last_setup_success_utc']}",
        f"setup_last_success_age={age_str}",
        f"first_healthy_uptime={first_ok_str}",
    ]
    if report.get("before_class") is not None or report.get("persistence_guard"):
        lines.extend([
            f"before_class={report['before_class'] or 'unknown'}",
            f"after_class={report['after_class']}",
            f"before_eq_after={report['before_eq_after']}",
            f"guard={report['guard_status']}",
        ])
    lines.append(f"status={report['status']}")
    lines.append(f"exit_code={report['exit_code']}")
    if report["reasons"]:
        lines.append(f"reasons={','.join(report['reasons'])}")
    return "\n".join(redact_text(line, secrets) for line in lines) + "\n"


def update_markers(
    exit_code: int,
    report: Dict[str, Any],
    secrets: Iterable[str],
    unhealthy_marker: Optional[str],
    healthy_marker: Optional[str],
) -> None:
    """Write or clear redacted `/run/` marker files based on health exit code."""
    body = format_report_lines(report, secrets)
    if exit_code == EXIT_HEALTHY:
        if unhealthy_marker and os.path.exists(unhealthy_marker):
            reason = _is_forbidden_write_path(unhealthy_marker)
            if reason:
                raise ValueError(f"{reason}: {redact_text(unhealthy_marker)}")
            os.unlink(unhealthy_marker)
        if healthy_marker:
            _atomic_write_text(healthy_marker, body)
    else:
        if healthy_marker and os.path.exists(healthy_marker):
            reason = _is_forbidden_write_path(healthy_marker)
            if reason:
                raise ValueError(f"{reason}: {redact_text(healthy_marker)}")
            os.unlink(healthy_marker)
        if unhealthy_marker:
            _atomic_write_text(unhealthy_marker, body)


def _use_red_color(color_mode: str, stream: Any) -> bool:
    if os.environ.get("NO_COLOR"):
        return False
    if color_mode == "always":
        return True
    if color_mode == "never":
        return False
    return bool(hasattr(stream, "isatty") and stream.isatty())


def format_guard_error_line(
    report: Dict[str, Any],
    secrets: Iterable[str],
    use_color: bool,
) -> str:
    raw = (
        f"{PROG}: PERSISTENCE GUARD FAILED: "
        f"adapter_present={'yes' if report['adapter_present'] else 'no'} "
        f"before_class={report['before_class'] or 'unknown'} "
        f"after_class={report['after_class']} "
        f"before_eq_after={report['before_eq_after']} "
        f"matches_target={report['matches_target']} "
        f"reasons={','.join(report['reasons']) or 'unknown'}"
    )
    redacted = redact_text(raw, secrets)
    if use_color:
        return f"{ANSI_RED_BOLD}{redacted}{ANSI_RESET}"
    return redacted


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog=PROG,
        description=(
            "Read-only Bluetooth recovery health check and BD_ADDR persistence guard "
            "for beyond2lte (no pairing, no audio, fully redacted)."
        ),
    )
    p.add_argument(
        "--adapter",
        default=DEFAULT_ADAPTER,
        help=f"BlueZ adapter name (default: {DEFAULT_ADAPTER})",
    )
    p.add_argument(
        "--bdaddr-file",
        default=DEFAULT_BDADDR_FILE,
        help=f"Device-private target BD_ADDR file (default: {DEFAULT_BDADDR_FILE})",
    )
    p.add_argument(
        "--setup-unit",
        default=DEFAULT_SETUP_UNIT,
        help=f"systemd setup unit name (default: {DEFAULT_SETUP_UNIT})",
    )
    p.add_argument(
        "--setup-log",
        default=DEFAULT_SETUP_LOG,
        help=f"Boot wrapper log path fallback (default: {DEFAULT_SETUP_LOG})",
    )
    p.add_argument(
        "--state-file",
        default=None,
        help=f"Per-boot flip tracking JSON file (default: {DEFAULT_STATE_FILE} or <marker-dir>/state.json)",
    )
    p.add_argument(
        "--update-state",
        action="store_true",
        help="Update the per-boot flip/health state file (off by default for pure read-only CLI checks)",
    )
    p.add_argument(
        "--marker-dir",
        default=None,
        help="Directory under /run/ for unattended-boot markers (unhealthy, healthy, state.json)",
    )
    p.add_argument(
        "--unhealthy-marker",
        default=None,
        help="Explicit unhealthy marker file path under /run/ (written on exit 1/2, removed on exit 0)",
    )
    p.add_argument(
        "--healthy-marker",
        default=None,
        help="Explicit healthy marker file path under /run/ (written on exit 0, removed on exit 1/2)",
    )
    p.add_argument(
        "--expected-bdaddr-class",
        "--before-class",
        dest="expected_bdaddr_class",
        default=None,
        help="Expected BD_ADDR category (e.g. valid-unicast-global) to enforce",
    )
    p.add_argument(
        "--persistence-guard",
        action="store_true",
        help="Enforce reboot BD_ADDR category stability (before_eq_after=yes & matches_target=yes) with red stderr error channel",
    )
    p.add_argument(
        "--baseline-file",
        default=DEFAULT_BASELINE_FILE,
        help=f"Redacted BD_ADDR category baseline JSON file (default: {DEFAULT_BASELINE_FILE})",
    )
    p.add_argument(
        "--record-baseline",
        action="store_true",
        help="Record the current healthy redacted BD_ADDR category to --baseline-file (never writes raw BD_ADDR)",
    )
    p.add_argument(
        "--color",
        choices=("always", "auto", "never"),
        default="always",
        help="ANSI red error highlighting for persistence-guard failures (default: always; respects NO_COLOR)",
    )
    p.add_argument(
        "--json",
        action="store_true",
        help="Emit redacted JSON report on stdout",
    )
    return p


def run_cli(
    argv: Optional[List[str]] = None,
    backend: Optional[ReadOnlyBluezBackend] = None,
    setup_provider: Optional[SetupStatusProvider] = None,
    now_fn: Callable[[], float] = time.time,
    boot_id_fn: Callable[[], str] = read_boot_id,
    uptime_fn: Callable[[], Optional[float]] = read_uptime_seconds,
) -> int:
    args = build_parser().parse_args(argv)

    be = backend or BusctlReadOnlyBluezBackend()
    sp = setup_provider or SystemdSetupStatusProvider(
        unit_name=args.setup_unit,
        boot_log_path=args.setup_log,
    )

    unhealthy_marker = args.unhealthy_marker
    healthy_marker = args.healthy_marker
    state_file = args.state_file
    if args.marker_dir:
        if unhealthy_marker is None:
            unhealthy_marker = os.path.join(args.marker_dir, "unhealthy")
        if healthy_marker is None:
            healthy_marker = os.path.join(args.marker_dir, "healthy")
        if state_file is None:
            state_file = os.path.join(args.marker_dir, "state.json")
    elif state_file is None:
        state_file = DEFAULT_STATE_FILE

    # Validate write paths early before modifying anything
    write_targets = []
    if args.update_state and state_file:
        write_targets.append(state_file)
    if unhealthy_marker:
        write_targets.append(unhealthy_marker)
    if healthy_marker:
        write_targets.append(healthy_marker)
    if args.record_baseline:
        write_targets.append(args.baseline_file)
    for target in write_targets:
        reason = _is_forbidden_write_path(target)
        if reason:
            print(
                f"{PROG}: ERROR: {reason} ({redact_text(target)})",
                file=sys.stderr,
                flush=True,
            )
            return EXIT_UNUSABLE

    rc, report, secrets = evaluate_health(
        backend=be,
        setup_provider=sp,
        adapter=args.adapter,
        bdaddr_file=args.bdaddr_file,
        state_file=state_file,
        update_state=args.update_state,
        expected_bdaddr_class=args.expected_bdaddr_class,
        persistence_guard=args.persistence_guard,
        baseline_file=args.baseline_file,
        now_fn=now_fn,
        boot_id_fn=boot_id_fn,
        uptime_fn=uptime_fn,
    )

    if args.record_baseline:
        if rc != EXIT_HEALTHY or report["matches_target"] != "yes":
            err_msg = (
                f"{PROG}: ERROR: refusing to record persistence baseline while unhealthy "
                f"(status={report['status']}, bdaddr_class={report['bdaddr_class']}, "
                f"matches_target={report['matches_target']})"
            )
            print(redact_text(err_msg, secrets), file=sys.stderr, flush=True)
            return rc if rc != EXIT_HEALTHY else EXIT_UNUSABLE
        save_persistence_baseline(args.baseline_file, report["bdaddr_class"], now_fn())
        report["baseline_recorded"] = True

    if unhealthy_marker or healthy_marker:
        update_markers(rc, report, secrets, unhealthy_marker, healthy_marker)

    if args.json:
        # Defense-in-depth: scrub serialized JSON output too
        serialized = json.dumps(report, indent=2, sort_keys=True)
        print(redact_text(serialized, secrets), flush=True)
    else:
        print(format_report_lines(report, secrets), end="", flush=True)

    if rc != EXIT_HEALTHY and (args.persistence_guard or args.expected_bdaddr_class):
        use_color = _use_red_color(args.color, sys.stderr)
        print(format_guard_error_line(report, secrets, use_color), file=sys.stderr, flush=True)

    return rc


def main() -> int:
    return run_cli()


if __name__ == "__main__":
    sys.exit(main())
