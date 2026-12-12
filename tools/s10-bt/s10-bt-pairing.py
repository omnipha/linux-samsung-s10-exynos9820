#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""
s10-bt-pairing - Redacted BlueZ status, non-audio pairing, and reconnect check.

Issue #19 Phase 3 helper for Samsung Galaxy S10+ (SM-G975F, beyond2lte):
  1. `status` (strictly read-only): inspects BlueZ over D-Bus
     (`org.freedesktop.DBus.ObjectManager.GetManagedObjects` via `busctl`),
     reporting adapter presence, `Powered`, controller BD_ADDR classification
     and `matches_target` against `/etc/bluetooth/beyond2lte-bdaddr`, and
     paired/connected devices.
  2. `pair`: pairs, trusts, and connects a non-audio peripheral (keyboard,
     mouse, or HID device) via `bluetoothctl` (`Agent1` registration with
     PIN/passkey/SSP support) or `--dbus-only` (`Device1.Pair` / `Trusted` /
     `Connect`). Explicitly refuses audio peripherals (A2DP/HFP/HSP/SCO/LE Audio).
  3. `verify-reconnect`: post-reboot persistence check that verifies controller
     readiness, stable non-default BD_ADDR, persisted pairing/trust, and
     automatic reconnection of a non-audio peripheral, emitting a concise
     redacted summary.

Privacy & scope policy:
  - Raw BD/MAC addresses, BlueZ `dev_XX_XX_...` paths, PIN codes, SSIDs,
    IMEIs, and serial numbers are NEVER printed to stdout, stderr, or files.
  - Audio profiles (A2DP/HFP/HSP/SCO/AVRCP/LE Audio) are explicitly excluded.
  - Uses only Python 3 standard library plus system `busctl` / `bluetoothctl`.
