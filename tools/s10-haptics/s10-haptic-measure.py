#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Objective FF_RUMBLE magnitude ladder measurement for beyond2lte haptics.

Plays a sequence of FF_RUMBLE effects via EVIOCSFF on /dev/input/event0
(max77693-haptic / MAX77705) and reads back PWM duty_cycle/period from
/sys/kernel/debug/pwm (non-pinctrl/non-gpio) and regulator state from
/sys/class/regulator/. No audio streams or GUI actions are triggered.

Issue #13: https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/13
"""

import argparse
import fcntl
import glob
import json
import os
import re
import struct
import sys
import time

DEFAULT_DEVICE = "/dev/input/event0"
PWM_DEBUGFS = "/sys/kernel/debug/pwm"
REGULATOR_GLOB = "/sys/class/regulator/regulator.*"

# Linux aarch64/x86_64 UAPI constants (include/uapi/linux/input.h)
EVIOCSFF = 0x40304580
EVIOCRMFF = 0x40044581
EVIOCGEFFECTS = 0x80044584
FF_RUMBLE = 0x50
EV_FF = 0x15

DEFAULT_MAGNITUDES = (0x1000, 0x2000, 0x4000, 0x8000, 0xC000, 0xFFFF)
DEFAULT_PERIOD_NS = 48828

PWM_RE = re.compile(
    r"pwm-1\s+\(haptic\s*\):\s*requested\s*\n"
    r"\s*requested configuration:\s*(enabled|disabled),\s*(\d+)/(\d+)\s*ns,\s*(\w+)\s+polarity",
    re.MULTILINE,
)


def expected_duty_ns(magnitude: int, period_ns: int = DEFAULT_PERIOD_NS, gain: int = 0xC000) -> int:
    """Mirror ff-memless.c + max77693-haptic.c duty_cycle calculation."""
    eff_mag = (magnitude * gain) // 0xFFFF
    pwm_duty = (period_ns * eff_mag) >> 16
    return (period_ns + pwm_duty) // 2


def parse_pwm_debugfs(text: str) -> dict:
    """Parse pwm-1 (haptic) requested configuration from /sys/kernel/debug/pwm."""
    match = PWM_RE.search(text)
    if not match:
        return {"readable": False}
    return {
        "readable": True,
        "enabled": match.group(1),
        "duty_ns": int(match.group(2)),
        "period_ns": int(match.group(3)),
        "polarity": match.group(4),
    }


def read_pwm(path: str = PWM_DEBUGFS) -> dict:
    try:
        with open(path, "r", encoding="utf-8") as fh:
            return parse_pwm_debugfs(fh.read())
    except OSError as exc:
        return {"readable": False, "error": str(exc)}


def find_haptic_regulator(target_name: str = "haptic") -> str | None:
    for reg_dir in sorted(glob.glob(REGULATOR_GLOB)):
        name_path = os.path.join(reg_dir, "name")
        try:
            with open(name_path, "r", encoding="utf-8") as fh:
                if fh.read().strip() == target_name:
                    return reg_dir
        except OSError:
            continue
    return None


def read_regulator(reg_dir: str | None) -> dict:
    if not reg_dir:
        return {"readable": False}
    try:
        with open(os.path.join(reg_dir, "name"), "r", encoding="utf-8") as fh:
            name = fh.read().strip()
        with open(os.path.join(reg_dir, "state"), "r", encoding="utf-8") as fh:
            state = fh.read().strip()
        with open(os.path.join(reg_dir, "microvolts"), "r", encoding="utf-8") as fh:
            microvolts = int(fh.read().strip())
        return {
            "readable": True,
            "path": reg_dir,
            "name": name,
            "state": state,
            "microvolts": microvolts,
        }
    except OSError as exc:
        return {"readable": False, "error": str(exc)}


def make_rumble_effect(magnitude: int, length_ms: int, effect_id: int = -1) -> bytearray:
    """Pack struct ff_effect (48 bytes on 64-bit Linux) for FF_RUMBLE."""
    return bytearray(
        struct.pack(
            "<HhHHHHHHHH28s",
            FF_RUMBLE,
            effect_id,
            0,
            0,
            0,
            length_ms,
            0,
            0,
            magnitude,
            0,
            b"\x00" * 28,
        )
    )


def make_input_event(ev_type: int, code: int, value: int) -> bytes:
    """Pack struct input_event (24 bytes on 64-bit Linux)."""
    return struct.pack("<qqHHi", 0, 0, ev_type, code, value)


def run_sweep(device: str, magnitudes: tuple[int, ...], runs: int, duration_ms: int) -> dict:
    reg_dir = find_haptic_regulator("haptic")
    baseline_pwm = read_pwm()
    baseline_reg = read_regulator(reg_dir)

    fd = os.open(device, os.O_RDWR)
    try:
        geff_buf = bytearray(4)
        fcntl.ioctl(fd, EVIOCGEFFECTS, geff_buf, True)
        max_effects = struct.unpack("<i", geff_buf)[0]

        results = []
        for mag in magnitudes:
            step_runs = []
            for run_idx in range(1, runs + 1):
                eff = make_rumble_effect(mag, duration_ms, -1)
                rc_upload = fcntl.ioctl(fd, EVIOCSFF, eff, True)
                eff_id = struct.unpack_from("<h", eff, 2)[0]

                t0 = time.monotonic()
                os.write(fd, make_input_event(EV_FF, eff_id, 1))

                time.sleep(min(0.15, (duration_ms / 1000.0) * 0.375))
                mid_ms = round((time.monotonic() - t0) * 1000.0, 1)
                mid_pwm = read_pwm()
                mid_reg = read_regulator(reg_dir)

                remaining = (duration_ms / 1000.0) + 0.15 - (time.monotonic() - t0)
                if remaining > 0:
                    time.sleep(remaining)
                post_ms = round((time.monotonic() - t0) * 1000.0, 1)
                post_pwm = read_pwm()
                post_reg = read_regulator(reg_dir)

                rc_rm = fcntl.ioctl(fd, EVIOCRMFF, eff_id)
                step_runs.append(
                    {
                        "run": run_idx,
                        "eviocsff_rc": rc_upload,
                        "effect_id": eff_id,
                        "eviocrmff_rc": rc_rm,
                        "mid_ms": mid_ms,
                        "mid_pwm": mid_pwm,
                        "mid_reg": mid_reg,
                        "post_ms": post_ms,
                        "post_pwm": post_pwm,
                        "post_reg": post_reg,
                    }
                )
                time.sleep(0.15)

            duties = [
                r["mid_pwm"]["duty_ns"]
                for r in step_runs
                if r["mid_pwm"].get("readable") and "duty_ns" in r["mid_pwm"]
            ]
            summary = {
                "magnitude_hex": f"0x{mag:04x}",
                "magnitude_dec": mag,
                "duty_mean_ns": (sum(duties) / len(duties)) if duties else None,
                "duty_span_ns": (max(duties) - min(duties)) if duties else None,
                "runs": step_runs,
            }
            results.append(summary)
    finally:
        os.close(fd)

    return {
        "device": device,
        "duration_ms": duration_ms,
        "runs_per_magnitude": runs,
        "max_effects": max_effects,
        "baseline_pwm": baseline_pwm,
        "baseline_reg": baseline_reg,
        "results": results,
    }


def self_test() -> int:
    """Offline verification of struct packing, PWM parser, and duty formula."""
    eff = make_rumble_effect(0x4000, 400, -1)
    assert len(eff) == 48, f"unexpected ff_effect size: {len(eff)}"
    assert struct.unpack_from("<Hh", eff, 0) == (FF_RUMBLE, -1)
    assert struct.unpack_from("<HH", eff, 16) == (0x4000, 0)
    ev = make_input_event(EV_FF, 0, 1)
    assert len(ev) == 24, f"unexpected input_event size: {len(ev)}"

    sample_pwm = (
        "0: platform/10510000.pwm, npwm: 5\n"
        " pwm-1   (haptic              ): requested\n"
        "  requested configuration: enabled, 28991/48828 ns, normal polarity\n"
        "  actual configuration: read out error: -EOPNOTSUPP\n"
    )
    parsed = parse_pwm_debugfs(sample_pwm)
    assert parsed == {
        "readable": True,
        "enabled": "enabled",
        "duty_ns": 28991,
        "period_ns": 48828,
        "polarity": "normal",
    }, parsed

    expected_75pct = {
        0x1000: 25558,
        0x2000: 26702,
        0x4000: 28991,
        0x8000: 33569,
        0xC000: 38146,
        0xFFFF: 42724,
    }
    for mag, want in expected_75pct.items():
        got = expected_duty_ns(mag, DEFAULT_PERIOD_NS, 0xC000)
        assert got == want, f"0x{mag:04x}: got {got}, expected {want}"

    print("SELF_TEST_OK")
    return 0


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Measure beyond2lte FF_RUMBLE magnitude ladder via EVIOCSFF."
    )
    parser.add_argument("--device", default=DEFAULT_DEVICE, help="Input event device (default: /dev/input/event0)")
    parser.add_argument("--runs", type=int, default=3, help="Runs per magnitude (default: 3)")
    parser.add_argument("--duration-ms", type=int, default=400, help="Effect duration in ms (default: 400)")
    parser.add_argument(
        "--magnitudes",
        default=",".join(f"0x{m:04x}" for m in DEFAULT_MAGNITUDES),
        help="Comma-separated hex or decimal magnitudes",
    )
    parser.add_argument("--self-test", action="store_true", help="Run offline self-test without touching hardware")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv if argv is not None else sys.argv[1:])
    if args.self_test:
        return self_test()
    mags = tuple(int(tok.strip(), 0) for tok in args.magnitudes.split(",") if tok.strip())
    report = run_sweep(args.device, mags, args.runs, args.duration_ms)
    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
