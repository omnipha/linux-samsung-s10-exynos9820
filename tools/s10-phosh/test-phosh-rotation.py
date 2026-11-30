#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Unit tests for tools/s10-phosh/s10-phosh-rotation."""

import importlib.machinery
import importlib.util
import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

SCRIPT_PATH = Path(__file__).resolve().parent / "s10-phosh-rotation"
loader = importlib.machinery.SourceFileLoader("s10_phosh_rotation", str(SCRIPT_PATH))
spec = importlib.util.spec_from_loader("s10_phosh_rotation", loader)
assert spec is not None
mod = importlib.util.module_from_spec(spec)
loader.exec_module(mod)


SAMPLE_WLR_RANDR_SIMPLEDRM = """\
Unknown-1 "(null) (null) (Unknown-1)"
  Physical size: 70x147 mm
  Enabled: yes
  Modes:
    1440x3040 px, 60.000000 Hz (preferred, current)
  Position: 0,0
  Transform: normal
  Scale: 3.000000
  Adaptive Sync: disabled
"""

SAMPLE_WLR_RANDR_MULTI = """\
HDMI-A-1 "External Monitor"
  Physical size: 530x300 mm
  Enabled: yes
  Modes:
    1920x1080 px, 60.000000 Hz (preferred, current)
  Position: 480,0
  Transform: normal
  Scale: 1.000000
DSI-1 "Samsung S6E3HA9 (DSI-1)"
  Physical size: 70x148 mm
  Enabled: yes
  Modes:
    1440x3040 px, 60.000000 Hz (preferred, current)
  Position: 0,0
  Transform: 90
  Scale: 3.000000
"""

SAMPLE_PHOC_OUTPUTS_STATES = """\
(null) (null) (Unknown-1)
-------------------------
      Enabled: yes
         Mode: 1440x3040@60.00
        Scale: 3.000000
    Transform: 270
"""


class TestParsersAndSelection(unittest.TestCase):
    def test_parse_wlr_randr_simpledrm(self):
        outputs = mod.parse_wlr_randr(SAMPLE_WLR_RANDR_SIMPLEDRM)
        self.assertEqual(len(outputs), 1)
        out = outputs[0]
        self.assertEqual(out["name"], "Unknown-1")
        self.assertEqual(out["description"], "(null) (null) (Unknown-1)")
        self.assertTrue(out["enabled"])
        self.assertEqual(out["transform"], "normal")
        self.assertEqual(out["scale"], 3.0)
        self.assertEqual(out["physical_size"], "70x147 mm")
        self.assertIn("1440x3040", out["current_mode"])

    def test_select_internal_prefers_dsi1(self):
        outputs = mod.parse_wlr_randr(SAMPLE_WLR_RANDR_MULTI)
        selected = mod.select_internal_output(outputs)
        self.assertEqual(selected["name"], "DSI-1")
        self.assertEqual(selected["transform"], "90")

    def test_select_explicit_missing_raises(self):
        outputs = mod.parse_wlr_randr(SAMPLE_WLR_RANDR_SIMPLEDRM)
        with self.assertRaises(RuntimeError):
            mod.select_internal_output(outputs, explicit_name="DSI-1")

    def test_parse_phoc_outputs_states(self):
        parsed = mod.parse_phoc_outputs_states(SAMPLE_PHOC_OUTPUTS_STATES)
        self.assertEqual(parsed["enabled"], "yes")
        self.assertEqual(parsed["mode"], "1440x3040@60.00")
        self.assertEqual(parsed["scale"], "3.000000")
        self.assertEqual(parsed["transform"], "270")


class TestConfigAndDpms(unittest.TestCase):
    def test_save_and_load_config_roundtrip(self):
        with tempfile.TemporaryDirectory() as tmp:
            cfg_path = Path(tmp) / "phosh" / "rotation.conf"
            mod.save_rotation_config("90", scale=3.0, output="Unknown-1", path=cfg_path)
            loaded = mod.load_rotation_config(cfg_path)
            self.assertEqual(
                loaded,
                {"transform": "90", "scale": 3.0, "output": "Unknown-1"},
            )

    def test_invalid_transform_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            cfg_path = Path(tmp) / "rotation.conf"
            with self.assertRaises(ValueError):
                mod.save_rotation_config("45", path=cfg_path)
            cfg_path.write_text(json.dumps({"transform": "flipped"}), encoding="utf-8")
            with self.assertRaises(ValueError):
                mod.load_rotation_config(cfg_path)

    def test_check_drm_dpms_on_and_off(self):
        with tempfile.TemporaryDirectory() as tmp:
            conn = Path(tmp) / "card0-Unknown-1"
            conn.mkdir()
            (conn / "status").write_text("connected\n", encoding="utf-8")
            (conn / "dpms").write_text("On\n", encoding="utf-8")
            ok, _ = mod.check_drm_dpms_on("Unknown-1", drm_root=tmp)
            self.assertTrue(ok)

            (conn / "dpms").write_text("Off\n", encoding="utf-8")
            ok, msg = mod.check_drm_dpms_on("Unknown-1", drm_root=tmp)
            self.assertFalse(ok)
            self.assertIn("Off", msg)


