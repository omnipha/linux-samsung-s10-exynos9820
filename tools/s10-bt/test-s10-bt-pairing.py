#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Offline unit tests for tools/s10-bt/s10-bt-pairing.py (no root, no hardware)."""

import importlib.util
import io
import json
import os
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout

SCRIPT_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "s10-bt-pairing.py")
spec = importlib.util.spec_from_file_location("s10_bt_pairing", SCRIPT_PATH)
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)


def _synth_addr(*octets: int) -> str:
    """Build a synthetic test BD_ADDR string from 6 integer octets."""
    assert len(octets) == 6
    return ":".join(f"{b:02X}" for b in octets)


def _synth_dev_path(adapter: str, addr: str) -> str:
    return f"/org/bluez/{adapter}/dev_{addr.replace(':', '_')}"


def _wrap_busctl_variant(val):
    if isinstance(val, bool):
        return {"type": "b", "data": val}
    if isinstance(val, int):
        return {"type": "u", "data": val}
    if isinstance(val, str):
        return {"type": "s", "data": val}
    if isinstance(val, list):
        return {"type": "as", "data": list(val)}
    return {"type": "v", "data": val}


def _to_busctl_json(objects: dict) -> str:
    wrapped = {}
    for path, ifaces in objects.items():
        wrapped[path] = {}
        for iface, props in ifaces.items():
            wrapped[path][iface] = {k: _wrap_busctl_variant(v) for k, v in props.items()}
    return json.dumps({"type": "a{oa{sa{sv}}}", "data": [wrapped]})


class FakeBluezBackend(mod.BluezBackend):
    """In-memory mock of BlueZ D-Bus ObjectManager + Adapter1/Device1 calls."""

    def __init__(self, snapshots=None):
        # snapshots may be a single dict or a list of dicts popped on successive reads
        if isinstance(snapshots, list):
            self._snapshots = list(snapshots)
            self.objects = self._snapshots[0]
        else:
            self._snapshots = []
            self.objects = snapshots if snapshots is not None else {}
        self.calls = []
        self.on_start_discovery = None
        self.on_connect = None

    def get_managed_objects(self):
        self.calls.append(("get_managed_objects",))
        if self._snapshots:
            cur = self._snapshots[0]
            if len(self._snapshots) > 1:
                self._snapshots.pop(0)
            self.objects = cur
        return mod.parse_managed_objects(self.objects)

    def start_discovery(self, adapter_path: str) -> None:
        self.calls.append(("start_discovery", adapter_path))
        if self.on_start_discovery is not None:
            self.on_start_discovery(self, adapter_path)

    def stop_discovery(self, adapter_path: str) -> None:
        self.calls.append(("stop_discovery", adapter_path))

    def pair_device_dbus(self, device_path: str) -> None:
        self.calls.append(("pair_device_dbus", device_path))
        self.objects[device_path][mod.BLUEZ_DEVICE_IFACE]["Paired"] = True
        self.objects[device_path][mod.BLUEZ_DEVICE_IFACE]["Bonded"] = True

    def set_trusted_dbus(self, device_path: str, trusted: bool) -> None:
        self.calls.append(("set_trusted_dbus", device_path, trusted))
        self.objects[device_path][mod.BLUEZ_DEVICE_IFACE]["Trusted"] = trusted

    def connect_device_dbus(self, device_path: str) -> None:
        self.calls.append(("connect_device_dbus", device_path))
        if self.on_connect is not None:
            self.on_connect(self, device_path)
        else:
            self.objects[device_path][mod.BLUEZ_DEVICE_IFACE]["Connected"] = True

    def disconnect_device_dbus(self, device_path: str) -> None:
        self.calls.append(("disconnect_device_dbus", device_path))
        if device_path in self.objects:
            self.objects[device_path][mod.BLUEZ_DEVICE_IFACE]["Connected"] = False


class FakeAgentRunner:
    """In-memory mock of BluetoothctlAgentRunner."""

    def __init__(self, backend: FakeBluezBackend, dev_path: str, post_uuids=None, ok: bool = True):
        self.backend = backend
        self.dev_path = dev_path
        self.post_uuids = post_uuids
        self.ok = ok
        self.calls = []

    def pair_trust_connect(self, address: str, capability: str = "KeyboardDisplay", pin=None, timeout: float = 30.0):
        self.calls.append({
            "address": address,
            "capability": capability,
            "pin": pin,
            "timeout": timeout,
        })
        if not self.ok:
            return False, f"Failed to pair {address} with pin {pin}"
        props = self.backend.objects[self.dev_path][mod.BLUEZ_DEVICE_IFACE]
        props["Paired"] = True
        props["Bonded"] = True
        props["Trusted"] = True
        props["Connected"] = True
        if self.post_uuids is not None:
            props["UUIDs"] = list(self.post_uuids)
        return True, f"Device {address} paired, trusted, and connected"


