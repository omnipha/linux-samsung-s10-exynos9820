#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Offline host unit tests for beyond2lte-bt-setup-retry.{service,timer} (mocked systemctl)."""

import os
import re
import shlex
import stat
import subprocess
import tempfile
import unittest

TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
MAIN_SERVICE_PATH = os.path.join(TOOLS_DIR, "beyond2lte-bt-setup.service")
RETRY_SERVICE_PATH = os.path.join(TOOLS_DIR, "beyond2lte-bt-setup-retry.service")
RETRY_TIMER_PATH = os.path.join(TOOLS_DIR, "beyond2lte-bt-setup-retry.timer")
MAKEFILE_PATH = os.path.join(TOOLS_DIR, "Makefile")

MAC_RE = re.compile(r"\b(?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}\b")


def parse_systemd_unit(path: str) -> dict:
    """Parse a systemd unit file into {section: {key: [values...]}}."""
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


MOCK_SYSTEMCTL_SCRIPT = """#!/usr/bin/env python3
import json
import os
import sys

state_file = os.environ["MOCK_SYSTEMCTL_STATE"]
log_file = os.environ["MOCK_SYSTEMCTL_LOG"]
plan_file = os.environ["MOCK_SYSTEMCTL_PLAN"]

args = sys.argv[1:]
with open(log_file, "a", encoding="utf-8") as lf:
    lf.write(json.dumps(args) + "\\n")

if not args:
    sys.exit(2)

cmd = args[0]
if cmd == "is-active":
    quiet = "--quiet" in args[1:] or "-q" in args[1:]
    units = [a for a in args[1:] if not a.startswith("-")]
    if units != ["beyond2lte-bt-setup.service"]:
        sys.exit(2)
    with open(state_file, "r", encoding="utf-8") as sf:
        state = sf.read().strip()
    if not quiet:
        print(state)
    # Match systemd systemctl is-active exit codes: 0 for active/reloading, 3 otherwise.
    sys.exit(0 if state in ("active", "reloading") else 3)

if cmd == "restart":
    units = [a for a in args[1:] if not a.startswith("-")]
    if units != ["beyond2lte-bt-setup.service"]:
        sys.exit(2)
    with open(plan_file, "r", encoding="utf-8") as pf:
        plan = json.load(pf)
    if not plan:
        sys.exit(1)
    step = plan.pop(0)
    with open(plan_file, "w", encoding="utf-8") as pf:
        json.dump(plan, pf)
    with open(state_file, "w", encoding="utf-8") as sf:
        sf.write(step["new_state"])
    sys.exit(int(step["rc"]))

sys.exit(2)
"""