class TestCalibrationMatrices(unittest.TestCase):
    def test_all_four_matrices_map_unit_square_corners(self):
        # Verify each matrix is an exact bijection of the unit square corners
        # [0, 1] x [0, 1] with determinant +1 (pure rotation, no reflection).
        corners = [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)]
        for transform, mat in mod.STATIC_CALIBRATION_MATRICES.items():
            vals = [float(v) for v in mat.split()]
            det = vals[0] * vals[4] - vals[1] * vals[3]
            self.assertAlmostEqual(det, 1.0, msg=f"non-rotation det for {transform}")
            mapped = [mod.apply_affine_matrix(mat, x, y) for x, y in corners]
            self.assertEqual(set(mapped), set(corners), msg=f"bad corner map for {transform}")

        # Verify specific expected mappings:
        # normal (0 deg): top-left (0,0) -> (0,0)
        self.assertEqual(mod.apply_affine_matrix(mod.STATIC_CALIBRATION_MATRICES["normal"], 0, 0), (0.0, 0.0))
        # 180 deg: top-left (0,0) -> bottom-right (1,1)
        self.assertEqual(mod.apply_affine_matrix(mod.STATIC_CALIBRATION_MATRICES["180"], 0, 0), (1.0, 1.0))
        # 90 deg CCW: top-left (0,0) -> bottom-left (0,1)
        self.assertEqual(mod.apply_affine_matrix(mod.STATIC_CALIBRATION_MATRICES["90"], 0, 0), (0.0, 1.0))
        # 270 deg CCW (90 CW): top-left (0,0) -> top-right (1,0)
        self.assertEqual(mod.apply_affine_matrix(mod.STATIC_CALIBRATION_MATRICES["270"], 0, 0), (1.0, 0.0))


class TestCommands(unittest.TestCase):
    def test_apply_handles_connector_rename_unknown1_to_dsi1(self):
        with tempfile.TemporaryDirectory() as tmp:
            cfg_path = Path(tmp) / "rotation.conf"
            mod.save_rotation_config("270", scale=3.0, output="Unknown-1", path=cfg_path)

            dsi_outputs_before = mod.parse_wlr_randr(SAMPLE_WLR_RANDR_MULTI)
            dsi_outputs_after = mod.parse_wlr_randr(
                SAMPLE_WLR_RANDR_MULTI.replace("Transform: 90", "Transform: 270")
            )

            with (
                mock.patch.object(mod, "query_wlr_randr", side_effect=[dsi_outputs_before, dsi_outputs_after]),
                mock.patch.object(mod, "check_drm_dpms_on", return_value=(True, "ok")),
                mock.patch.object(mod, "run_cmd") as mock_run,
                mock.patch.object(mod.time, "sleep"),
            ):
                rc = mod.main(["--config", str(cfg_path), "apply"])
                self.assertEqual(rc, 0)
                mock_run.assert_called_once()
                argv = mock_run.call_args[0][0]
                self.assertEqual(
                    argv,
                    ["wlr-randr", "--output", "DSI-1", "--transform", "270", "--scale", "3"],
                )

    def test_verify_always_restores_normal_on_interrupt(self):
        applied = []

        def fake_apply(output_name, transform, env, scale=None, skip_dpms_check=False):
            applied.append(transform)
            if transform == "180":
                raise KeyboardInterrupt()
            return {"name": output_name, "transform": transform, "scale": 3.0}

        with (
            mock.patch.object(
                mod, "query_wlr_randr", return_value=mod.parse_wlr_randr(SAMPLE_WLR_RANDR_SIMPLEDRM)
            ),
            mock.patch.object(mod, "apply_transform", side_effect=fake_apply),
            mock.patch.object(mod, "query_phoc_state", return_value={"transform": "90"}),
        ):
            with self.assertRaises(KeyboardInterrupt):
                mod.main(["verify"])
            self.assertEqual(applied, ["90", "180", "normal"])


if __name__ == "__main__":
    unittest.main()