class TestS10BtPairing(unittest.TestCase):
    # Synthetic locally-administered IEEE test addresses (never real unit addresses)
    CTRL_ADDR = _synth_addr(0x02, 0x11, 0x22, 0x33, 0x44, 0x55)
    CTRL_OTHER_ADDR = _synth_addr(0x02, 0x66, 0x77, 0x88, 0x99, 0xAA)
    BCM4375_DEF_ADDR = _synth_addr(0x43, 0x75, 0xB1, 0x00, 0x1F, 0xAC)
    KB_ADDR = _synth_addr(0x02, 0xAA, 0xBB, 0xCC, 0xDD, 0x01)
    MOUSE_ADDR = _synth_addr(0x02, 0xAA, 0xBB, 0xCC, 0xDD, 0x02)
    HEADSET_ADDR = _synth_addr(0x02, 0xAA, 0xBB, 0xCC, 0xDD, 0x03)

    HID_UUID = "00001124-0000-1000-8000-00805f9b34fb"
    HOGP_UUID = "00001812-0000-1000-8000-00805f9b34fb"
    DIS_UUID = "0000180a-0000-1000-8000-00805f9b34fb"
    A2DP_SINK_UUID = "0000110b-0000-1000-8000-00805f9b34fb"
    HFP_UUID = "0000111e-0000-1000-8000-00805f9b34fb"
    LE_AUDIO_UUID = "0000184e-0000-1000-8000-00805f9b34fb"

    def _adapter_obj(self, addr=None, powered=True):
        return {
            "/org/bluez/hci0": {
                mod.BLUEZ_ADAPTER_IFACE: {
                    "Address": addr or self.CTRL_ADDR,
                    "AddressType": "public",
                    "Name": "beyond2lte",
                    "Alias": "beyond2lte",
                    "Powered": powered,
                    "Discoverable": False,
                    "Pairable": True,
                    "Discovering": False,
                }
            }
        }

    def _keyboard_entry(self, paired=False, trusted=False, connected=False, alias="BT Travel Keyboard"):
        path = _synth_dev_path("hci0", self.KB_ADDR)
        return path, {
            mod.BLUEZ_DEVICE_IFACE: {
                "Adapter": "/org/bluez/hci0",
                "Address": self.KB_ADDR,
                "AddressType": "public",
                "Name": alias,
                "Alias": alias,
                "Icon": "input-keyboard",
                "Class": 0x002540,
                "Paired": paired,
                "Bonded": paired,
                "Trusted": trusted,
                "Connected": connected,
                "UUIDs": [self.HID_UUID],
            }
        }

    def _mouse_entry(self, paired=False, trusted=False, connected=False, alias="BLE Pocket Mouse"):
        path = _synth_dev_path("hci0", self.MOUSE_ADDR)
        return path, {
            mod.BLUEZ_DEVICE_IFACE: {
                "Adapter": "/org/bluez/hci0",
                "Address": self.MOUSE_ADDR,
                "AddressType": "random",
                "Name": alias,
                "Alias": alias,
                "Appearance": 0x03C2,
                "Paired": paired,
                "Bonded": paired,
                "Trusted": trusted,
                "Connected": connected,
                "UUIDs": [self.HOGP_UUID, self.DIS_UUID],
            }
        }

    def _headset_entry(self, paired=False, trusted=False, connected=False, alias="Studio Headset"):
        path = _synth_dev_path("hci0", self.HEADSET_ADDR)
        return path, {
            mod.BLUEZ_DEVICE_IFACE: {
                "Adapter": "/org/bluez/hci0",
                "Address": self.HEADSET_ADDR,
                "AddressType": "public",
                "Name": alias,
                "Alias": alias,
                "Icon": "audio-headset",
                "Class": 0x240404,
                "Paired": paired,
                "Bonded": paired,
                "Trusted": trusted,
                "Connected": connected,
                "UUIDs": [self.A2DP_SINK_UUID, self.HFP_UUID],
            }
        }

    def _write_bdaddr_file(self, tmpdir: str, addr: str) -> str:
        p = os.path.join(tmpdir, "beyond2lte-bdaddr")
        with open(p, "w", encoding="ascii") as f:
            f.write(addr + "\n")
        return p

    def _assert_no_secrets(self, text: str, extra=()):
        upper = text.upper()
        for addr in (self.CTRL_ADDR, self.CTRL_OTHER_ADDR, self.KB_ADDR, self.MOUSE_ADDR, self.HEADSET_ADDR):
            self.assertNotIn(addr.upper(), upper)
            self.assertNotIn(addr.replace(":", "-").upper(), upper)
            self.assertNotIn(addr.replace(":", "_").upper(), upper)
        for item in extra:
            self.assertNotIn(str(item).upper(), upper)

    def test_parse_busctl_json_variant_format(self):
        objects = self._adapter_obj()
        kb_path, kb_ifaces = self._keyboard_entry(paired=True, trusted=True, connected=True)
        objects[kb_path] = kb_ifaces

        raw_json = _to_busctl_json(objects)
        parsed = mod.parse_managed_objects(raw_json)
        self.assertIn("/org/bluez/hci0", parsed)
        self.assertTrue(parsed["/org/bluez/hci0"][mod.BLUEZ_ADAPTER_IFACE]["Powered"])
        self.assertEqual(
            parsed[kb_path][mod.BLUEZ_DEVICE_IFACE]["Alias"],
            "BT Travel Keyboard",
        )
        self.assertEqual(
            parsed[kb_path][mod.BLUEZ_DEVICE_IFACE]["UUIDs"],
            [self.HID_UUID],
        )

    def test_status_read_only_and_strict_redaction(self):
        """Read-only status must never mutate BlueZ and must scrub even MAC-fallback aliases."""
        with tempfile.TemporaryDirectory() as tmp:
            bdfile = self._write_bdaddr_file(tmp, self.CTRL_ADDR)
            objects = self._adapter_obj(addr=self.CTRL_ADDR, powered=True)
            # Simulate a device whose BlueZ Alias fell back to its dash-separated MAC
            kb_path, kb_ifaces = self._keyboard_entry(
                paired=True,
                trusted=True,
                connected=True,
                alias=self.KB_ADDR.replace(":", "-"),
            )
            objects[kb_path] = kb_ifaces
            backend = FakeBluezBackend(objects)

            out_txt, err_txt = io.StringIO(), io.StringIO()
            with redirect_stdout(out_txt), redirect_stderr(err_txt):
                rc_txt = mod.main(
                    ["--bdaddr-file", bdfile, "status", "--require-ready"],
                    backend_factory=lambda: backend,
                )

            out_json, err_json = io.StringIO(), io.StringIO()
            with redirect_stdout(out_json), redirect_stderr(err_json):
                rc_json = mod.main(
                    ["--bdaddr-file", bdfile, "--json", "status"],
                    backend_factory=lambda: backend,
                )

        self.assertEqual(rc_txt, 0)
        self.assertEqual(rc_json, 0)
        # Strictly read-only: only get_managed_objects calls
        self.assertTrue(all(c[0] == "get_managed_objects" for c in backend.calls))

        combined = out_txt.getvalue() + err_txt.getvalue() + out_json.getvalue() + err_json.getvalue()
        self._assert_no_secrets(combined)
        self.assertIn("adapter_present=yes", out_txt.getvalue())
        self.assertIn("powered=yes", out_txt.getvalue())
        self.assertIn("bdaddr_class=valid-unicast-local", out_txt.getvalue())
        self.assertIn("matches_target=yes", out_txt.getvalue())
        self.assertIn("paired_count=1", out_txt.getvalue())
        self.assertIn("connected_count=1", out_txt.getvalue())
        self.assertIn("<redacted-addr>", out_txt.getvalue())

        data = json.loads(out_json.getvalue())
        self.assertTrue(data["adapter_present"])
        self.assertTrue(data["powered"])
        self.assertTrue(data["matches_target"])
        self.assertEqual(len(data["paired_devices"]), 1)
        self.assertEqual(len(data["connected_devices"]), 1)
        self.assertEqual(data["paired_devices"][0]["device_type"], "keyboard")
        self.assertEqual(data["paired_devices"][0]["alias"], "<redacted-addr>")

    def test_status_missing_adapter_and_default_bdaddr(self):
        with tempfile.TemporaryDirectory() as tmp:
            bdfile = self._write_bdaddr_file(tmp, self.CTRL_ADDR)

            empty_backend = FakeBluezBackend({})
            out1 = io.StringIO()
            with redirect_stdout(out1):
                rc1 = mod.main(
                    ["--bdaddr-file", bdfile, "status"],
                    backend_factory=lambda: empty_backend,
                )
            self.assertEqual(rc1, 1)
            self.assertIn("adapter_present=no", out1.getvalue())

            def_backend = FakeBluezBackend(self._adapter_obj(addr=self.BCM4375_DEF_ADDR, powered=True))
            out2 = io.StringIO()
            with redirect_stdout(out2):
                rc2 = mod.main(
                    ["--bdaddr-file", bdfile, "status", "--require-ready"],
                    backend_factory=lambda: def_backend,
                )
            self.assertEqual(rc2, 1)
            self.assertIn("bdaddr_class=bcm4375b1-default", out2.getvalue())
            self.assertIn("bdaddr_is_default=yes", out2.getvalue())
            self.assertIn("matches_target=no", out2.getvalue())

    def test_audio_device_detection_and_refusal(self):
        """Audio peripherals (A2DP/HFP/LE Audio/audio icon/CoD) must always be refused."""
        self.assertTrue(mod.is_audio_device({"UUIDs": [self.A2DP_SINK_UUID]}))
        self.assertTrue(mod.is_audio_device({"UUIDs": [self.HFP_UUID]}))
        self.assertTrue(mod.is_audio_device({"UUIDs": [self.LE_AUDIO_UUID]}))
        self.assertTrue(mod.is_audio_device({"Icon": "audio-headphones"}))
        self.assertTrue(mod.is_audio_device({"Class": 0x240404}))
        self.assertFalse(mod.is_audio_device({"Icon": "input-keyboard", "UUIDs": [self.HID_UUID]}))

        with tempfile.TemporaryDirectory() as tmp:
            bdfile = self._write_bdaddr_file(tmp, self.CTRL_ADDR)
            objects = self._adapter_obj()
            hs_path, hs_ifaces = self._headset_entry()
            objects[hs_path] = hs_ifaces
            backend = FakeBluezBackend(objects)
            runner = FakeAgentRunner(backend, hs_path)

            out = io.StringIO()
            with redirect_stdout(out):
                rc = mod.main(
                    [
                        "--bdaddr-file", bdfile,
                        "pair",
                        "--alias", "Studio Headset",
                        "--device-type", "any-non-audio",
                        "--scan-timeout", "0",
                    ],
                    backend_factory=lambda: backend,
                    agent_runner_factory=lambda: runner,
                )

        self.assertEqual(rc, 2)
        self.assertEqual(runner.calls, [])
        self.assertIn("result=REFUSED", out.getvalue())
        self.assertIn("audio", out.getvalue().lower())
        self._assert_no_secrets(out.getvalue())

    def test_pair_keyboard_via_agent_runner_and_pin_redaction(self):
        with tempfile.TemporaryDirectory() as tmp:
            bdfile = self._write_bdaddr_file(tmp, self.CTRL_ADDR)
            objects = self._adapter_obj()
            kb_path, kb_ifaces = self._keyboard_entry(paired=False, trusted=False, connected=False)
            objects[kb_path] = kb_ifaces
            backend = FakeBluezBackend(objects)
            runner = FakeAgentRunner(backend, kb_path)
            secret_pin = "849201"

            out, err_buf = io.StringIO(), io.StringIO()
            with redirect_stdout(out), redirect_stderr(err_buf):
                rc = mod.main(
                    [
                        "--bdaddr-file", bdfile,
                        "pair",
                        "--alias", "BT Travel Keyboard",
                        "--device-type", "keyboard",
                        "--capability", "KeyboardOnly",
                        "--pin", secret_pin,
                        "--scan-timeout", "0",
                    ],
                    backend_factory=lambda: backend,
                    agent_runner_factory=lambda: runner,
                )

        self.assertEqual(rc, 0)
        self.assertEqual(len(runner.calls), 1)
        self.assertEqual(runner.calls[0]["capability"], "KeyboardOnly")
        self.assertEqual(runner.calls[0]["pin"], secret_pin)
        combined = out.getvalue() + err_buf.getvalue()
        self.assertIn("result=PASS", combined)
        self.assertIn("device_alias=BT Travel Keyboard", combined)
        self.assertIn("device_type=keyboard", combined)
        self.assertIn("paired=yes", combined)
        self.assertIn("trusted=yes", combined)
        self.assertIn("connected=yes", combined)
        self.assertIn("audio_profiles=none", combined)
        self._assert_no_secrets(combined, extra=[secret_pin])

    def test_pair_refuses_default_controller_bdaddr(self):
        with tempfile.TemporaryDirectory() as tmp:
            bdfile = self._write_bdaddr_file(tmp, self.CTRL_ADDR)
            objects = self._adapter_obj(addr=self.BCM4375_DEF_ADDR)
            kb_path, kb_ifaces = self._keyboard_entry()
            objects[kb_path] = kb_ifaces
            backend = FakeBluezBackend(objects)
            runner = FakeAgentRunner(backend, kb_path)

            out = io.StringIO()
            with redirect_stdout(out):
                rc = mod.main(
                    [
                        "--bdaddr-file", bdfile,
                        "pair",
                        "--alias", "BT Travel Keyboard",
                        "--scan-timeout", "0",
                    ],
                    backend_factory=lambda: backend,
                    agent_runner_factory=lambda: runner,
                )

        self.assertEqual(rc, 1)
        self.assertEqual(runner.calls, [])
        self.assertIn("bcm4375b1-default", out.getvalue())

    def test_pair_discovery_and_dbus_only_ble_mouse(self):
        with tempfile.TemporaryDirectory() as tmp:
            bdfile = self._write_bdaddr_file(tmp, self.CTRL_ADDR)
            objects = self._adapter_obj()
            mouse_path, mouse_ifaces = self._mouse_entry(paired=False, trusted=False, connected=False)
            backend = FakeBluezBackend(objects)

            def inject_mouse_on_scan(bk, _adapter_path):
                bk.objects[mouse_path] = mouse_ifaces

            backend.on_start_discovery = inject_mouse_on_scan

            out = io.StringIO()
            with redirect_stdout(out):
                rc = mod.main(
                    [
                        "--bdaddr-file", bdfile,
                        "pair",
                        "--device-type", "mouse",
                        "--dbus-only",
                        "--scan-timeout", "1.0",
                    ],
                    backend_factory=lambda: backend,
                )

        self.assertEqual(rc, 0)
        call_names = [c[0] for c in backend.calls]
        self.assertIn("start_discovery", call_names)
        self.assertIn("stop_discovery", call_names)
        self.assertIn("pair_device_dbus", call_names)
        self.assertIn("set_trusted_dbus", call_names)
        self.assertIn("connect_device_dbus", call_names)
        self.assertIn("result=PASS", out.getvalue())
        self.assertIn("device_type=mouse", out.getvalue())
        self.assertIn("non_audio_profiles=DIS,HOGP", out.getvalue())
        self._assert_no_secrets(out.getvalue())

    def test_pair_post_sdp_audio_discovery_disconnects(self):
        """If post-pairing SDP unexpectedly advertises A2DP, disconnect and refuse."""
        with tempfile.TemporaryDirectory() as tmp:
            bdfile = self._write_bdaddr_file(tmp, self.CTRL_ADDR)
            objects = self._adapter_obj()
            kb_path, kb_ifaces = self._keyboard_entry(alias="Combo Device")
            objects[kb_path] = kb_ifaces
            backend = FakeBluezBackend(objects)
            runner = FakeAgentRunner(
                backend,
                kb_path,
                post_uuids=[self.HID_UUID, self.A2DP_SINK_UUID],
            )

            out = io.StringIO()
            with redirect_stdout(out):
                rc = mod.main(
                    [
                        "--bdaddr-file", bdfile,
                        "pair",
                        "--alias", "Combo Device",
                        "--scan-timeout", "0",
                    ],
                    backend_factory=lambda: backend,
                    agent_runner_factory=lambda: runner,
                )

        self.assertEqual(rc, 2)
        self.assertIn(("disconnect_device_dbus", kb_path), backend.calls)
        self.assertIn("result=REFUSED", out.getvalue())
        self._assert_no_secrets(out.getvalue())

    def test_pair_dry_run_makes_no_mutations(self):
        with tempfile.TemporaryDirectory() as tmp:
            bdfile = self._write_bdaddr_file(tmp, self.CTRL_ADDR)
            objects = self._adapter_obj()
            kb_path, kb_ifaces = self._keyboard_entry()
            objects[kb_path] = kb_ifaces
            backend = FakeBluezBackend(objects)
            runner = FakeAgentRunner(backend, kb_path)

            out = io.StringIO()
            with redirect_stdout(out):
                rc = mod.main(
                    [
                        "--bdaddr-file", bdfile,
                        "pair",
                        "--alias", "BT Travel Keyboard",
                        "--dry-run",
                    ],
                    backend_factory=lambda: backend,
                    agent_runner_factory=lambda: runner,
                )

        self.assertEqual(rc, 0)
        self.assertEqual(runner.calls, [])
        self.assertTrue(all(c[0] == "get_managed_objects" for c in backend.calls))
        self.assertIn("result=DRY_RUN", out.getvalue())
        self._assert_no_secrets(out.getvalue())

    def test_verify_reconnect_passive_auto_reconnect_and_summary_file(self):
        """Post-reboot passive verify-reconnect succeeds once paired keyboard connects."""
        with tempfile.TemporaryDirectory() as tmp:
            bdfile = self._write_bdaddr_file(tmp, self.CTRL_ADDR)
            summary_path = os.path.join(tmp, "reconnect-summary.txt")

            snap_disconnected = self._adapter_obj()
            kb_path, kb_disc = self._keyboard_entry(paired=True, trusted=True, connected=False)
            snap_disconnected[kb_path] = kb_disc

            snap_connected = self._adapter_obj()
            _, kb_conn = self._keyboard_entry(paired=True, trusted=True, connected=True)
            snap_connected[kb_path] = kb_conn

            # Poll 1: disconnected; Poll 2: connected (1 D-Bus read per poll)
            backend = FakeBluezBackend([
                snap_disconnected,
                snap_connected,
            ])

            out = io.StringIO()
            with redirect_stdout(out):
                rc = mod.main(
                    [
                        "--bdaddr-file", bdfile,
                        "verify-reconnect",
                        "--alias", "BT Travel Keyboard",
                        "--wait", "1.0",
                        "--poll-interval", "0.01",
                        "--summary-file", summary_path,
                    ],
                    backend_factory=lambda: backend,
                )

            with open(summary_path, "r", encoding="utf-8") as f:
                summary_text = f.read()

        self.assertEqual(rc, 0)
        # Strictly passive (no connect_device_dbus call)
        self.assertTrue(all(c[0] == "get_managed_objects" for c in backend.calls))
        self.assertEqual(out.getvalue(), summary_text)
        self.assertIn("result=PASS", summary_text)
        self.assertIn("device_alias=BT Travel Keyboard", summary_text)
        self.assertIn("device_type=keyboard", summary_text)
        self.assertIn("connected=yes", summary_text)
        self.assertIn("audio_profiles=none", summary_text)
        self.assertIn("reconnected=yes", summary_text)
        self._assert_no_secrets(summary_text)

    def test_verify_reconnect_fails_when_disconnected_or_wrong_bdaddr(self):
        with tempfile.TemporaryDirectory() as tmp:
            bdfile = self._write_bdaddr_file(tmp, self.CTRL_ADDR)

            # Case 1: Paired keyboard stays disconnected past wait window
            snap = self._adapter_obj()
            kb_path, kb_disc = self._keyboard_entry(paired=True, trusted=True, connected=False)
            snap[kb_path] = kb_disc
            backend1 = FakeBluezBackend(snap)

            out1 = io.StringIO()
            with redirect_stdout(out1):
                rc1 = mod.main(
                    [
                        "--bdaddr-file", bdfile,
                        "verify-reconnect",
                        "--wait", "0.02",
                        "--poll-interval", "0.01",
                    ],
                    backend_factory=lambda: backend1,
                )
            self.assertEqual(rc1, 1)
            self.assertIn("result=FAIL", out1.getvalue())
            self.assertIn("reconnected", out1.getvalue())

            # Case 2: Controller reverted to Broadcom default BD_ADDR (key store mismatch)
            snap2 = self._adapter_obj(addr=self.BCM4375_DEF_ADDR)
            _, kb_conn = self._keyboard_entry(paired=True, trusted=True, connected=True)
            snap2[kb_path] = kb_conn
            backend2 = FakeBluezBackend(snap2)

            out2 = io.StringIO()
            with redirect_stdout(out2):
                rc2 = mod.main(
                    [
                        "--bdaddr-file", bdfile,
                        "verify-reconnect",
                        "--wait", "0.02",
                        "--poll-interval", "0.01",
                    ],
                    backend_factory=lambda: backend2,
                )
            self.assertEqual(rc2, 1)
            self.assertIn("bdaddr_stable", out2.getvalue())

    def test_verify_reconnect_opt_in_trigger_connect(self):
        with tempfile.TemporaryDirectory() as tmp:
            bdfile = self._write_bdaddr_file(tmp, self.CTRL_ADDR)
            snap = self._adapter_obj()
            mouse_path, mouse_disc = self._mouse_entry(paired=True, trusted=True, connected=False)
            snap[mouse_path] = mouse_disc
            backend = FakeBluezBackend(snap)

            out = io.StringIO()
            with redirect_stdout(out):
                rc = mod.main(
                    [
                        "--bdaddr-file", bdfile,
                        "verify-reconnect",
                        "--device-type", "mouse",
                        "--wait", "0.05",
                        "--poll-interval", "0.01",
                        "--trigger-connect",
                    ],
                    backend_factory=lambda: backend,
                )

        self.assertEqual(rc, 0)
        self.assertIn(("connect_device_dbus", mouse_path), backend.calls)
        self.assertIn("result=PASS", out.getvalue())
        self.assertIn("device_type=mouse", out.getvalue())
        self._assert_no_secrets(out.getvalue())

    def test_verify_reconnect_refuses_audio_device(self):
        with tempfile.TemporaryDirectory() as tmp:
            bdfile = self._write_bdaddr_file(tmp, self.CTRL_ADDR)
            snap = self._adapter_obj()
            hs_path, hs_conn = self._headset_entry(paired=True, trusted=True, connected=True)
            snap[hs_path] = hs_conn
            backend = FakeBluezBackend(snap)

            out = io.StringIO()
            with redirect_stdout(out):
                rc = mod.main(
                    [
                        "--bdaddr-file", bdfile,
                        "verify-reconnect",
                        "--alias", "Studio Headset",
                        "--wait", "0.02",
                    ],
                    backend_factory=lambda: backend,
                )

        self.assertEqual(rc, 2)
        self.assertIn("result=REFUSED", out.getvalue())
        self._assert_no_secrets(out.getvalue())

    def test_redact_text_scrubs_macs_paths_imeis_and_secrets(self):
        synth_imei = "".join(str(i % 10) for i in range(1, 16))
        sample = (
            f"path=/org/bluez/hci0/dev_{self.KB_ADDR.replace(':', '_')} "
            f"mac={self.KB_ADDR} dash={self.MOUSE_ADDR.replace(':', '-')} "
            f"imei={synth_imei} pin=998877"
        )
        redacted = mod.redact_text(sample, extra_secrets=["998877"])
        self._assert_no_secrets(redacted, extra=[synth_imei, "998877"])
        self.assertIn("dev_<redacted>", redacted)
        self.assertIn("<redacted-addr>", redacted)
        self.assertIn("<redacted-id>", redacted)
        self.assertIn("<redacted>", redacted)

    def test_bluetoothctl_agent_runner_pin_prompt_without_newline(self):
        """BluetoothctlAgentRunner handles ANSI prompts without trailing newlines."""
        fake_btctl = (
            "#!/usr/bin/env python3\n"
            "import sys\n"
            "for line in sys.stdin:\n"
            "    cmd = line.strip()\n"
            "    if cmd.startswith('agent '):\n"
            "        sys.stdout.write('\\x1b[0;94mAgent registered\\x1b[0m\\n'); sys.stdout.flush()\n"
            "    elif cmd == 'default-agent':\n"
            "        sys.stdout.write('Default agent request successful\\n'); sys.stdout.flush()\n"
            "    elif cmd.startswith('pair '):\n"
            "        sys.stdout.write('Enter PIN code: '); sys.stdout.flush()\n"
            "        pin = sys.stdin.readline().strip()\n"
            "        if pin == '554433':\n"
            "            sys.stdout.write('Pairing successful\\n'); sys.stdout.flush()\n"
            "        else:\n"
            "            sys.stdout.write('Failed to pair: org.bluez.Error.AuthenticationFailed\\n'); sys.stdout.flush()\n"
            "    elif cmd.startswith('trust '):\n"
            "        sys.stdout.write('trust succeeded\\n'); sys.stdout.flush()\n"
            "    elif cmd.startswith('connect '):\n"
            "        sys.stdout.write('Connection successful\\n'); sys.stdout.flush()\n"
            "    elif cmd == 'quit':\n"
            "        break\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            script = os.path.join(tmp, "fake-bluetoothctl")
            with open(script, "w", encoding="utf-8") as f:
                f.write(fake_btctl)
            os.chmod(script, 0o755)

            runner = mod.BluetoothctlAgentRunner(bluetoothctl_bin=script)
            ok, notes = runner.pair_trust_connect(
                self.KB_ADDR, capability="KeyboardOnly", pin="554433", timeout=5.0
            )
            self.assertTrue(ok, msg=notes)
            self._assert_no_secrets(notes, extra=["554433"])

    def test_bluetoothctl_agent_runner_refuses_audio_service_prompt(self):
        """Audio UUID authorization prompts during pairing must be answered 'no'."""
        fake_btctl = (
            "#!/usr/bin/env python3\n"
            "import sys\n"
            "for line in sys.stdin:\n"
            "    cmd = line.strip()\n"
            "    if cmd.startswith('pair '):\n"
            "        sys.stdout.write('Authorize service 0000110b-0000-1000-8000-00805f9b34fb (yes/no): ')\n"
            "        sys.stdout.flush()\n"
            "        ans = sys.stdin.readline().strip()\n"
            "        sys.stdout.write(f'answered={ans}\\n'); sys.stdout.flush()\n"
            "    elif cmd == 'quit':\n"
            "        break\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            script = os.path.join(tmp, "fake-bluetoothctl-audio")
            with open(script, "w", encoding="utf-8") as f:
                f.write(fake_btctl)
            os.chmod(script, 0o755)

            runner = mod.BluetoothctlAgentRunner(bluetoothctl_bin=script)
            ok, notes = runner.pair_trust_connect(
                self.HEADSET_ADDR, capability="KeyboardDisplay", timeout=5.0
            )
            self.assertFalse(ok)
            self.assertIn("refused audio service", notes)
            self._assert_no_secrets(notes)

    def test_busctl_backend_fallback_when_manufacturer_data_breaks_json(self):
        """BusctlBluezBackend falls back to tree + GetAll/Get when GetManagedObjects hits Invalid argument."""
        adapter_props = {
            "Address": {"type": "s", "data": self.CTRL_ADDR},
            "AddressType": {"type": "s", "data": "public"},
            "Powered": {"type": "b", "data": True},
        }
        dev_props = {
            "Adapter": {"type": "o", "data": "/org/bluez/hci0"},
            "Address": {"type": "s", "data": self.MOUSE_ADDR},
            "Alias": {"type": "s", "data": "BT Mouse"},
            "Paired": {"type": "b", "data": True},
            "Trusted": {"type": "b", "data": True},
            "Connected": {"type": "b", "data": False},
            "UUIDs": {"type": "as", "data": ["00001124-0000-1000-8000-00805f9b34fb"]},
        }
        dev_path = "/org/bluez/hci0/dev_" + self.MOUSE_ADDR.replace(":", "_")
        with tempfile.TemporaryDirectory() as tmp:
            fake_busctl = os.path.join(tmp, "busctl")
            with open(fake_busctl, "w", encoding="utf-8") as fh:
                fh.write(
                    "#!/usr/bin/env python3\n"
                    "import json, sys\n"
                    "args = sys.argv[1:]\n"
                    f"ADAPTER_PROPS = json.loads({json.dumps(adapter_props)!r})\n"
                    f"DEV_PROPS = json.loads({json.dumps(dev_props)!r})\n"
                    f"DEV_PATH = {dev_path!r}\n"
                    "if 'GetManagedObjects' in args:\n"
                    "    sys.stderr.write('Failed to create new json object: Invalid argument\\n')\n"
                    "    sys.exit(1)\n"
                    "if 'tree' in args:\n"
                    "    sys.stdout.write(f'/\\n/org\\n/org/bluez\\n/org/bluez/hci0\\n{DEV_PATH}\\n')\n"
                    "    sys.exit(0)\n"
                    "if 'GetAll' in args and '/org/bluez/hci0' in args:\n"
                    "    sys.stdout.write(json.dumps({'type': 'a{sv}', 'data': [ADAPTER_PROPS]}))\n"
                    "    sys.exit(0)\n"
                    "if 'GetAll' in args and DEV_PATH in args:\n"
                    "    sys.stderr.write('Failed to create new json object: Invalid argument\\n')\n"
                    "    sys.exit(1)\n"
                    "if 'Get' in args and DEV_PATH in args:\n"
                    "    prop = args[-1]\n"
                    "    if prop in DEV_PROPS:\n"
                    "        sys.stdout.write(json.dumps({'type': 'v', 'data': [DEV_PROPS[prop]]}))\n"
                    "        sys.exit(0)\n"
                    "    sys.stderr.write('Unknown property\\n')\n"
                    "    sys.exit(1)\n"
                    "sys.exit(1)\n"
                )
            os.chmod(fake_busctl, 0o755)
            be = mod.BusctlBluezBackend(busctl_bin=fake_busctl)
            objs = be.get_managed_objects()
            self.assertIn("/org/bluez/hci0", objs)
            self.assertEqual(objs["/org/bluez/hci0"][mod.BLUEZ_ADAPTER_IFACE]["Address"], self.CTRL_ADDR)
            self.assertIn(dev_path, objs)
            self.assertEqual(objs[dev_path][mod.BLUEZ_DEVICE_IFACE]["Alias"], "BT Mouse")
            self.assertEqual(objs[dev_path][mod.BLUEZ_DEVICE_IFACE]["Paired"], True)


if __name__ == "__main__":
    unittest.main(verbosity=2)