"""

import argparse
import json
import os
import re
import select
import subprocess
import sys
import time
from typing import Any, Callable, Dict, Iterable, List, Optional, Tuple

PROG = "s10-bt-pairing"
DEFAULT_BDADDR_FILE = "/etc/bluetooth/beyond2lte-bdaddr"
DEFAULT_ADAPTER = "hci0"

BLUEZ_BUS = "org.bluez"
BLUEZ_ADAPTER_IFACE = "org.bluez.Adapter1"
BLUEZ_DEVICE_IFACE = "org.bluez.Device1"
DBUS_OBJECT_MANAGER_IFACE = "org.freedesktop.DBus.ObjectManager"

# Known Broadcom unconfigured / invalid default BD_ADDRs (big-endian 6 bytes),
# matching drivers/bluetooth/btbcm.c and tools/s10-bt/s10-bt-setup.py.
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

# Bluetooth SIG 16-bit audio/voice profile UUIDs (explicitly excluded by #19 policy).
AUDIO_PROFILE_UUIDS: Dict[str, str] = {
    "1108": "HSP",
    "110a": "A2DP-Source",
    "110b": "A2DP-Sink",
    "110c": "AVRCP-Target",
    "110d": "A2DP",
    "110e": "AVRCP",
    "110f": "AVRCP-Controller",
    "1112": "HSP-AG",
    "111e": "HFP",
    "111f": "HFP-AG",
    "1131": "Headset-HS",
    "184d": "VCS-LE-Audio",
    "184e": "ASCS-LE-Audio",
    "184f": "BASS-LE-Audio",
    "1850": "PACS-LE-Audio",
    "1853": "CAS-LE-Audio",
}

# Known non-audio peripheral / HID profile UUIDs.
NON_AUDIO_PROFILE_UUIDS: Dict[str, str] = {
    "1124": "HID",
    "1200": "PnP",
    "1800": "GAP",
    "1801": "GATT",
    "180a": "DIS",
    "180f": "BAS",
    "1812": "HOGP",
}

AUDIO_ICONS = frozenset({
    "audio-card",
    "audio-headset",
    "audio-headphones",
    "audio-speakers",
    "multimedia-player",
})

HID_DEVICE_TYPES = frozenset({
    "keyboard",
    "mouse",
    "keyboard-mouse",
    "hid",
    "touchpad",
    "tablet",
    "gamepad",
})

VALID_CAPABILITIES = (
    "KeyboardDisplay",
    "KeyboardOnly",
    "DisplayYesNo",
    "DisplayOnly",
    "NoInputNoOutput",
)

ANSI_ESCAPE_RE = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]|\x01|\x02")
BDADDR_RE = re.compile(r"^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$")
MAC_COLON_RE = re.compile(r"\b(?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}\b")
MAC_DASH_RE = re.compile(r"\b(?:[0-9A-Fa-f]{2}-){5}[0-9A-Fa-f]{2}\b")
BLUEZ_DEV_PATH_RE = re.compile(r"dev_(?:[0-9A-Fa-f]{2}_){5}[0-9A-Fa-f]{2}")
IMEI_RE = re.compile(r"\b\d{15}\b")
UUID_BASE_RE = re.compile(
    r"^0000([0-9a-f]{4})-0000-1000-8000-00805f9b34fb$", re.IGNORECASE
)


def redact_text(text: str, extra_secrets: Iterable[str] = ()) -> str:
    """Scrub BD/MAC addresses, BlueZ dev_ paths, 15-digit IMEIs, and explicit secrets."""
    if not text:
        return ""
    out = text
    for secret in extra_secrets:
        if secret:
            out = re.sub(re.escape(secret), "<redacted>", out, flags=re.IGNORECASE)
    out = BLUEZ_DEV_PATH_RE.sub("dev_<redacted>", out)
    out = MAC_COLON_RE.sub("<redacted-addr>", out)
    out = MAC_DASH_RE.sub("<redacted-addr>", out)
    out = IMEI_RE.sub("<redacted-id>", out)
    return out


def sanitize_alias(alias: Any) -> str:
    """Return a single-line redacted device alias (never leaking a MAC address)."""
    if not isinstance(alias, str):
        return "<unnamed>"
    cleaned = " ".join(alias.split())
    cleaned = redact_text(cleaned).strip()
    return cleaned or "<unnamed>"


def log(msg: str) -> None:
    print(f"{PROG}: {redact_text(msg)}", flush=True)


def err(msg: str) -> None:
    print(f"{PROG}: ERROR: {redact_text(msg)}", file=sys.stderr, flush=True)


def parse_bdaddr_be(text: str, allow_default: bool = False) -> bytes:
    """Parse canonical 'XX:XX:XX:XX:XX:XX' into 6-byte big-endian bytes.

    Never embeds the raw address in raised exception messages.
    """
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


def read_bdaddr_file(path: str) -> Tuple[Optional[bytes], str]:
    """Read and validate a device-private ASCII BD_ADDR file.

    Returns (addr_be_or_None, state_label). Never exposes the address.
    """
    if not path or not os.path.isfile(path):
        return None, "missing"
    try:
        with open(path, "r", encoding="ascii", errors="strict") as f:
            raw = f.read(64)
        return parse_bdaddr_be(raw, allow_default=False), "valid"
    except PermissionError:
        return None, "unreadable(permission-denied)"
    except Exception as exc:
        return None, f"invalid({redact_text(str(exc))})"


def short_uuid(uuid: str) -> str:
    """Normalize a standard Bluetooth Base UUID to its 4-hex lowercase form."""
    s = str(uuid).strip().lower()
    m = UUID_BASE_RE.match(s)
    if m:
        return m.group(1)
    if len(s) == 4 and all(c in "0123456789abcdef" for c in s):
        return s
    return s


def classify_audio_profiles(uuids: Iterable[str]) -> List[str]:
    found = set()
    for u in uuids or ():
        su = short_uuid(u)
        if su in AUDIO_PROFILE_UUIDS:
            found.add(AUDIO_PROFILE_UUIDS[su])
    return sorted(found)


def classify_non_audio_profiles(uuids: Iterable[str]) -> List[str]:
    found = set()
    for u in uuids or ():
        su = short_uuid(u)
        if su in NON_AUDIO_PROFILE_UUIDS:
            found.add(NON_AUDIO_PROFILE_UUIDS[su])
    return sorted(found)


def is_audio_device(props: Dict[str, Any]) -> bool:
    """Return True if Device1 properties indicate any audio/voice capability."""
    if classify_audio_profiles(props.get("UUIDs") or ()):
        return True
    icon = str(props.get("Icon") or "").strip().lower()
    if icon in AUDIO_ICONS:
        return True
    cod = props.get("Class")
    if isinstance(cod, int):
        major_class = (cod >> 8) & 0x1F
        if major_class == 0x04:  # Major Device Class: Audio/Video
            return True
    appearance = props.get("Appearance")
    if isinstance(appearance, int):
        category = appearance & 0xFFC0
        if category in (0x0840, 0x0880):  # Audio Sink / Audio Source categories
            return True
    return False


def classify_device_type(props: Dict[str, Any]) -> str:
    """Classify a BlueZ Device1 into a redacted non-identifying peripheral type."""
    if is_audio_device(props):
        return "audio-excluded"

    icon = str(props.get("Icon") or "").strip().lower()
    icon_map = {
        "input-keyboard": "keyboard",
        "input-mouse": "mouse",
        "input-gaming": "gamepad",
        "input-tablet": "tablet",
        "input-touchpad": "touchpad",
    }
    if icon in icon_map:
        return icon_map[icon]

    appearance = props.get("Appearance")
    if isinstance(appearance, int):
        if appearance == 0x03C1:
            return "keyboard"
        if appearance == 0x03C2:
            return "mouse"
        if appearance == 0x03C4:
            return "gamepad"
        if appearance == 0x03C5:
            return "tablet"
        if 0x03C0 <= appearance <= 0x03CF:
            return "hid"

    cod = props.get("Class")
    if isinstance(cod, int):
        major_class = (cod >> 8) & 0x1F
        if major_class == 0x05:  # Major Device Class: Peripheral (HID)
            sub_bits = (cod >> 6) & 0x03
            if sub_bits == 0x01:
                return "keyboard"
            if sub_bits == 0x02:
                return "mouse"
            if sub_bits == 0x03:
                return "keyboard-mouse"
            return "hid"

    non_audio = set(classify_non_audio_profiles(props.get("UUIDs") or ()))
    if "HID" in non_audio or "HOGP" in non_audio:
        return "hid"

    return "peripheral"


def matches_device_type_filter(device_type: str, type_filter: str) -> bool:
    if device_type == "audio-excluded":
        return False
    tf = (type_filter or "any-non-audio").strip().lower()
    if tf == "any-non-audio":
        return True
    if tf == "hid":
        return device_type in HID_DEVICE_TYPES
    if tf == "keyboard":
        return device_type in ("keyboard", "keyboard-mouse")
    if tf == "mouse":
        return device_type in ("mouse", "keyboard-mouse", "touchpad")
    return device_type == tf


def _unwrap_busctl_variant(val: Any) -> Any:
    """Unwrap `busctl --json=short` variant envelopes `{"type": ..., "data": ...}`."""
    if isinstance(val, dict) and set(val.keys()) == {"type", "data"} and isinstance(val["type"], str):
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


def parse_single_property(payload: Any) -> Any:
    """Normalize `busctl --json=short` `Properties.Get` output."""
    if isinstance(payload, str):
        payload = json.loads(payload)
    if isinstance(payload, dict) and "data" in payload and isinstance(payload["data"], list):
        if not payload["data"]:
            return None
        return _unwrap_busctl_variant(payload["data"][0])
    return _unwrap_busctl_variant(payload)


class BluezBackend:
    """Abstract interface for BlueZ D-Bus queries and device operations."""

    def get_managed_objects(self) -> Dict[str, Dict[str, Dict[str, Any]]]:
        raise NotImplementedError

    def start_discovery(self, adapter_path: str) -> None:
        raise NotImplementedError

    def stop_discovery(self, adapter_path: str) -> None:
        raise NotImplementedError

    def pair_device_dbus(self, device_path: str) -> None:
        raise NotImplementedError

    def set_trusted_dbus(self, device_path: str, trusted: bool) -> None:
        raise NotImplementedError

    def connect_device_dbus(self, device_path: str) -> None:
        raise NotImplementedError

    def disconnect_device_dbus(self, device_path: str) -> None:
        raise NotImplementedError


class BusctlBluezBackend(BluezBackend):
    """System D-Bus BlueZ backend using systemd `busctl` (no third-party Python deps)."""

    def __init__(self, busctl_bin: str = "busctl", timeout: float = 15.0):
        self.busctl_bin = busctl_bin
        self.timeout = timeout

    def _run(self, args: List[str], timeout: Optional[float] = None) -> subprocess.CompletedProcess:
        cmd = [self.busctl_bin, "--system"] + args
        try:
            cp = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                timeout=timeout or self.timeout,
                check=False,
            )
        except FileNotFoundError as exc:
            raise RuntimeError(f"required D-Bus CLI '{self.busctl_bin}' not found") from exc
        if cp.returncode != 0:
            raise RuntimeError(
                f"busctl command failed (rc={cp.returncode}): {redact_text(cp.stderr.strip())}"
            )
        return cp

    DEVICE_SAFE_PROPERTIES = (
        "Adapter",
        "Address",
        "AddressType",
        "Alias",
        "Appearance",
        "Bonded",
        "Class",
        "Connected",
        "Icon",
        "Name",
        "Paired",
        "ServicesResolved",
        "Trusted",
        "UUIDs",
    )

    @staticmethod
    def _is_busctl_json_error(stderr: str) -> bool:
        low = (stderr or "").lower()
        return "failed to create new json object" in low or "invalid argument" in low

    def _run_raw(self, args: List[str], timeout: Optional[float] = None) -> subprocess.CompletedProcess:
        cmd = [self.busctl_bin, "--system"] + args
        try:
            return subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                timeout=timeout or self.timeout,
                check=False,
            )
        except FileNotFoundError as exc:
            raise RuntimeError(f"required D-Bus CLI '{self.busctl_bin}' not found") from exc

    def _get_device_props_fallback(self, device_path: str) -> Optional[Dict[str, Any]]:
        cp = self._run_raw([
            "--json=short",
            "call",
            BLUEZ_BUS,
            device_path,
            "org.freedesktop.DBus.Properties",
            "GetAll",
            "s",
            BLUEZ_DEVICE_IFACE,
        ])
        if cp.returncode == 0:
            return parse_properties_map(cp.stdout)
        if not self._is_busctl_json_error(cp.stderr):
            return None

        props: Dict[str, Any] = {}
        for prop in self.DEVICE_SAFE_PROPERTIES:
            prop_cp = self._run_raw([
                "--json=short",
                "call",
                BLUEZ_BUS,
                device_path,
                "org.freedesktop.DBus.Properties",
                "Get",
                "ss",
                BLUEZ_DEVICE_IFACE,
                prop,
            ])
            if prop_cp.returncode == 0:
                props[prop] = parse_single_property(prop_cp.stdout)
        return props or None

    def get_managed_objects(self) -> Dict[str, Dict[str, Dict[str, Any]]]:
        cp = self._run_raw([
            "--json=short",
            "call",
            BLUEZ_BUS,
            "/",
            DBUS_OBJECT_MANAGER_IFACE,
            "GetManagedObjects",
        ])
        if cp.returncode == 0:
            return parse_managed_objects(cp.stdout)
        if not self._is_busctl_json_error(cp.stderr):
            raise RuntimeError(
                f"busctl command failed (rc={cp.returncode}): {redact_text(cp.stderr.strip())}"
            )

        tree_cp = self._run(["tree", "--list", BLUEZ_BUS])
        objects: Dict[str, Dict[str, Dict[str, Any]]] = {}
        for raw_path in tree_cp.stdout.splitlines():
            path = raw_path.strip()
            if not path.startswith("/org/bluez/") or path == "/org/bluez/test":
                continue
            rel = path[len("/org/bluez/"):]
            if "/" not in rel:
                adapter_cp = self._run_raw([
                    "--json=short",
                    "call",
                    BLUEZ_BUS,
                    path,
                    "org.freedesktop.DBus.Properties",
                    "GetAll",
                    "s",
                    BLUEZ_ADAPTER_IFACE,
                ])
                if adapter_cp.returncode == 0:
                    objects[path] = {BLUEZ_ADAPTER_IFACE: parse_properties_map(adapter_cp.stdout)}
            elif "/dev_" in path and rel.count("/") == 1:
                dev_props = self._get_device_props_fallback(path)
                if dev_props:
                    objects[path] = {BLUEZ_DEVICE_IFACE: dev_props}
        return objects

    def start_discovery(self, adapter_path: str) -> None:
        self._run(["call", BLUEZ_BUS, adapter_path, BLUEZ_ADAPTER_IFACE, "StartDiscovery"])

    def stop_discovery(self, adapter_path: str) -> None:
        try:
            self._run(["call", BLUEZ_BUS, adapter_path, BLUEZ_ADAPTER_IFACE, "StopDiscovery"])
        except RuntimeError:
            pass

    def pair_device_dbus(self, device_path: str) -> None:
        self._run(
            ["call", BLUEZ_BUS, device_path, BLUEZ_DEVICE_IFACE, "Pair"],
            timeout=30.0,
        )

    def set_trusted_dbus(self, device_path: str, trusted: bool) -> None:
        self._run([
            "set-property",
            BLUEZ_BUS,
            device_path,
            BLUEZ_DEVICE_IFACE,
            "Trusted",
            "b",
            "true" if trusted else "false",
        ])

    def connect_device_dbus(self, device_path: str) -> None:
        self._run(
            ["call", BLUEZ_BUS, device_path, BLUEZ_DEVICE_IFACE, "Connect"],
            timeout=25.0,
        )

    def disconnect_device_dbus(self, device_path: str) -> None:
        try:
            self._run(["call", BLUEZ_BUS, device_path, BLUEZ_DEVICE_IFACE, "Disconnect"])
        except RuntimeError:
            pass


class BluetoothctlAgentRunner:
    """Runs a scripted non-audio pairing flow via `bluetoothctl` (Agent1 + Device1)."""

    def __init__(self, bluetoothctl_bin: str = "bluetoothctl"):
        self.bluetoothctl_bin = bluetoothctl_bin

    def pair_trust_connect(
        self,
        address: str,
        capability: str = "KeyboardDisplay",
        pin: Optional[str] = None,
        timeout: float = 30.0,
    ) -> Tuple[bool, str]:
        """Register Agent1, pair, trust, and connect a non-audio peripheral.

        Uses unbuffered fd reads so interactive prompts without trailing newlines
        (e.g. `Enter PIN code:`, `Confirm passkey ... (yes/no):`) are handled
        promptly without deadlocking. Raw `address` and `pin` are never returned.
        """
        if capability not in VALID_CAPABILITIES:
            raise ValueError(f"unsupported Agent1 capability: {capability}")

        secrets = [address]
        if pin:
            secrets.append(pin)

        env = os.environ.copy()
        env["TERM"] = "dumb"
        env["NO_COLOR"] = "1"

        proc = subprocess.Popen(
            [self.bluetoothctl_bin],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
            env=env,
        )
        assert proc.stdin is not None and proc.stdout is not None
        out_fd = proc.stdout.fileno()

        def send(line: str) -> None:
            if proc.poll() is None:
                proc.stdin.write((line + "\n").encode("utf-8"))
                proc.stdin.flush()

        paired_ok = False
        trusted_ok = False
        connected_ok = False
        stage = "init"
        buf = ""
        last_prompt_handled = ""
        deadline = time.monotonic() + max(5.0, timeout)

        def handle_text(chunk_line: str, is_complete_line: bool) -> Optional[Tuple[bool, str]]:
            nonlocal paired_ok, trusted_ok, connected_ok, stage, last_prompt_handled
            clean = ANSI_ESCAPE_RE.sub("", chunk_line).strip()
            if not clean:
                return None
            low = clean.lower()

            # Refuse any audio service authorization prompt if BlueZ asks
            if "authorize service" in low:
                if last_prompt_handled != clean:
                    last_prompt_handled = clean
                    if any(su in low for su in AUDIO_PROFILE_UUIDS):
                        send("no")
                        return False, "refused audio service authorization during pairing"
                    send("yes")
                return None

            if "confirm passkey" in low or "request confirmation" in low:
                if last_prompt_handled != clean:
                    last_prompt_handled = clean
                    send("yes")
                return None

            if "enter pin code" in low or "enter passkey" in low:
                if last_prompt_handled != clean:
                    last_prompt_handled = clean
                    if pin:
                        send(pin)
                    else:
                        return False, "peripheral requested PIN/passkey (re-run with --pin)"
                return None

            if not is_complete_line:
                return None

            if "pairing successful" in low or "already exists" in low:
                paired_ok = True
                if stage == "pairing":
                    stage = "trusting"
                    send(f"trust {address}")
                return None

            if "failed to pair" in low:
                return False, redact_text(clean, extra_secrets=secrets)

            if "trust succeeded" in low:
                trusted_ok = True
                if stage == "trusting":
                    stage = "connecting"
                    send(f"connect {address}")
                return None

            if "connection successful" in low:
                connected_ok = True
                stage = "done"
                return True, "paired, trusted, and connected"

            if "failed to connect" in low:
                return False, redact_text(clean, extra_secrets=secrets)

            return None

        result: Optional[Tuple[bool, str]] = None
        try:
            send(f"agent {capability}")
            send("default-agent")
            send(f"pair {address}")
            stage = "pairing"

            while time.monotonic() < deadline and result is None:
                rem = max(0.05, min(0.5, deadline - time.monotonic()))
                rlist, _, _ = select.select([out_fd], [], [], rem)
                if not rlist:
                    if proc.poll() is not None:
                        break
                    continue
                raw = os.read(out_fd, 4096)
                if not raw:
                    break
                buf += raw.decode("utf-8", errors="replace").replace("\r", "\n")

                while "\n" in buf and result is None:
                    line, buf = buf.split("\n", 1)
                    result = handle_text(line, is_complete_line=True)

                if result is None and buf:
                    result = handle_text(buf, is_complete_line=False)
                    if result is None and last_prompt_handled and last_prompt_handled == ANSI_ESCAPE_RE.sub("", buf).strip():
                        buf = ""

            send("quit")
            try:
                proc.wait(timeout=3.0)
            except subprocess.TimeoutExpired:
                proc.terminate()
                proc.wait(timeout=2.0)
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=2.0)
            for stream in (proc.stdin, proc.stdout):
                if stream is not None:
                    try:
                        stream.close()
                    except OSError:
                        pass

        if result is not None:
            return result
        if paired_ok and trusted_ok and connected_ok:
            return True, "paired, trusted, and connected"
        summary = (
            f"incomplete bluetoothctl pairing flow "
            f"(stage={stage}, paired={paired_ok}, trusted={trusted_ok}, connected={connected_ok})"
        )
        return False, redact_text(summary, extra_secrets=secrets)


def _select_adapter(
    objects: Dict[str, Dict[str, Dict[str, Any]]],
    adapter_name: str,
) -> Tuple[Optional[str], Optional[Dict[str, Any]]]:
    adapters: List[Tuple[str, Dict[str, Any]]] = []
    for path, ifaces in sorted(objects.items()):
        if BLUEZ_ADAPTER_IFACE in ifaces:
            adapters.append((path, ifaces[BLUEZ_ADAPTER_IFACE]))
    if not adapters:
        return None, None
    if adapter_name:
        want_suffix = f"/{adapter_name}"
        for path, props in adapters:
            if path.endswith(want_suffix) or path == adapter_name:
                return path, props
        return None, None
    return adapters[0]


def _extract_devices_for_adapter(
    objects: Dict[str, Dict[str, Dict[str, Any]]],
    adapter_path: str,
) -> List[Tuple[str, Dict[str, Any]]]:
    prefix = adapter_path.rstrip("/") + "/"
    devices: List[Tuple[str, Dict[str, Any]]] = []
    for path, ifaces in sorted(objects.items()):
        props = ifaces.get(BLUEZ_DEVICE_IFACE)
        if props is None:
            continue
        dev_adapter = props.get("Adapter")
        if dev_adapter == adapter_path or path.startswith(prefix):
            devices.append((path, props))
    return devices


def _redact_device_record(props: Dict[str, Any]) -> Dict[str, Any]:
    uuids = props.get("UUIDs") or []
    audio_profiles = classify_audio_profiles(uuids)
    non_audio_profiles = classify_non_audio_profiles(uuids)
    audio_flag = is_audio_device(props)
    alias = sanitize_alias(props.get("Alias") or props.get("Name") or "")
    return {
        "alias": alias,
        "device_type": classify_device_type(props),
        "paired": bool(props.get("Paired", False)),
        "bonded": bool(props.get("Bonded", props.get("Paired", False))),
        "trusted": bool(props.get("Trusted", False)),
        "connected": bool(props.get("Connected", False)),
        "is_audio": audio_flag,
        "audio_profiles": audio_profiles,
        "profiles": non_audio_profiles,
    }


def _inspect_objects_status(
    objects: Dict[str, Dict[str, Dict[str, Any]]],
    adapter_name: str = DEFAULT_ADAPTER,
    bdaddr_file: str = DEFAULT_BDADDR_FILE,
) -> Dict[str, Any]:
    target_be, bdaddr_file_state = read_bdaddr_file(bdaddr_file)
    adapter_path, adapter_props = _select_adapter(objects, adapter_name)

    if adapter_path is None or adapter_props is None:
        return {
            "adapter_present": False,
            "adapter": adapter_name or "none",
            "powered": False,
            "pairable": False,
            "discoverable": False,
            "discovering": False,
            "address_type": "unknown",
            "bdaddr_class": "unknown",
            "bdaddr_is_default": False,
            "bdaddr_file_state": bdaddr_file_state,
            "matches_target": None,
            "paired_count": 0,
            "connected_count": 0,
            "paired_devices": [],
            "connected_devices": [],
            "audio_devices_present": False,
        }

    resolved_name = os.path.basename(adapter_path)
    raw_addr = adapter_props.get("Address")
    addr_be: Optional[bytes] = None
    if isinstance(raw_addr, str) and raw_addr.strip():
        try:
            addr_be = parse_bdaddr_be(raw_addr, allow_default=True)
        except ValueError:
            addr_be = None

    bdaddr_class = classify_bdaddr_be(addr_be)
    bdaddr_is_def = is_default_bdaddr_be(addr_be)
    matches_target: Optional[bool] = None
    if target_be is not None and addr_be is not None:
        matches_target = addr_be == target_be

    raw_devices = _extract_devices_for_adapter(objects, adapter_path)
    paired_devices: List[Dict[str, Any]] = []
    connected_devices: List[Dict[str, Any]] = []
    audio_devices_present = False

    for _, props in raw_devices:
        rec = _redact_device_record(props)
        if rec["paired"]:
            paired_devices.append(rec)
            if rec["is_audio"]:
                audio_devices_present = True
        if rec["connected"]:
            connected_devices.append(rec)
            if rec["is_audio"]:
                audio_devices_present = True

    return {
        "adapter_present": True,
        "adapter": resolved_name,
        "powered": bool(adapter_props.get("Powered", False)),
        "pairable": bool(adapter_props.get("Pairable", False)),
        "discoverable": bool(adapter_props.get("Discoverable", False)),
        "discovering": bool(adapter_props.get("Discovering", False)),
        "address_type": str(adapter_props.get("AddressType") or "unknown"),
        "bdaddr_class": bdaddr_class,
        "bdaddr_is_default": bdaddr_is_def,
        "bdaddr_file_state": bdaddr_file_state,
        "matches_target": matches_target,
        "paired_count": len(paired_devices),
        "connected_count": len(connected_devices),
        "paired_devices": paired_devices,
        "connected_devices": connected_devices,
        "audio_devices_present": audio_devices_present,
    }


def inspect_controller_status(
    backend: BluezBackend,
    adapter_name: str = DEFAULT_ADAPTER,
    bdaddr_file: str = DEFAULT_BDADDR_FILE,
) -> Dict[str, Any]:
    """Strictly read-only BlueZ controller & paired/connected devices status."""
    objects = backend.get_managed_objects()
    return _inspect_objects_status(
        objects, adapter_name=adapter_name, bdaddr_file=bdaddr_file
    )


def _find_matching_raw_device(
    objects: Dict[str, Dict[str, Dict[str, Any]]],
    adapter_path: str,
    alias: Optional[str] = None,
    target_addr_be: Optional[bytes] = None,
    device_type: str = "hid",
    require_paired: bool = False,
) -> Tuple[Optional[str], Optional[Dict[str, Any]], Optional[str]]:
    """Find a device under adapter_path matching selector criteria.

    Returns (device_path, raw_props, refusal_reason_or_None).
    If a device matched by explicit alias or target address is an audio device,
    returns (path, props, 'audio-excluded') so the caller can enforce the
    non-audio policy explicitly.
    """
    candidates = _extract_devices_for_adapter(objects, adapter_path)
    alias_norm = alias.strip().lower() if alias else None

    for path, props in candidates:
        if require_paired and not bool(props.get("Paired", False)):
            continue

        matched_explicit = False
        if target_addr_be is not None:
            raw_addr = props.get("Address")
            if isinstance(raw_addr, str):
                try:
                    if parse_bdaddr_be(raw_addr, allow_default=True) == target_addr_be:
                        matched_explicit = True
                except ValueError:
                    pass
            if not matched_explicit:
                continue

        if alias_norm is not None:
            cand_alias = str(props.get("Alias") or "").strip().lower()
            cand_name = str(props.get("Name") or "").strip().lower()
            if alias_norm not in (cand_alias, cand_name):
                continue
            matched_explicit = True

        dtype = classify_device_type(props)
        if dtype == "audio-excluded":
            if matched_explicit:
                return path, props, "audio-excluded"
            continue

        if matched_explicit:
            if device_type and device_type != "any-non-audio":
                if not matches_device_type_filter(dtype, device_type):
                    continue
            return path, props, None

        if matches_device_type_filter(dtype, device_type):
            return path, props, None

    return None, None, None


def run_pair_flow(
    backend: BluezBackend,
    agent_runner: Optional[BluetoothctlAgentRunner] = None,
    adapter_name: str = DEFAULT_ADAPTER,
    bdaddr_file: str = DEFAULT_BDADDR_FILE,
    alias: Optional[str] = None,
    target_file: Optional[str] = None,
    device_type: str = "hid",
    capability: str = "KeyboardDisplay",
    pin: Optional[str] = None,
    scan_timeout: float = 15.0,
    connect_timeout: float = 30.0,
    poll_interval: float = 1.0,
    dbus_only: bool = False,
    dry_run: bool = False,
    allow_default_bdaddr: bool = False,
) -> Tuple[int, Dict[str, Any]]:
    """Pair, trust, and connect a non-audio peripheral (keyboard/mouse/HID)."""
    status = inspect_controller_status(
        backend, adapter_name=adapter_name, bdaddr_file=bdaddr_file
    )
    if not status["adapter_present"]:
        return 1, {
            "result": "FAIL",
            "reason": f"adapter '{adapter_name}' not present in BlueZ",
            "controller": status,
        }
    if not status["powered"]:
        return 1, {
            "result": "FAIL",
            "reason": "adapter is powered off (power on before pairing)",
            "controller": status,
        }
    if not allow_default_bdaddr:
        if status["bdaddr_is_default"]:
            return 1, {
                "result": "FAIL",
                "reason": (
                    f"controller still uses default BD_ADDR ({status['bdaddr_class']}); "
                    "run s10-bt-setup before pairing so keys persist across reboot"
                ),
                "controller": status,
            }
        if status["matches_target"] is False:
            return 1, {
                "result": "FAIL",
                "reason": "controller BD_ADDR does not match device-private target file",
                "controller": status,
            }

    target_addr_be: Optional[bytes] = None
    if target_file:
        target_addr_be, tstate = read_bdaddr_file(target_file)
        if target_addr_be is None:
            return 1, {
                "result": "FAIL",
                "reason": f"target address file invalid ({tstate})",
                "controller": status,
            }

    objects = backend.get_managed_objects()
    adapter_path, _ = _select_adapter(objects, adapter_name)
    assert adapter_path is not None

    dev_path, dev_props, refusal = _find_matching_raw_device(
        objects,
        adapter_path,
        alias=alias,
        target_addr_be=target_addr_be,
        device_type=device_type,
        require_paired=False,
    )

    # Optionally discover if device is not yet known to BlueZ
    if dev_path is None and scan_timeout > 0 and not dry_run:
        backend.start_discovery(adapter_path)
        try:
            deadline = time.monotonic() + scan_timeout
            while time.monotonic() < deadline:
                objects = backend.get_managed_objects()
                dev_path, dev_props, refusal = _find_matching_raw_device(
                    objects,
                    adapter_path,
                    alias=alias,
                    target_addr_be=target_addr_be,
                    device_type=device_type,
                    require_paired=False,
                )
                if dev_path is not None:
                    break
                time.sleep(min(poll_interval, max(0.01, deadline - time.monotonic())))
        finally:
            backend.stop_discovery(adapter_path)

    if refusal == "audio-excluded" and dev_props is not None:
        return 2, {
            "result": "REFUSED",
            "reason": "refusing audio peripheral (A2DP/HFP/SCO excluded by #19 policy)",
            "controller": status,
            "device": _redact_device_record(dev_props),
        }

    if dev_path is None or dev_props is None:
        return 1, {
            "result": "FAIL",
            "reason": "no matching non-audio peripheral found",
            "controller": status,
        }

    if is_audio_device(dev_props):
        return 2, {
            "result": "REFUSED",
            "reason": "refusing audio peripheral (A2DP/HFP/SCO excluded by #19 policy)",
            "controller": status,
            "device": _redact_device_record(dev_props),
        }

    pre_rec = _redact_device_record(dev_props)
    if dry_run:
        return 0, {
            "result": "DRY_RUN",
            "reason": "pre-flight checks passed; non-audio peripheral eligible for pairing",
            "capability": capability,
            "method": "dbus-only" if dbus_only else "bluetoothctl-agent1",
            "controller": status,
            "device": pre_rec,
        }

    raw_dev_addr = str(dev_props.get("Address") or "").strip().upper()
    if dbus_only:
        if not pre_rec["paired"]:
            backend.pair_device_dbus(dev_path)
        backend.set_trusted_dbus(dev_path, True)
        if not pre_rec["connected"]:
            backend.connect_device_dbus(dev_path)
        notes = "dbus Device1 pair/trust/connect completed"
    else:
        if not raw_dev_addr or not BDADDR_RE.match(raw_dev_addr):
            return 1, {
                "result": "FAIL",
                "reason": "selected device has no valid BlueZ Device1.Address",
                "controller": status,
                "device": pre_rec,
            }
        runner = agent_runner or BluetoothctlAgentRunner()
        ok, notes = runner.pair_trust_connect(
            raw_dev_addr,
            capability=capability,
            pin=pin,
            timeout=connect_timeout,
        )
        if not ok:
            return 1, {
                "result": "FAIL",
                "reason": redact_text(notes, extra_secrets=[raw_dev_addr, pin or ""]),
                "controller": status,
                "device": pre_rec,
            }

    # Re-read D-Bus state to verify post-pairing invariants and re-check SDP UUIDs
    post_objects = backend.get_managed_objects()
    post_props = (post_objects.get(dev_path) or {}).get(BLUEZ_DEVICE_IFACE)
    if post_props is None:
        return 1, {
            "result": "FAIL",
            "reason": "peripheral disappeared from BlueZ after pairing",
            "controller": status,
        }

    post_rec = _redact_device_record(post_props)
    if post_rec["is_audio"]:
        backend.disconnect_device_dbus(dev_path)
        return 2, {
            "result": "REFUSED",
            "reason": (
                "post-pairing SDP revealed audio profiles; disconnected per #19 non-audio policy"
            ),
            "controller": status,
            "device": post_rec,
        }

    passed = post_rec["paired"] and post_rec["trusted"] and post_rec["connected"]
    return (0 if passed else 1), {
        "result": "PASS" if passed else "FAIL",
        "reason": redact_text(notes),
        "controller": inspect_controller_status(
            backend, adapter_name=adapter_name, bdaddr_file=bdaddr_file
        ),
        "device": post_rec,
    }


def verify_reconnect(
    backend: BluezBackend,
    adapter_name: str = DEFAULT_ADAPTER,
    bdaddr_file: str = DEFAULT_BDADDR_FILE,
    alias: Optional[str] = None,
    device_type: str = "any-non-audio",
    wait_seconds: float = 30.0,
    poll_interval: float = 2.0,
    trigger_connect: bool = False,
    allow_default_bdaddr: bool = False,
) -> Tuple[int, Dict[str, Any]]:
    """Verify post-reboot controller readiness and non-audio peripheral auto-reconnect."""
    start = time.monotonic()
    deadline = start + max(0.0, wait_seconds)
    connect_triggered = False

    last_status: Dict[str, Any] = {}
    matched_rec: Optional[Dict[str, Any]] = None
    invariants: Dict[str, bool] = {}

    while True:
        objects = backend.get_managed_objects()
        adapter_path, _ = _select_adapter(objects, adapter_name)
        status = _inspect_objects_status(
            objects, adapter_name=adapter_name, bdaddr_file=bdaddr_file
        )
        last_status = status

        dev_path: Optional[str] = None
        dev_props: Optional[Dict[str, Any]] = None
        refusal: Optional[str] = None
        if adapter_path is not None:
            dev_path, dev_props, refusal = _find_matching_raw_device(
                objects,
                adapter_path,
                alias=alias,
                device_type=device_type,
                require_paired=True,
            )

        if refusal == "audio-excluded" and dev_props is not None:
            elapsed = round(time.monotonic() - start, 2)
            return 2, {
                "result": "REFUSED",
                "reason": "matched paired device is an audio peripheral (excluded by #19 policy)",
                "elapsed_s": elapsed,
                "controller": status,
                "device": _redact_device_record(dev_props),
                "invariants": {"non_audio_only": False},
            }

        matched_rec = _redact_device_record(dev_props) if dev_props is not None else None
        bdaddr_ok = allow_default_bdaddr or (
            not status["bdaddr_is_default"] and status["matches_target"] is not False
        )
        invariants = {
            "adapter_present": bool(status["adapter_present"]),
            "powered": bool(status["powered"]),
            "bdaddr_stable": bool(bdaddr_ok),
            "paired_persisted": bool(matched_rec and matched_rec["paired"]),
            "trusted_persisted": bool(matched_rec and matched_rec["trusted"]),
            "reconnected": bool(matched_rec and matched_rec["connected"]),
            "non_audio_only": bool(matched_rec and not matched_rec["is_audio"]),
        }

        if all(invariants.values()):
            elapsed = round(time.monotonic() - start, 2)
            return 0, {
                "result": "PASS",
                "reason": "paired non-audio peripheral reconnected cleanly",
                "elapsed_s": elapsed,
                "connect_triggered": connect_triggered,
                "controller": status,
                "device": matched_rec,
                "invariants": invariants,
            }

        now = time.monotonic()
        if (
            trigger_connect
            and not connect_triggered
            and dev_path is not None
            and matched_rec is not None
            and matched_rec["paired"]
            and matched_rec["trusted"]
            and not matched_rec["connected"]
            and not matched_rec["is_audio"]
            and (wait_seconds <= 0 or (now - start) >= wait_seconds * 0.5)
        ):
            connect_triggered = True
            try:
                backend.connect_device_dbus(dev_path)
            except RuntimeError:
                pass
            continue

        rem = deadline - now
        if rem <= 0:
            break
        time.sleep(min(poll_interval, rem))

    elapsed = round(time.monotonic() - start, 2)
    failed = [k for k, ok in invariants.items() if not ok]
    return 1, {
        "result": "FAIL",
        "reason": f"failed invariants: {', '.join(failed)}",
        "elapsed_s": elapsed,
        "connect_triggered": connect_triggered,
        "controller": last_status,
        "device": matched_rec,
        "invariants": invariants,
    }


def format_status_text(status: Dict[str, Any]) -> str:
    def _yn(val: Optional[bool]) -> str:
        if val is None:
            return "unknown"
        return "yes" if val else "no"

    lines = [
        f"adapter_present={_yn(status['adapter_present'])}",
        f"adapter={status['adapter']}",
        f"powered={_yn(status['powered'])}",
        f"address_type={status['address_type']}",
        f"bdaddr_class={status['bdaddr_class']}",
        f"bdaddr_is_default={_yn(status['bdaddr_is_default'])}",
        f"bdaddr_file_state={status['bdaddr_file_state']}",
        f"matches_target={_yn(status['matches_target'])}",
        f"paired_count={status['paired_count']}",
        f"connected_count={status['connected_count']}",
        f"audio_devices_present={_yn(status['audio_devices_present'])}",
    ]
    for idx, dev in enumerate(status["paired_devices"], start=1):
        profs = ",".join(dev["profiles"]) if dev["profiles"] else "none"
        lines.append(
            f"paired_device[{idx}]: alias={dev['alias']} type={dev['device_type']} "
            f"trusted={_yn(dev['trusted'])} connected={_yn(dev['connected'])} "
            f"audio={_yn(dev['is_audio'])} profiles={profs}"
        )
    return redact_text("\n".join(lines)) + "\n"


def format_reconnect_summary(report: Dict[str, Any]) -> str:
    """Format a concise, strictly redacted summary suitable for logs or evidence."""
    def _yn(val: Optional[bool]) -> str:
        if val is None:
            return "unknown"
        return "yes" if val else "no"

    ctrl = report.get("controller") or {}
    dev = report.get("device")
    invs = report.get("invariants") or {}
    lines = [
        f"result={report.get('result', 'FAIL')}",
        f"reason={report.get('reason', '')}",
        f"elapsed_s={report.get('elapsed_s', 0)}",
        f"adapter={ctrl.get('adapter', 'none')}",
        f"adapter_present={_yn(ctrl.get('adapter_present'))}",
        f"powered={_yn(ctrl.get('powered'))}",
        f"bdaddr_class={ctrl.get('bdaddr_class', 'unknown')}",
        f"matches_target={_yn(ctrl.get('matches_target'))}",
    ]
    if dev:
        profs = ",".join(dev.get("profiles") or ()) or "none"
        lines.extend([
            f"device_alias={dev.get('alias', '<unnamed>')}",
            f"device_type={dev.get('device_type', 'unknown')}",
            f"paired={_yn(dev.get('paired'))}",
            f"trusted={_yn(dev.get('trusted'))}",
            f"connected={_yn(dev.get('connected'))}",
            f"audio_profiles={'present' if dev.get('is_audio') else 'none'}",
            f"non_audio_profiles={profs}",
        ])
    else:
        lines.append("device=none")
    inv_str = " ".join(f"{k}={_yn(v)}" for k, v in invs.items())
    if inv_str:
        lines.append(f"invariants: {inv_str}")
    return redact_text("\n".join(lines)) + "\n"


def write_redacted_summary(path: str, content: str) -> None:
    safe = redact_text(content)
    parent = os.path.dirname(os.path.abspath(path))
    if parent:
        os.makedirs(parent, exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(safe)


def build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog=PROG,
        description=(
            "Read-only BlueZ controller check, non-audio peripheral pairing, "
            "and post-reboot reconnect verification for beyond2lte (#19 Phase 3)."
        ),
    )
    p.add_argument(
        "--adapter",
        default=os.environ.get("BT_ADAPTER", DEFAULT_ADAPTER),
        help=f"BlueZ adapter name (default: {DEFAULT_ADAPTER}).",
    )
    p.add_argument(
        "--bdaddr-file",
        default=os.environ.get("BT_BDADDR_FILE", DEFAULT_BDADDR_FILE),
        help=f"Device-private target BD_ADDR file (default: {DEFAULT_BDADDR_FILE}).",
    )
    p.add_argument(
        "--json",
        action="store_true",
        help="Emit redacted JSON output.",
    )

    sub = p.add_subparsers(dest="command")

    p_status = sub.add_parser(
        "status",
        help="Strictly read-only BlueZ controller & paired/connected devices check.",
    )
    p_status.add_argument(
        "--require-ready",
        action="store_true",
        help="Exit 1 unless adapter is present, powered, non-default, and matches target.",
    )

    p_pair = sub.add_parser(
        "pair",
        help="Pair, trust, and connect a non-audio peripheral (keyboard/mouse/HID).",
    )
    p_pair.add_argument(
        "--alias",
        default=None,
        help="Match peripheral by BlueZ Device1.Alias or Name (preferred; avoids MAC on CLI).",
    )
    p_pair.add_argument(
        "--target-file",
        default=None,
        help="Optional device-private 0600 file containing target peripheral BD_ADDR.",
    )
    p_pair.add_argument(
        "--device-type",
        default="hid",
        choices=("hid", "keyboard", "mouse", "any-non-audio"),
        help="Allowed non-audio peripheral category (default: hid).",
    )
    p_pair.add_argument(
        "--capability",
        default="KeyboardDisplay",
        choices=VALID_CAPABILITIES,
        help="BlueZ Agent1 capability (default: KeyboardDisplay).",
    )
    p_pair.add_argument(
        "--pin",
        default=None,
        help="Optional PIN/passkey for keyboard pairing (never logged).",
    )
    p_pair.add_argument(
        "--scan-timeout",
        type=float,
        default=15.0,
        help="Seconds to run discovery if target is not cached (0 disables scan).",
    )
    p_pair.add_argument(
        "--connect-timeout",
        type=float,
        default=30.0,
        help="Seconds to wait for pair/trust/connect completion.",
    )
    p_pair.add_argument(
        "--dbus-only",
        action="store_true",
        help="Use direct BlueZ D-Bus Device1.Pair/Trusted/Connect instead of bluetoothctl Agent1.",
    )
    p_pair.add_argument(
        "--dry-run",
        action="store_true",
        help="Run pre-flight checks and policy validation without mutating BlueZ.",
    )
    p_pair.add_argument(
        "--allow-default-bdaddr",
        action="store_true",
        help="Allow running even if controller still has a default BD_ADDR (not recommended).",
    )

    p_rec = sub.add_parser(
        "verify-reconnect",
        help="Verify post-reboot persistence and auto-reconnect of a paired non-audio peripheral.",
    )
    p_rec.add_argument(
        "--alias",
        default=None,
        help="Optional Device1.Alias / Name filter for the paired peripheral.",
    )
    p_rec.add_argument(
        "--device-type",
        default="any-non-audio",
        choices=("any-non-audio", "hid", "keyboard", "mouse"),
        help="Non-audio peripheral category filter (default: any-non-audio).",
    )
    p_rec.add_argument(
        "--wait",
        type=float,
        default=30.0,
        help="Seconds to wait passively for automatic reconnect after reboot (default: 30).",
    )
    p_rec.add_argument(
        "--poll-interval",
        type=float,
        default=2.0,
        help="Polling interval in seconds (default: 2.0).",
    )
    p_rec.add_argument(
        "--trigger-connect",
        action="store_true",
        help="Opt-in: issue one Device1.Connect if still disconnected halfway through --wait.",
    )
    p_rec.add_argument(
        "--summary-file",
        default=None,
        help="Write concise redacted summary to this file.",
    )
    p_rec.add_argument(
        "--allow-default-bdaddr",
        action="store_true",
        help="Do not fail on default controller BD_ADDR.",
    )

    return p


def main(
    argv: Optional[List[str]] = None,
    backend_factory: Optional[Callable[[], BluezBackend]] = None,
    agent_runner_factory: Optional[Callable[[], BluetoothctlAgentRunner]] = None,
) -> int:
    args = build_arg_parser().parse_args(argv)
    cmd = args.command or "status"
    backend = backend_factory() if backend_factory is not None else BusctlBluezBackend()

    try:
        if cmd == "status":
            status = inspect_controller_status(
                backend, adapter_name=args.adapter, bdaddr_file=args.bdaddr_file
            )
            if args.json:
                print(redact_text(json.dumps(status, indent=2, sort_keys=True)))
            else:
                sys.stdout.write(format_status_text(status))
            if getattr(args, "require_ready", False):
                ready = (
                    status["adapter_present"]
                    and status["powered"]
                    and not status["bdaddr_is_default"]
                    and status["matches_target"] is not False
                )
                return 0 if ready else 1
            return 0 if status["adapter_present"] else 1

        if cmd == "pair":
            runner = agent_runner_factory() if agent_runner_factory is not None else None
            rc, report = run_pair_flow(
                backend,
                agent_runner=runner,
                adapter_name=args.adapter,
                bdaddr_file=args.bdaddr_file,
                alias=args.alias,
                target_file=args.target_file,
                device_type=args.device_type,
                capability=args.capability,
                pin=args.pin,
                scan_timeout=args.scan_timeout,
                connect_timeout=args.connect_timeout,
                dbus_only=args.dbus_only,
                dry_run=args.dry_run,
                allow_default_bdaddr=args.allow_default_bdaddr,
            )
            if args.json:
                print(redact_text(json.dumps(report, indent=2, sort_keys=True)))
            else:
                sys.stdout.write(format_reconnect_summary(report))
            return rc

        if cmd == "verify-reconnect":
            rc, report = verify_reconnect(
                backend,
                adapter_name=args.adapter,
                bdaddr_file=args.bdaddr_file,
                alias=args.alias,
                device_type=args.device_type,
                wait_seconds=args.wait,
                poll_interval=args.poll_interval,
                trigger_connect=args.trigger_connect,
                allow_default_bdaddr=args.allow_default_bdaddr,
            )
            summary_text = format_reconnect_summary(report)
            if args.summary_file:
                write_redacted_summary(args.summary_file, summary_text)
            if args.json:
                print(redact_text(json.dumps(report, indent=2, sort_keys=True)))
            else:
                sys.stdout.write(summary_text)
            return rc

        err(f"unknown command: {cmd}")
        return 2
    except Exception as exc:
        err(str(exc))
        return 1


if __name__ == "__main__":
    sys.exit(main())