class TestRetryUnitsAndCondition(unittest.TestCase):
    def setUp(self):
        self.main_unit = parse_systemd_unit(MAIN_SERVICE_PATH)
        self.retry_service = parse_systemd_unit(RETRY_SERVICE_PATH)
        self.retry_timer = parse_systemd_unit(RETRY_TIMER_PATH)

    def _make_mock_env(self, tmpdir: str, initial_state: str, restart_plan: list):
        import json

        bin_dir = os.path.join(tmpdir, "bin")
        os.makedirs(bin_dir, exist_ok=True)
        mock_bin = os.path.join(bin_dir, "systemctl")
        with open(mock_bin, "w", encoding="utf-8") as fh:
            fh.write(MOCK_SYSTEMCTL_SCRIPT)
        os.chmod(mock_bin, os.stat(mock_bin).st_mode | stat.S_IXUSR)

        state_file = os.path.join(tmpdir, "state")
        log_file = os.path.join(tmpdir, "log.jsonl")
        plan_file = os.path.join(tmpdir, "plan.json")

        with open(state_file, "w", encoding="utf-8") as fh:
            fh.write(initial_state)
        open(log_file, "w", encoding="utf-8").close()
        with open(plan_file, "w", encoding="utf-8") as fh:
            json.dump(restart_plan, fh)

        env = os.environ.copy()
        env["PATH"] = f"{bin_dir}:{env.get('PATH', '/usr/bin:/bin')}"
        env["MOCK_SYSTEMCTL_STATE"] = state_file
        env["MOCK_SYSTEMCTL_LOG"] = log_file
        env["MOCK_SYSTEMCTL_PLAN"] = plan_file
        return mock_bin, env, state_file, log_file

    def _read_calls(self, log_file: str) -> list:
        import json

        calls = []
        with open(log_file, "r", encoding="utf-8") as fh:
            for line in fh:
                line = line.strip()
                if line:
                    calls.append(json.loads(line))
        return calls

    def _simulate_timer_tick(self, mock_bin: str, env: dict):
        """Run ExecCondition and (if rc == 0) ExecStart from the real unit file."""
        svc = self.retry_service["Service"]
        cond_argv = shlex.split(svc["ExecCondition"][0])
        cond_res = subprocess.run(cond_argv, env=env, capture_output=True, text=True)

        # systemd.service(5): ExecCondition exit 0 proceeds; 1..254 skips ExecStart cleanly.
        if cond_res.returncode != 0:
            self.assertGreaterEqual(cond_res.returncode, 1)
            self.assertLessEqual(cond_res.returncode, 254)
            return ("skipped", cond_res.returncode, None)

        start_argv = shlex.split(svc["ExecStart"][0])
        self.assertEqual(start_argv[0], "/usr/bin/systemctl")
        start_res = subprocess.run(
            [mock_bin] + start_argv[1:],
            env=env,
            capture_output=True,
            text=True,
        )
        return ("restarted", cond_res.returncode, start_res.returncode)

    def test_retry_timer_unit_directives(self):
        timer = self.retry_timer["Timer"]
        install = self.retry_timer["Install"]
        self.assertEqual(timer.get("OnBootSec"), ["7min"])
        self.assertEqual(timer.get("OnUnitActiveSec"), ["6min"])
        self.assertEqual(timer.get("Unit"), ["beyond2lte-bt-setup-retry.service"])
        self.assertEqual(install.get("WantedBy"), ["timers.target"])

    def test_retry_service_unit_directives(self):
        unit = self.retry_service["Unit"]
        svc = self.retry_service["Service"]
        self.assertNotIn("Install", self.retry_service)
        self.assertNotIn("Before", unit)
        self.assertEqual(unit.get("After"), ["beyond2lte-bt-setup.service"])
        self.assertEqual(
            unit.get("ConditionPathExists"),
            self.main_unit["Unit"].get("ConditionPathExists"),
        )
        self.assertEqual(
            unit.get("ConditionPathExistsGlob"),
            self.main_unit["Unit"].get("ConditionPathExistsGlob"),
        )
        self.assertEqual(svc.get("Type"), ["oneshot"])
        self.assertEqual(
            svc.get("ExecCondition"),
            ["/bin/sh -c '! systemctl is-active --quiet beyond2lte-bt-setup.service'"],
        )
        self.assertEqual(
            svc.get("ExecStart"),
            ["/usr/bin/systemctl restart beyond2lte-bt-setup.service"],
        )
        main_timeout = int(self.main_unit["Service"]["TimeoutStartSec"][0])
        retry_timeout = int(svc["TimeoutStartSec"][0])
        self.assertGreater(retry_timeout, main_timeout)

    def test_unit_files_no_raw_addresses_or_private_paths(self):
        for path in (RETRY_SERVICE_PATH, RETRY_TIMER_PATH):
            with open(path, "r", encoding="utf-8") as fh:
                content = fh.read()
            self.assertIsNone(MAC_RE.search(content), f"MAC leaked in {path}")
            self.assertNotIn("/home/", content, f"private path in {path}")

    def test_condition_skips_when_setup_active(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            mock_bin, env, _, log_file = self._make_mock_env(
                tmpdir,
                initial_state="active",
                restart_plan=[],
            )
            action, cond_rc, start_rc = self._simulate_timer_tick(mock_bin, env)
            self.assertEqual(action, "skipped")
            self.assertEqual(cond_rc, 1)
            self.assertIsNone(start_rc)
            self.assertEqual(
                self._read_calls(log_file),
                [["is-active", "--quiet", "beyond2lte-bt-setup.service"]],
            )

    def test_condition_triggers_restart_when_setup_failed(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            mock_bin, env, state_file, log_file = self._make_mock_env(
                tmpdir,
                initial_state="failed",
                restart_plan=[{"rc": 0, "new_state": "active"}],
            )
            action, cond_rc, start_rc = self._simulate_timer_tick(mock_bin, env)
            self.assertEqual(action, "restarted")
            self.assertEqual(cond_rc, 0)
            self.assertEqual(start_rc, 0)
            with open(state_file, "r", encoding="utf-8") as fh:
                self.assertEqual(fh.read().strip(), "active")
            self.assertEqual(
                self._read_calls(log_file),
                [
                    ["is-active", "--quiet", "beyond2lte-bt-setup.service"],
                    ["restart", "beyond2lte-bt-setup.service"],
                ],
            )

    def test_condition_triggers_restart_when_setup_inactive(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            mock_bin, env, _, log_file = self._make_mock_env(
                tmpdir,
                initial_state="inactive",
                restart_plan=[{"rc": 0, "new_state": "active"}],
            )
            action, cond_rc, start_rc = self._simulate_timer_tick(mock_bin, env)
            self.assertEqual(action, "restarted")
            self.assertEqual(cond_rc, 0)
            self.assertEqual(start_rc, 0)
            self.assertEqual(
                self._read_calls(log_file),
                [
                    ["is-active", "--quiet", "beyond2lte-bt-setup.service"],
                    ["restart", "beyond2lte-bt-setup.service"],
                ],
            )

    def test_multi_tick_recovery_then_noop(self):
        """Retry every tick while failed; stop restarting once setup becomes active."""
        with tempfile.TemporaryDirectory() as tmpdir:
            mock_bin, env, _, log_file = self._make_mock_env(
                tmpdir,
                initial_state="failed",
                restart_plan=[
                    {"rc": 1, "new_state": "failed"},
                    {"rc": 0, "new_state": "active"},
                ],
            )
            # Tick 1: failed -> restart runs and fails (still failed)
            self.assertEqual(
                self._simulate_timer_tick(mock_bin, env),
                ("restarted", 0, 1),
            )
            # Tick 2: still failed -> restart runs and succeeds (becomes active)
            self.assertEqual(
                self._simulate_timer_tick(mock_bin, env),
                ("restarted", 0, 0),
            )
            # Tick 3 & 4: active -> ExecCondition skips cleanly, no further restart
            self.assertEqual(
                self._simulate_timer_tick(mock_bin, env),
                ("skipped", 1, None),
            )
            self.assertEqual(
                self._simulate_timer_tick(mock_bin, env),
                ("skipped", 1, None),
            )
            calls = self._read_calls(log_file)
            restart_calls = [c for c in calls if c[0] == "restart"]
            self.assertEqual(len(restart_calls), 2)

    def test_first_boot_success_never_restarts(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            mock_bin, env, _, log_file = self._make_mock_env(
                tmpdir,
                initial_state="active",
                restart_plan=[],
            )
            for _ in range(3):
                self.assertEqual(
                    self._simulate_timer_tick(mock_bin, env),
                    ("skipped", 1, None),
                )
            calls = self._read_calls(log_file)
            self.assertEqual(len(calls), 3)
            self.assertTrue(all(c[0] == "is-active" for c in calls))

    def test_makefile_install_uninstall_cover_retry_units(self):
        with open(MAKEFILE_PATH, "r", encoding="utf-8") as fh:
            content = fh.read()
        for expected in (
            "test-s10-bt-retry.py",
            "beyond2lte-bt-setup-retry.service",
            "beyond2lte-bt-setup-retry.timer",
        ):
            self.assertIn(expected, content)


if __name__ == "__main__":
    unittest.main(verbosity=2)
