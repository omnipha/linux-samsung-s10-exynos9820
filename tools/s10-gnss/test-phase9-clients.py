#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Unit tests for Phase 9 Broadcom GPS HAL IPC and BCM47752 SSP sensor codecs."""
import importlib.util
import os
import struct
import subprocess
import tempfile
import unittest

THIS_DIR = os.path.dirname(os.path.abspath(__file__))


def load_module(name: str, filename: str):
    spec = importlib.util.spec_from_file_location(name, os.path.join(THIS_DIR, filename))
    mod = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(mod)
    return mod


gnss = load_module("s10_gnss_session", "s10-gnss-session.py")
ssp = load_module("s10_ssp_sensor", "s10-ssp-sensor.py")


class TestGnssHalIpcCodec(unittest.TestCase):
    def test_init_start_stop_framing(self):
        for fn, expected_id in (
            (gnss.build_init_cmd, 0x00),
            (gnss.build_start_cmd, 0x01),
            (gnss.build_stop_cmd, 0x02),
        ):
            pkt = fn()
            self.assertEqual(len(pkt), 20)
            tlen, m1, cat, m2, mid = struct.unpack("<IIiIi", pkt)
            self.assertEqual(tlen, 20)
            self.assertEqual(m1, gnss.IPC_TYPE_INT)
            self.assertEqual(cat, 0)
            self.assertEqual(m2, gnss.IPC_TYPE_INT)
            self.assertEqual(mid, expected_id)

    def test_set_position_mode_framing(self):
        pkt = gnss.build_set_position_mode_cmd(
            mode=0, recurrence=0, min_interval_ms=1000, low_power_mode=False
        )
        (tlen,) = struct.unpack_from("<I", pkt, 0)
        self.assertEqual(tlen, len(pkt))
        self.assertEqual(tlen, 92)

    def test_decode_nmea_callback(self):
        sentence = b"$GLGSV,1,1,01,69,,,33*6B\r\n"
        payload = (
            gnss.pack_bytes(struct.pack("<q", 1796065764136))
            + gnss.pack_int(len(sentence))
            + gnss.pack_bytes(sentence)
        )
        msg = gnss.pack_ipc_message(gnss.CAT_HAL_CB, gnss.CB_NMEA, payload)
        ev = gnss.decode_ipc_body(msg[4:])
        self.assertEqual(ev["type"], "nmea")
        self.assertEqual(ev["timestamp_ms"], 1796065764136)
        self.assertEqual(ev["sentence"], "$GLGSV,1,1,01,69,,,33*6B")

    def test_decode_gnss_sv_status(self):
        # 2064-byte GnssSvStatus with 1 GLONASS SV (slot 5, C/N0 33.4 dB-Hz)
        buf = bytearray(2064)
        struct.pack_into("<Qi", buf, 0, 2064, 1)
        struct.pack_into("<QhBxfffB", buf, 16, 32, 5, 3, 33.4, 1.0, 0.0, 0x08)
        msg = gnss.pack_ipc_message(
            gnss.CAT_HAL_CB, gnss.CB_GNSS_SV_STATUS, gnss.pack_bytes(bytes(buf))
        )
        ev = gnss.decode_ipc_body(msg[4:])
        self.assertEqual(ev["type"], "gnss_sv_status")
        self.assertEqual(ev["num_svs"], 1)
        self.assertEqual(ev["svs"][0]["constellation"], "GLO")
        self.assertEqual(ev["svs"][0]["svid"], 5)
        self.assertAlmostEqual(ev["svs"][0]["cn0_dbhz"], 33.4, places=1)


class TestSspSensorCodec(unittest.TestCase):
    def test_ssp_header_and_bbd_sensor_wrap(self):
        hdr = ssp.build_ssp_header(ssp.MSG2SSP_AP_WHOAMI, 1, ssp.AP2HUB_READ, 0)
        self.assertEqual(hdr, bytes.fromhex("0f0100000000000000"))
        wrapped = ssp.pack_bbd_sensor_pkt(hdr)
        self.assertEqual(wrapped, bytes.fromhex("09000f0100000000000000"))

    def test_unwrap_rpc_0x21_measured_vectors(self):
        # Live measured RPC 0x21 responses from SM-G975F BCM47752
        whoami = ssp.unwrap_rpc_sensor_response(bytes.fromhex("05000000010055"))
        self.assertEqual(whoami, bytes.fromhex("0000010055"))
        fw_rev = ssp.unwrap_rpc_sensor_response(bytes.fromhex("080000000400c0ca5001"))
        opts, length, rev = struct.unpack("<HHI", fw_rev)
        self.assertEqual((opts, length, rev), (0, 4, 22072000))
        scan = ssp.unwrap_rpc_sensor_response(
            bytes.fromhex("0c0000000800bff6073f770f0500")
        )
        opts, length, mask = struct.unpack("<HHQ", scan)
        self.assertEqual(opts, 0)
        self.assertEqual(length, 8)
        self.assertEqual(mask, 0x00050F773F07F6BF)
        self.assertEqual(bin(mask).count("1"), 34)

    def test_parse_measured_accel_and_gyro_bypass_frames(self):
        # Live measured accel sample (-1, -60, -4129) + gyro sample (-575, +555, -640)
        accel_pkt = bytes.fromhex("3700ffffc4ffdfef0000000000000000")
        gyro_pkt = bytes.fromhex("3701c1fdffff2b02000080fdffff0000000000000000")
        samples = ssp.parse_bypass_payload(accel_pkt + gyro_pkt)
        self.assertEqual(len(samples), 2)
        self.assertEqual(samples[0]["sensor"], "accelerometer")
        self.assertEqual(samples[0]["raw"], (-1, -60, -4129))
        self.assertEqual(samples[1]["sensor"], "gyroscope")
        self.assertEqual(samples[1]["raw_mdps"], (-575, 555, -640))


class TestSensorhubLauncher(unittest.TestCase):
    def test_write_config_only_generates_expected_lhd_conf(self):
        script = os.path.join(THIS_DIR, "s10-sensorhub.sh")
        with tempfile.TemporaryDirectory() as tmp:
            run_dir = os.path.join(tmp, "run")
            nv_dir = os.path.join(tmp, "nv")
            os.makedirs(nv_dir)
            env = dict(
                os.environ,
                S10_SENSORHUB_RUN=run_dir,
                S10_NV_DIR=nv_dir,
                S10_BBD_SPI="/sys/bus/spi/devices/spi17.0",
            )
            subprocess.run(["sh", script, "--write-config-only"], env=env, check=True)
            conf_path = os.path.join(run_dir, "lhd.conf")
            self.assertTrue(os.path.exists(conf_path))
            conf = open(conf_path, "r", encoding="utf-8").read()
            self.assertIn("LhePatch=/dev/bbd_patch\n", conf)
            self.assertIn("LheBbdPacket=/dev/ttyBCM\n", conf)
            self.assertIn("LheBbdSensor=/dev/bbd_sensor\n", conf)
            self.assertIn("LheSensorIpc=true\n", conf)
            self.assertIn(f"NvStorageDir={nv_dir}/\n", conf)
            self.assertIn("Log=JAVA\n", conf)


if __name__ == "__main__":
    unittest.main()
