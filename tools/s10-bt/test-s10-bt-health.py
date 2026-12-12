#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Offline unit tests for tools/s10-bt/s10-bt-health.py and health systemd units.

Covers the full mocked BlueZ state matrix (no adapter / adapter off / adapter on /
Pairable on+off / PowerState degraded / BD_ADDR class & target mismatches),
Powered-flip tracking, setup-age reporting, `/run/` marker lifecycle, reboot
persistence guard (red ANSI redacted error channel), strict redaction, and
systemd unit/Makefile verification. No root, no hardware, no audio.
"""

import importlib.util
import io
import json
import os
import re
import stat
import subprocess
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout

TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
SCRIPT_PATH = os.path.join(TOOLS_DIR, "s10-bt-health.py")
HEALTH_SERVICE_PATH = os.path.join(TOOLS_DIR, "beyond2lte-bt-health.service")
HEALTH_TIMER_PATH = os.path.join(TOOLS_DIR, "beyond2lte-bt-health.timer")
SETUP_SERVICE_PATH = os.path.join(TOOLS_DIR, "beyond2lte-bt-setup.service")
RESILIENCE_DROPIN_PATH = os.path.join(TOOLS_DIR, "bluetooth-dbus-resilience.conf")
BLUEZ_CONFIG_SCRIPT_PATH = os.path.join(TOOLS_DIR, "s10-bt-bluez-config.sh")
MAKEFILE_PATH = os.path.join(TOOLS_DIR, "Makefile")

spec = importlib.util.spec_from_file_location("s10_bt_health", SCRIPT_PATH)
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

MAC_COLON_RE = re.compile(r"\b(?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}\b")
MAC_DASH_RE = re.compile(r"\b(?:[0-9A-Fa-f]{2}-){5}[0-9A-Fa-f]{2}\b")
BLUEZ_DEV_RE = re.compile(r"dev_(?:[0-9A-Fa-f]{2}_){5}[0-9A-Fa-f]{2}")
DEV_PATH_RE = re.compile(r"/dev/[A-Za-z0-9_./-]+")


def _synth_addr(*octets: int) -> str:
    assert len(octets) == 6
    return ":".join(f"{b:02X}" for b in octets)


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


def parse_systemd_unit(path: str) -> dict:
    sections = {}
    current = None
    with open(path, "r", encoding="utf-8") as fh:
        for raw_line in fh:
            line = raw_line.strip()
            if not line or line.startswith("#") or line.startswith(";"):
                continue
            if line.startswith("[") and line.endswith("]"):
                current = line[1:-1]
                sections.setdefault(current, {})
                continue
            if current is None or "=" not in line:
                continue
            key, val = line.split("=", 1)
            sections[current].setdefault(key.strip(), []).append(val.strip())
    return sections


class FakeReadOnlyBluezBackend(mod.ReadOnlyBluezBackend):
    """In-memory mocked BlueZ D-Bus backend (strictly read-only)."""

    def __init__(self, payload=None, exc: Exception = None):
        self.payload = payload if payload is not None else {}
        self.exc = exc
        self.calls = 0

    def get_managed_objects(self):
        self.calls += 1
        if self.exc is not None:
            raise self.exc
        return mod.parse_managed_objects(self.payload)


class FakeSetupStatusProvider(mod.SetupStatusProvider):
    def __init__(
        self,
        state="active",
        result="success",
        last_utc="2026-12-02T11:23:50Z",
        age_s=180,
        source="systemd",
    ):
        self.info = {
            "setup_unit_state": state,
            "setup_unit_result": result,
            "last_setup_success_utc": last_utc,
            "setup_last_success_age_s": age_s,
            "setup_source": source,
        }

    def get_setup_status(self, now_ts: float):
        return dict(self.info)


class TestS10BtHealth(unittest.TestCase):
    # Synthetic test addresses (never real unit addresses)
    GLOBAL_ADDR_1 = _synth_addr(0x00, 0x11, 0x22, 0x33, 0x44, 0x55)  # valid-unicast-global
    GLOBAL_ADDR_2 = _synth_addr(0x00, 0x66, 0x77, 0x88, 0x99, 0xAA)  # valid-unicast-global (other)
    LOCAL_ADDR = _synth_addr(0x02, 0x11, 0x22, 0x33, 0x44, 0x55)     # valid-unicast-local
    BCM4375_DEF = _synth_addr(0x43, 0x75, 0xB1, 0x00, 0x1F, 0xAC)    # bcm4375b1-default
    BCM43430_DEF = _synth_addr(0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA)   # bcm43430a1-default

    NOW_TS = 1796211000.0  # 2026-12-02T11:30:00Z

    def _adapter_payload(
        self,
        addr=None,
        powered=True,
        power_state="on",
        pairable=False,
        adapter="hci0",
        as_busctl_json=True,
    ):
        obj = {
            f"/org/bluez/{adapter}": {
                mod.BLUEZ_ADAPTER_IFACE: {
                    "Address": addr or self.GLOBAL_ADDR_1,
                    "AddressType": "public",
                    "Name": "beyond2lte",
                    "Alias": "beyond2lte",
                    "Powered": powered,
                    "PowerState": power_state,
                    "Discoverable": False,
                    "Pairable": pairable,
                    "Discovering": False,
                }
            }
        }
        return _to_busctl_json(obj) if as_busctl_json else obj

    def _write_target(self, tmpdir: str, addr: str) -> str:
        path = os.path.join(tmpdir, "beyond2lte-bdaddr")
        with open(path, "w", encoding="ascii") as fh:
            fh.write(addr + "\n")
        return path

    def _run(self, argv, backend, setup_provider=None, now_ts=None, boot_id="boot-1", uptime_s=720.0):
        out = io.StringIO()
        err = io.StringIO()
        sp = setup_provider or FakeSetupStatusProvider()
        ts = self.NOW_TS if now_ts is None else now_ts
        with redirect_stdout(out), redirect_stderr(err):
            rc = mod.run_cli(
                argv=argv,
                backend=backend,
                setup_provider=sp,
                now_fn=lambda: ts,
                boot_id_fn=lambda: boot_id,
                uptime_fn=lambda: uptime_s,
            )
        return rc, out.getvalue(), err.getvalue()

    def _assert_redacted(self, text: str, *forbidden_literals: str):
        self.assertIsNone(MAC_COLON_RE.search(text), f"colon MAC leaked: {text!r}")
        self.assertIsNone(MAC_DASH_RE.search(text), f"dash MAC leaked: {text!r}")
        self.assertIsNone(BLUEZ_DEV_RE.search(text), f"BlueZ dev path leaked: {text!r}")
        self.assertIsNone(DEV_PATH_RE.search(text), f"/dev path leaked: {text!r}")
        for secret in forbidden_literals:
            if secret:
                self.assertNotIn(secret, text, f"secret {secret!r} leaked in output")

    # --- 1. State matrix tests (mocked BlueZ) ---

    def test_state_matrix_no_adapter(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            state_file = os.path.join(tmpdir, "state.json")
            backend = FakeReadOnlyBluezBackend(_to_busctl_json({}))
            rc, out, err = self._run(
                ["--bdaddr-file", target, "--state-file", state_file],
                backend,
            )
            self.assertEqual(rc, mod.EXIT_NO_ADAPTER)
            self.assertIn("adapter_present=no", out)
            self.assertIn("status=no-adapter", out)
            self.assertIn("exit_code=2", out)
            self._assert_redacted(out + err, self.GLOBAL_ADDR_1)

    def test_state_matrix_adapter_off(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            state_file = os.path.join(tmpdir, "state.json")
            backend = FakeReadOnlyBluezBackend(
                self._adapter_payload(powered=False, power_state="off", pairable=False)
            )
            rc, out, err = self._run(
                ["--bdaddr-file", target, "--state-file", state_file],
                backend,
            )
            self.assertEqual(rc, mod.EXIT_UNUSABLE)
            self.assertIn("adapter_present=yes", out)
            self.assertIn("powered=no", out)
            self.assertIn("power_state=off", out)
            self.assertIn("bdaddr_class=valid-unicast-global", out)
            self.assertIn("status=unusable", out)
            self._assert_redacted(out + err, self.GLOBAL_ADDR_1)

    def test_state_matrix_adapter_on_pairable_off_matches_live_recovery(self):
        """Healthy recovery state matching 11:23:50Z mb007 measurement (Pairable: no)."""
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            state_file = os.path.join(tmpdir, "state.json")
            backend = FakeReadOnlyBluezBackend(
                self._adapter_payload(powered=True, power_state="on", pairable=False)
            )
            rc, out, err = self._run(
                ["--bdaddr-file", target, "--state-file", state_file, "--json"],
                backend,
            )
            self.assertEqual(rc, mod.EXIT_HEALTHY)
            self.assertEqual(err, "")
            data = json.loads(out)
            self.assertTrue(data["adapter_present"])
            self.assertTrue(data["powered"])
            self.assertEqual(data["power_state"], "on")
            self.assertFalse(data["pairable"])
            self.assertEqual(data["bdaddr_class"], "valid-unicast-global")
            self.assertEqual(data["matches_target"], "yes")
            self.assertEqual(data["powered_flips"], 0)
            self.assertEqual(data["setup_last_success_age_s"], 180)
            self._assert_redacted(out, self.GLOBAL_ADDR_1)

    def test_state_matrix_adapter_on_pairable_on(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            state_file = os.path.join(tmpdir, "state.json")
            backend = FakeReadOnlyBluezBackend(
                self._adapter_payload(powered=True, power_state="on", pairable=True)
            )
            rc, out, err = self._run(
                ["--bdaddr-file", target, "--state-file", state_file],
                backend,
            )
            self.assertEqual(rc, mod.EXIT_HEALTHY)
            self.assertIn("powered=yes", out)
            self.assertIn("power_state=on", out)
            self.assertIn("pairable=yes", out)
            self.assertIn("status=healthy", out)
            self._assert_redacted(out + err, self.GLOBAL_ADDR_1)

    def test_state_matrix_power_state_transition_unhealthy(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            state_file = os.path.join(tmpdir, "state.json")
            backend = FakeReadOnlyBluezBackend(
                self._adapter_payload(powered=True, power_state="off-enabling", pairable=False)
            )
            rc, out, _ = self._run(
                ["--bdaddr-file", target, "--state-file", state_file],
                backend,
            )
            self.assertEqual(rc, mod.EXIT_UNUSABLE)
            self.assertIn("power_state=off-enabling", out)
            self.assertIn("power-state-off-enabling", out)

    def test_state_matrix_bdaddr_class_mismatch_broadcom_default(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            state_file = os.path.join(tmpdir, "state.json")
            for bad_addr, expected_cls in (
                (self.BCM4375_DEF, "bcm4375b1-default"),
                (self.BCM43430_DEF, "bcm43430a1-default"),
            ):
                backend = FakeReadOnlyBluezBackend(
                    self._adapter_payload(addr=bad_addr, powered=True, power_state="on")
                )
                rc, out, err = self._run(
                    ["--bdaddr-file", target, "--state-file", state_file],
                    backend,
                )
                self.assertEqual(rc, mod.EXIT_UNUSABLE)
                self.assertIn(f"bdaddr_class={expected_cls}", out)
                self.assertIn("bdaddr_is_default=yes", out)
                self.assertIn("matches_target=no", out)
                self._assert_redacted(out + err, bad_addr, self.GLOBAL_ADDR_1)

    def test_state_matrix_bdaddr_class_mismatch_expected_category(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.LOCAL_ADDR)
            state_file = os.path.join(tmpdir, "state.json")
            backend = FakeReadOnlyBluezBackend(
                self._adapter_payload(addr=self.LOCAL_ADDR, powered=True, power_state="on")
            )
            rc, out, err = self._run(
                [
                    "--bdaddr-file", target,
                    "--state-file", state_file,
                    "--expected-bdaddr-class", "valid-unicast-global",
                ],
                backend,
            )
            self.assertEqual(rc, mod.EXIT_UNUSABLE)
            self.assertIn("before_class=valid-unicast-global", out)
            self.assertIn("after_class=valid-unicast-local", out)
            self.assertIn("before_eq_after=no", out)
            self.assertIn(mod.ANSI_RED_BOLD, err)
            self._assert_redacted(out + err, self.LOCAL_ADDR)

    # --- 2. Powered-flips tracking & read-only behavior ---

    def test_powered_flips_tracking_and_boot_reset(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            state_file = os.path.join(tmpdir, "state.json")

            sequence = [
                (True, "on", 0),
                (False, "off", 1),
                (True, "on", 2),
                (True, "on", 2),
                (False, "off", 3),
                (True, "on", 4),
            ]
            for powered, pstate, expected_flips in sequence:
                be = FakeReadOnlyBluezBackend(
                    self._adapter_payload(powered=powered, power_state=pstate)
                )
                _, out, _ = self._run(
                    ["--bdaddr-file", target, "--state-file", state_file, "--update-state", "--json"],
                    be,
                    boot_id="boot-A",
                )
                data = json.loads(out)
                self.assertEqual(data["powered_flips"], expected_flips)

            # New boot_id resets flip count to 0
            be = FakeReadOnlyBluezBackend(self._adapter_payload(powered=True, power_state="on"))
            _, out, _ = self._run(
                ["--bdaddr-file", target, "--state-file", state_file, "--update-state", "--json"],
                be,
                boot_id="boot-B",
            )
            self.assertEqual(json.loads(out)["powered_flips"], 0)
            with open(state_file, "r", encoding="utf-8") as fh:
                self._assert_redacted(fh.read(), self.GLOBAL_ADDR_1)

    def test_readonly_mode_never_writes_state_file(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            state_file = os.path.join(tmpdir, "does-not-exist.json")
            be = FakeReadOnlyBluezBackend(self._adapter_payload(powered=True, power_state="on"))
            rc, _, _ = self._run(["--bdaddr-file", target, "--state-file", state_file], be)
            self.assertEqual(rc, mod.EXIT_HEALTHY)
            self.assertFalse(os.path.exists(state_file))

    # --- 3. Setup age provider (mocked systemctl + boot log fallback) ---

    def test_setup_status_provider_systemctl_and_boot_log_fallback(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            mock_systemctl = os.path.join(tmpdir, "systemctl")
            with open(mock_systemctl, "w", encoding="utf-8") as fh:
                fh.write(
                    "#!/bin/sh\n"
                    "printf 'ActiveState=active\\n'\n"
                    "printf 'SubState=exited\\n'\n"
                    "printf 'Result=success\\n'\n"
                    "printf 'ActiveEnterTimestamp=Wed 2026-12-02 11:23:50 UTC\\n'\n"
                    "printf 'ExecMainExitTimestamp=Wed 2026-12-02 11:23:50 UTC\\n'\n"
                )
            os.chmod(mock_systemctl, os.stat(mock_systemctl).st_mode | stat.S_IXUSR)

            provider = mod.SystemdSetupStatusProvider(
                systemctl_bin=mock_systemctl,
                boot_log_path=os.path.join(tmpdir, "missing.log"),
            )
            # 2026-12-02T11:28:50Z = 300s after 11:23:50Z
            now_ts = mod.parse_timestamp_utc("2026-12-02T11:28:50Z")
            info = provider.get_setup_status(now_ts)
            self.assertEqual(info["setup_unit_state"], "active")
            self.assertEqual(info["setup_unit_result"], "success")
            self.assertEqual(info["last_setup_success_utc"], "2026-12-02T11:23:50Z")
            self.assertEqual(info["setup_last_success_age_s"], 300)
            self.assertEqual(info["setup_source"], "systemd")

            # Fallback to boot log when systemctl reports failed/missing timestamp
            boot_log = os.path.join(tmpdir, "s10-bt-setup-boot.log")
            with open(boot_log, "w", encoding="utf-8") as fh:
                fh.write("2026-12-02T11:03:39Z setup failed after retry (rc=1)\n")
                fh.write("2026-12-02T11:23:50Z setup succeeded on first attempt\n")

            provider_fb = mod.SystemdSetupStatusProvider(
                systemctl_bin=os.path.join(tmpdir, "no-systemctl"),
                boot_log_path=boot_log,
            )
            info_fb = provider_fb.get_setup_status(now_ts)
            self.assertEqual(info_fb["setup_source"], "boot-log")
            self.assertEqual(info_fb["last_setup_success_utc"], "2026-12-02T11:23:50Z")
            self.assertEqual(info_fb["setup_last_success_age_s"], 300)

    # --- 4. Unattended boot markers & forbidden path guard ---

    def test_marker_lifecycle_unhealthy_then_recovered(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            marker_dir = os.path.join(tmpdir, "run-bt-health")
            unhealthy_path = os.path.join(marker_dir, "unhealthy")
            healthy_path = os.path.join(marker_dir, "healthy")

            # Tick 1 (12 min): adapter off -> exit 1, unhealthy marker written
            be1 = FakeReadOnlyBluezBackend(
                self._adapter_payload(powered=False, power_state="off")
            )
            rc1, _, _ = self._run(
                ["--bdaddr-file", target, "--marker-dir", marker_dir, "--update-state"],
                be1,
                uptime_s=720.0,
            )
            self.assertEqual(rc1, mod.EXIT_UNUSABLE)
            self.assertTrue(os.path.isfile(unhealthy_path))
            self.assertFalse(os.path.exists(healthy_path))
            with open(unhealthy_path, "r", encoding="utf-8") as fh:
                content1 = fh.read()
            self.assertIn("exit_code=1", content1)
            self.assertIn("powered=no", content1)
            self._assert_redacted(content1, self.GLOBAL_ADDR_1)

            # Tick 2 (22 min): retry timer recovered BT -> exit 0, unhealthy cleared, healthy written
            be2 = FakeReadOnlyBluezBackend(
                self._adapter_payload(powered=True, power_state="on", pairable=False)
            )
            rc2, _, _ = self._run(
                ["--bdaddr-file", target, "--marker-dir", marker_dir, "--update-state"],
                be2,
                uptime_s=1320.0,
            )
            self.assertEqual(rc2, mod.EXIT_HEALTHY)
            self.assertFalse(os.path.exists(unhealthy_path))
            self.assertTrue(os.path.isfile(healthy_path))
            with open(healthy_path, "r", encoding="utf-8") as fh:
                content2 = fh.read()
            self.assertIn("exit_code=0", content2)
            self.assertIn("powered=yes", content2)
            self.assertIn("first_healthy_uptime=1320.0s", content2)
            self._assert_redacted(content2, self.GLOBAL_ADDR_1)

    def test_refuses_writing_markers_under_root_or_repo(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            be = FakeReadOnlyBluezBackend(self._adapter_payload(powered=True, power_state="on"))

            rc_root, _, err_root = self._run(
                ["--bdaddr-file", target, "--unhealthy-marker", "/root/s10-bt-unhealthy"],
                be,
            )
            self.assertEqual(rc_root, mod.EXIT_UNUSABLE)
            self.assertIn("refusing to write under /root", err_root)

            repo_marker = os.path.join(TOOLS_DIR, "should-never-exist.marker")
            rc_repo, _, err_repo = self._run(
                ["--bdaddr-file", target, "--unhealthy-marker", repo_marker],
                be,
            )
            self.assertEqual(rc_repo, mod.EXIT_UNUSABLE)
            self.assertIn("git repository", err_repo)
            self.assertFalse(os.path.exists(repo_marker))

    # --- 5. Persistence guard (across reboot) ---

    def test_persistence_guard_record_and_pass_across_reboot(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            baseline = os.path.join(tmpdir, "bdaddr-guard.json")
            state_file = os.path.join(tmpdir, "state.json")
            be = FakeReadOnlyBluezBackend(
                self._adapter_payload(addr=self.GLOBAL_ADDR_1, powered=True, power_state="on")
            )

            # Before reboot: record redacted baseline
            rc_rec, out_rec, err_rec = self._run(
                [
                    "--bdaddr-file", target,
                    "--state-file", state_file,
                    "--baseline-file", baseline,
                    "--record-baseline",
                ],
                be,
                boot_id="boot-pre-reboot",
            )
            self.assertEqual(rc_rec, mod.EXIT_HEALTHY)
            self.assertEqual(err_rec, "")
            self.assertTrue(os.path.isfile(baseline))
            with open(baseline, "r", encoding="utf-8") as fh:
                baseline_text = fh.read()
            self._assert_redacted(baseline_text, self.GLOBAL_ADDR_1)
            self.assertEqual(json.loads(baseline_text)["bdaddr_class"], "valid-unicast-global")

            # After reboot: persistence guard passes
            rc_post, out_post, err_post = self._run(
                [
                    "--bdaddr-file", target,
                    "--state-file", state_file,
                    "--baseline-file", baseline,
                    "--persistence-guard",
                ],
                be,
                boot_id="boot-post-reboot",
            )
            self.assertEqual(rc_post, mod.EXIT_HEALTHY)
            self.assertEqual(err_post, "")
            self.assertIn("before_class=valid-unicast-global", out_post)
            self.assertIn("after_class=valid-unicast-global", out_post)
            self.assertIn("before_eq_after=yes", out_post)
            self.assertIn("matches_target=yes", out_post)
            self.assertIn("guard=PASS", out_post)
            self._assert_redacted(out_rec + out_post, self.GLOBAL_ADDR_1)

    def test_persistence_guard_fails_with_red_redacted_stderr_on_drift(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            baseline = os.path.join(tmpdir, "bdaddr-guard.json")
            state_file = os.path.join(tmpdir, "state.json")
            mod.save_persistence_baseline(baseline, "valid-unicast-global", self.NOW_TS)

            # Post-reboot controller fell back to Broadcom default
            be = FakeReadOnlyBluezBackend(
                self._adapter_payload(addr=self.BCM4375_DEF, powered=True, power_state="on")
            )
            rc, out, err = self._run(
                [
                    "--bdaddr-file", target,
                    "--state-file", state_file,
                    "--baseline-file", baseline,
                    "--persistence-guard",
                ],
                be,
                boot_id="boot-post-reboot",
            )
            self.assertEqual(rc, mod.EXIT_UNUSABLE)
            self.assertIn("before_class=valid-unicast-global", out)
            self.assertIn("after_class=bcm4375b1-default", out)
            self.assertIn("before_eq_after=no", out)
            self.assertIn("matches_target=no", out)
            self.assertIn("guard=FAIL", out)
            self.assertIn(mod.ANSI_RED_BOLD, err)
            self.assertIn("PERSISTENCE GUARD FAILED", err)
            self.assertIn("before_eq_after=no", err)
            self._assert_redacted(out + err, self.GLOBAL_ADDR_1, self.BCM4375_DEF)

    def test_persistence_guard_fails_on_target_mismatch_same_class(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            baseline = os.path.join(tmpdir, "bdaddr-guard.json")
            state_file = os.path.join(tmpdir, "state.json")
            mod.save_persistence_baseline(baseline, "valid-unicast-global", self.NOW_TS)

            be = FakeReadOnlyBluezBackend(
                self._adapter_payload(addr=self.GLOBAL_ADDR_2, powered=True, power_state="on")
            )
            rc, out, err = self._run(
                [
                    "--bdaddr-file", target,
                    "--state-file", state_file,
                    "--baseline-file", baseline,
                    "--persistence-guard",
                ],
                be,
            )
            self.assertEqual(rc, mod.EXIT_UNUSABLE)
            self.assertIn("before_eq_after=yes", out)
            self.assertIn("matches_target=no", out)
            self.assertIn("guard=FAIL", out)
            self.assertIn(mod.ANSI_RED_BOLD, err)
            self._assert_redacted(out + err, self.GLOBAL_ADDR_1, self.GLOBAL_ADDR_2)

    def test_persistence_guard_refuses_recording_default_bdaddr(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            baseline = os.path.join(tmpdir, "bdaddr-guard.json")
            state_file = os.path.join(tmpdir, "state.json")
            be = FakeReadOnlyBluezBackend(
                self._adapter_payload(addr=self.BCM4375_DEF, powered=True, power_state="on")
            )
            rc, _, err = self._run(
                [
                    "--bdaddr-file", target,
                    "--state-file", state_file,
                    "--baseline-file", baseline,
                    "--record-baseline",
                ],
                be,
            )
            self.assertEqual(rc, mod.EXIT_UNUSABLE)
            self.assertIn("refusing to record persistence baseline", err)
            self.assertFalse(os.path.exists(baseline))
            self._assert_redacted(err, self.GLOBAL_ADDR_1, self.BCM4375_DEF)

    # --- 6. Strict redaction ---

    def test_strict_redaction_scrubs_mac_dev_ssid_imei_ip(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            state_file = os.path.join(tmpdir, "state.json")
            dash_addr = self.GLOBAL_ADDR_1.replace(":", "-")
            dev_node = "dev_" + self.GLOBAL_ADDR_1.replace(":", "_")
            synth_imei = "9" * 15
            synth_ip = ".".join(["192", "0", "2", "42"])  # RFC 5737 TEST-NET-1
            synth_ssid = "TestNet" + "42"
            dirty_err = RuntimeError(
                f"failed on /dev/ttySAC1 /org/bluez/hci0/{dev_node} "
                f"addr {self.GLOBAL_ADDR_1} dash {dash_addr} "
                f"SSID={synth_ssid} IMEI {synth_imei} ip {synth_ip}"
            )
            be = FakeReadOnlyBluezBackend(exc=dirty_err)
            rc, out, err = self._run(
                ["--bdaddr-file", target, "--state-file", state_file, "--persistence-guard"],
                be,
            )
            combined = out + err
            self.assertEqual(rc, mod.EXIT_UNUSABLE)
            self._assert_redacted(
                combined,
                self.GLOBAL_ADDR_1,
                dash_addr,
                dev_node,
                "/dev/ttySAC1",
                synth_ssid,
                synth_imei,
                synth_ip,
            )

    # --- 7. Systemd units & Makefile validation ---

    def test_health_systemd_units_directives_and_safety(self):
        svc = parse_systemd_unit(HEALTH_SERVICE_PATH)
        tmr = parse_systemd_unit(HEALTH_TIMER_PATH)

        self.assertEqual(tmr["Timer"].get("OnBootSec"), ["12min"])
        self.assertEqual(tmr["Timer"].get("OnUnitActiveSec"), ["10min"])
        self.assertEqual(tmr["Timer"].get("Unit"), ["beyond2lte-bt-health.service"])
        self.assertEqual(tmr["Install"].get("WantedBy"), ["timers.target"])

        self.assertNotIn("Install", svc)
        self.assertEqual(svc["Service"].get("Type"), ["oneshot"])
        self.assertEqual(svc["Service"].get("RuntimeDirectory"), ["s10-bt-health"])
        self.assertEqual(svc["Service"].get("RuntimeDirectoryPreserve"), ["yes"])
        exec_start = svc["Service"]["ExecStart"][0]
        self.assertIn("/usr/local/sbin/s10-bt-health", exec_start)
        self.assertIn("--marker-dir /run/s10-bt-health", exec_start)
        self.assertIn("--update-state", exec_start)

        for path in (HEALTH_SERVICE_PATH, HEALTH_TIMER_PATH):
            with open(path, "r", encoding="utf-8") as fh:
                content = fh.read()
            self.assertIsNone(MAC_COLON_RE.search(content), f"MAC in {path}")
            self.assertNotIn("/root", content, f"/root path in {path}")
            self.assertNotIn("/home/", content, f"/home path in {path}")

    def test_makefile_covers_health_tool_units_and_tests(self):
        with open(MAKEFILE_PATH, "r", encoding="utf-8") as fh:
            content = fh.read()
        for expected in (
            "check-health",
            "test-s10-bt-health.py",
            "s10-bt-health.py",
            "beyond2lte-bt-health.service",
            "beyond2lte-bt-health.timer",
            "bluetooth-dbus-resilience.conf",
            "10-s10-dbus-resilience.conf",
            "s10-bt-bluez-config.sh",
        ):
            self.assertIn(expected, content)

    def test_bluetooth_dbus_resilience_dropin_and_setup_pre(self):
        dropin = parse_systemd_unit(RESILIENCE_DROPIN_PATH)
        self.assertEqual(dropin["Unit"].get("After"), ["dbus.service"])
        self.assertEqual(dropin["Unit"].get("BindsTo"), ["dbus.service"])
        self.assertEqual(dropin["Unit"].get("StartLimitIntervalSec"), ["60s"])
        self.assertEqual(dropin["Unit"].get("StartLimitBurst"), ["10"])
        self.assertEqual(dropin["Service"].get("Restart"), ["always"])
        self.assertEqual(dropin["Service"].get("RestartSec"), ["3s"])

        setup = parse_systemd_unit(SETUP_SERVICE_PATH)
        self.assertEqual(
            setup["Service"].get("ExecStartPre"),
            ["-/usr/local/sbin/s10-bt-bluez-config"],
        )

    def test_bluez_config_helper_updates_and_is_idempotent(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            conf = os.path.join(tmpdir, "main.conf")
            with open(conf, "w", encoding="utf-8") as fh:
                fh.write(
                    "[General]\n"
                    "#AlwaysPairable = false\n"
                    "#PairableTimeout = 0\n"
                    "[Policy]\n"
                    "AutoEnable=true\n"
                )
            rc1 = subprocess.run(["sh", BLUEZ_CONFIG_SCRIPT_PATH, conf], check=False).returncode
            self.assertEqual(rc1, 0)
            with open(conf, "r", encoding="utf-8") as fh:
                updated = fh.read()
            self.assertIn("AlwaysPairable = true\n", updated)
            self.assertIn("PairableTimeout = 0\n", updated)
            self.assertIn("[Policy]\nAutoEnable=true\n", updated)

            # Second run must remain identical
            rc2 = subprocess.run(["sh", BLUEZ_CONFIG_SCRIPT_PATH, conf], check=False).returncode
            self.assertEqual(rc2, 0)
            with open(conf, "r", encoding="utf-8") as fh:
                self.assertEqual(fh.read(), updated)

            # Missing keys under [General] are inserted before next section
            conf_missing = os.path.join(tmpdir, "missing_keys.conf")
            with open(conf_missing, "w", encoding="utf-8") as fh:
                fh.write("[General]\nName = S10\n[BR]\nPageTimeout = 8192\n")
            rc3 = subprocess.run(["sh", BLUEZ_CONFIG_SCRIPT_PATH, conf_missing], check=False).returncode
            self.assertEqual(rc3, 0)
            with open(conf_missing, "r", encoding="utf-8") as fh:
                text3 = fh.read()
            self.assertIn("[General]\nName = S10\nAlwaysPairable = true\nPairableTimeout = 0\n[BR]\n", text3)

            # Missing file exits 0 gracefully
            rc4 = subprocess.run(
                ["sh", BLUEZ_CONFIG_SCRIPT_PATH, os.path.join(tmpdir, "nope.conf")],
                check=False,
                capture_output=True,
            ).returncode
            self.assertEqual(rc4, 0)

    def test_busctl_backend_queries_adapter_getall_even_when_getmanagedobjects_json_fails(self):
        """Regression: BLE ManufacturerData (a{qv}) breaks GetManagedObjects --json=short."""
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            state_file = os.path.join(tmpdir, "state.json")
            fake_busctl = os.path.join(tmpdir, "busctl")
            adapter_props = {
                "Address": {"type": "s", "data": self.GLOBAL_ADDR_1},
                "AddressType": {"type": "s", "data": "public"},
                "Powered": {"type": "b", "data": True},
                "PowerState": {"type": "s", "data": "on"},
                "Pairable": {"type": "b", "data": False},
            }
            with open(fake_busctl, "w", encoding="utf-8") as fh:
                fh.write(
                    "#!/usr/bin/env python3\n"
                    "import json, sys\n"
                    "args = sys.argv[1:]\n"
                    f"PROPS = json.loads({json.dumps(adapter_props)!r})\n"
                    "if 'GetManagedObjects' in args:\n"
                    "    sys.stderr.write('Failed to create new json object: Invalid argument\\n')\n"
                    "    sys.exit(1)\n"
                    "if 'GetAll' in args and '/org/bluez/hci0' in args:\n"
                    "    sys.stdout.write(json.dumps({'type': 'a{sv}', 'data': [PROPS]}))\n"
                    "    sys.exit(0)\n"
                    "if 'tree' in args:\n"
                    "    sys.stdout.write('/\\n/org\\n/org/bluez\\n/org/bluez/hci0\\n/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF\\n')\n"
                    "    sys.exit(0)\n"
                    "sys.stderr.write('unknown call\\n')\n"
                    "sys.exit(1)\n"
                )
            os.chmod(fake_busctl, os.stat(fake_busctl).st_mode | stat.S_IXUSR)

            be = mod.BusctlReadOnlyBluezBackend(busctl_bin=fake_busctl)
            rc, out, err = self._run(
                ["--bdaddr-file", target, "--state-file", state_file],
                be,
            )
            self.assertEqual(rc, mod.EXIT_HEALTHY, msg=out + err)
            self.assertIn("adapter_present=yes", out)
            self.assertIn("status=healthy", out)
            self._assert_redacted(out + err, self.GLOBAL_ADDR_1)

            # Direct get_managed_objects() fallback also succeeds without dev_* a{qv}
            objs = be.get_managed_objects()
            self.assertIn("/org/bluez/hci0", objs)
            self.assertEqual(objs["/org/bluez/hci0"][mod.BLUEZ_ADAPTER_IFACE]["Powered"], True)

    def test_busctl_backend_missing_adapter_vs_bluez_down(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            target = self._write_target(tmpdir, self.GLOBAL_ADDR_1)
            state_file = os.path.join(tmpdir, "state.json")
            fake_busctl = os.path.join(tmpdir, "busctl")
            with open(fake_busctl, "w", encoding="utf-8") as fh:
                fh.write(
                    "#!/usr/bin/env python3\n"
                    "import os, sys\n"
                    "args = sys.argv[1:]\n"
                    "mode = os.environ.get('FAKE_BLUEZ_MODE', 'no-adapter')\n"
                    "if 'GetAll' in args:\n"
                    "    sys.stderr.write('Call failed: Method \"GetAll\" with signature \"s\" on interface \"org.freedesktop.DBus.Properties\" doesn\\'t exist\\n')\n"
                    "    sys.exit(1)\n"
                    "if 'tree' in args:\n"
                    "    if mode == 'no-adapter':\n"
                    "        sys.stdout.write('/\\n/org\\n/org/bluez\\n')\n"
                    "        sys.exit(0)\n"
                    "    sys.stderr.write('Call failed: Could not activate remote peer\\n')\n"
                    "    sys.exit(1)\n"
                    "sys.exit(1)\n"
                )
            os.chmod(fake_busctl, os.stat(fake_busctl).st_mode | stat.S_IXUSR)

            be = mod.BusctlReadOnlyBluezBackend(busctl_bin=fake_busctl)
            os.environ["FAKE_BLUEZ_MODE"] = "no-adapter"
            try:
                rc_missing, out_missing, _ = self._run(
                    ["--bdaddr-file", target, "--state-file", state_file],
                    be,
                )
                self.assertEqual(rc_missing, mod.EXIT_NO_ADAPTER)
                self.assertIn("status=no-adapter", out_missing)

                os.environ["FAKE_BLUEZ_MODE"] = "down"
                rc_down, out_down, _ = self._run(
                    ["--bdaddr-file", target, "--state-file", state_file],
                    be,
                )
                self.assertEqual(rc_down, mod.EXIT_UNUSABLE)
                self.assertIn("bluez-dbus-error(", out_down)
            finally:
                os.environ.pop("FAKE_BLUEZ_MODE", None)


if __name__ == "__main__":
    unittest.main(verbosity=2)
