#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Unit tests for Phase 9 Broadcom GPS HAL IPC and BCM47752 SSP sensor codecs."""
import importlib.util
import os
import struct
import unittest

THIS_DIR = os.path.dirname(os.path.abspath(__file__))


def load_module(name: str, filename: str):
    spec = importlib.util.spec_from_file_location(name, os.path.join(THIS_DIR, filename))
    mod = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(mod)
    return mod


gnss = load_module("s10_gnss_session", "s10-gnss-session.py")
geoclue_bridge = load_module("s10_gnss_geoclue", "s10-gnss-geoclue.py")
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


class TestGeoClueNmeaBridge(unittest.TestCase):
    def test_standard_nmea_filter(self):
        self.assertTrue(geoclue_bridge.is_standard_nmea("$GPGGA,000001.00,,,,,0,00,999.9,,M,,M,,*67"))
        self.assertTrue(geoclue_bridge.is_standard_nmea("$GPRMC,000001.00,V,,,,,,,,,,N*7C"))
        self.assertTrue(geoclue_bridge.is_standard_nmea("$GLGSV,1,1,01,69,,,33*6B"))
        self.assertFalse(geoclue_bridge.is_standard_nmea("$PGLOR,0,RID,4755,108,20,22,545215*3F"))
        self.assertFalse(geoclue_bridge.is_standard_nmea("GARBAGE"))

    def test_bridge_broadcasts_and_stops_on_disconnect(self):
        import socket
        import tempfile
        import time

        with tempfile.TemporaryDirectory() as tmp:
            sock_path = os.path.join(tmp, "gps-share.sock")
            bridge = geoclue_bridge.GnssNmeaBridge(
                nv_dir=tmp,
                socket_path=sock_path,
                stop_grace_s=0.0,
                min_session_s=0.0,
            )
            r_cmd, w_cmd = os.pipe()
            r_jni, w_jni = os.pipe()
            os.set_blocking(r_cmd, False)
            os.set_blocking(r_jni, False)
            bridge.start_server()
            try:
                client = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                client.connect(sock_path)
                client.settimeout(1.0)
                bridge.step(timeout=0.05)
                self.assertEqual(len(bridge.clients), 1)

                # Attach mock HAL pipes directly to verify forwarding + gps_stop on disconnect.
                bridge.fd_w = w_cmd
                bridge.fd_r = r_jni
                bridge.gnss_active = True
                bridge.sel.register(r_jni, 1, data="gnss_rx")

                for line in (
                    b"$PGLOR,0,RID,4755*3F\r\n",
                    b"$GPGGA,000001.00,,,,,0,00,999.9,,M,,M,,*67\r\n",
                ):
                    payload = (
                        gnss.pack_bytes(struct.pack("<q", 1796065764136))
                        + gnss.pack_int(len(line))
                        + gnss.pack_bytes(line)
                    )
                    os.write(w_jni, gnss.pack_ipc_message(gnss.CAT_HAL_CB, gnss.CB_NMEA, payload))

                bridge.step(timeout=0.05)
                got = client.recv(256)
                self.assertEqual(got, b"$GPGGA,000001.00,,,,,0,00,999.9,,M,,M,,*67\r\n")

                client.close()
                time.sleep(0.02)
                bridge.step(timeout=0.05)
                self.assertEqual(len(bridge.clients), 0)
                self.assertIsNotNone(bridge.fd_r)
                self.assertFalse(bridge.gnss_active)
                self.assertEqual(os.read(r_cmd, 64), gnss.build_stop_cmd())

                # Reconnecting a second client reuses the open pipe and sends gps_start.
                client2 = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                client2.connect(sock_path)
                bridge.step(timeout=0.05)
                self.assertTrue(bridge.gnss_active)
                self.assertEqual(os.read(r_cmd, 64), gnss.build_start_cmd())
                client2.close()
            finally:
                bridge.close()
                for fd in (r_cmd, w_jni):
                    try:
                        os.close(fd)
                    except OSError:
                        pass

    def test_deferred_stop_holdover_reconnect_and_eof_recovery(self):
        import socket
        import tempfile
        import time

        with tempfile.TemporaryDirectory() as tmp:
            sock_path = os.path.join(tmp, "gps-share.sock")
            bridge = geoclue_bridge.GnssNmeaBridge(
                nv_dir=tmp,
                socket_path=sock_path,
                stop_grace_s=0.08,
                min_session_s=0.12,
                startup_timeout_s=5.0,
            )
            r_cmd, w_cmd = os.pipe()
            r_jni, w_jni = os.pipe()
            os.set_blocking(r_cmd, False)
            os.set_blocking(r_jni, False)
            bridge.start_server()
            try:
                bridge.fd_w = w_cmd
                bridge.fd_r = r_jni
                bridge.sel.register(r_jni, 1, data="gnss_rx")

                client1 = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                client1.connect(sock_path)
                bridge.step(timeout=0.02)
                self.assertTrue(bridge.gnss_active)
                self.assertEqual(os.read(r_cmd, 64), gnss.build_start_cmd())

                # Disconnect before any IPC rx arrives: bridge must hold session open.
                client1.close()
                bridge.step(timeout=0.02)
                time.sleep(0.15)
                bridge.step(timeout=0.02)
                self.assertTrue(bridge.gnss_active)
                self.assertIsNone(bridge.first_rx_at)
                with self.assertRaises(BlockingIOError):
                    os.read(r_cmd, 64)

                # Non-NMEA status/PGLOR frames must not unblock min_session_s before real NMEA arrives.
                status_payload = gnss.pack_bytes(struct.pack("<QH", 16, 3))
                os.write(w_jni, gnss.pack_ipc_message(gnss.CAT_HAL_CB, gnss.CB_STATUS, status_payload))
                pglor_line = b"$PGLOR,0,RID,4755,108,20,22,545215*3F\r\n"
                pglor_payload = (
                    gnss.pack_bytes(struct.pack("<q", 1796065764135))
                    + gnss.pack_int(len(pglor_line))
                    + gnss.pack_bytes(pglor_line)
                )
                os.write(w_jni, gnss.pack_ipc_message(gnss.CAT_HAL_CB, gnss.CB_NMEA, pglor_payload))
                bridge.step(timeout=0.02)
                self.assertIsNone(bridge.first_rx_at)

                # First standard NMEA frame arrives (unblocking min_session_s timer).
                line = b"$GPGGA,000001.00,,,,,0,00,999.9,,M,,M,,*67\r\n"
                payload = (
                    gnss.pack_bytes(struct.pack("<q", 1796065764136))
                    + gnss.pack_int(len(line))
                    + gnss.pack_bytes(line)
                )
                os.write(w_jni, gnss.pack_ipc_message(gnss.CAT_HAL_CB, gnss.CB_NMEA, payload))
                bridge.step(timeout=0.02)
                self.assertIsNotNone(bridge.first_rx_at)

                # Reconnect during holdover cancels pending stop without extra gps_start.
                client2 = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                client2.connect(sock_path)
                bridge.step(timeout=0.02)
                self.assertIsNone(bridge.last_client_left_at)
                with self.assertRaises(BlockingIOError):
                    os.read(r_cmd, 64)

                # Once client2 leaves and holdover expires, gps_stop is sent.
                client2.close()
                bridge.step(timeout=0.02)
                time.sleep(0.16)
                bridge.step(timeout=0.02)
                self.assertFalse(bridge.gnss_active)
                self.assertEqual(os.read(r_cmd, 64), gnss.build_stop_cmd())

                # Peer closing .to_jni clears pipes cleanly while keeping listener alive.
                os.close(w_jni)
                w_jni = -1
                bridge.step(timeout=0.02)
                self.assertIsNone(bridge.fd_r)
                self.assertIsNone(bridge.fd_w)
                self.assertIsNotNone(bridge.server)
                self.assertTrue(os.path.exists(sock_path))
            finally:
                bridge.close()
                for fd in (r_cmd, w_jni):
                    if fd >= 0:
                        try:
                            os.close(fd)
                        except OSError:
                            pass

    def test_next_step_timeout_idle_retry_and_holdover_deadlines(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            bridge = geoclue_bridge.GnssNmeaBridge(
                nv_dir=tmp,
                socket_path=os.path.join(tmp, "gps-share.sock"),
                stop_grace_s=5.0,
                min_session_s=5.0,
                startup_timeout_s=30.0,
            )
            try:
                self.assertIsNone(bridge._next_step_timeout(now=100.0))

                # Waiting for gpsd pipes while client is connected uses 1.0 s retry deadline.
                bridge.clients[99] = None  # type: ignore[assignment]
                bridge.last_connect_attempt = 100.0
                self.assertAlmostEqual(
                    bridge._next_step_timeout(now=100.25), 0.751, places=3
                )

                # Pipes open and client connected: block on pipe/socket fds with no timer.
                bridge.fd_r = 98
                self.assertIsNone(bridge._next_step_timeout(now=100.25))

                # Disconnected before first NMEA: wait for startup_timeout_s.
                bridge.clients.clear()
                bridge.gnss_active = True
                bridge.session_started_at = 100.0
                bridge.last_client_left_at = 101.0
                self.assertAlmostEqual(
                    bridge._next_step_timeout(now=102.0), 28.001, places=3
                )

                # After first NMEA: wait for max(stop_grace_s, min_session_s).
                bridge.first_rx_at = 103.0
                bridge.last_client_left_at = 104.0
                self.assertAlmostEqual(
                    bridge._next_step_timeout(now=104.5), 4.501, places=3
                )

                bridge.request_stop()
                self.assertEqual(bridge._next_step_timeout(now=104.5), 0.0)
            finally:
                bridge.clients.clear()
                bridge.fd_r = None
                bridge.gnss_active = False
                bridge.close()

    def test_idle_step_blocks_until_request_stop_and_single_step_holdover(self):
        import socket
        import tempfile
        import threading
        import time

        with tempfile.TemporaryDirectory() as tmp:
            sock_path = os.path.join(tmp, "gps-share.sock")
            bridge = geoclue_bridge.GnssNmeaBridge(
                nv_dir=tmp,
                socket_path=sock_path,
                stop_grace_s=0.05,
                min_session_s=0.05,
                startup_timeout_s=1.0,
            )
            r_cmd, w_cmd = os.pipe()
            r_jni, w_jni = os.pipe()
            os.set_blocking(r_cmd, False)
            os.set_blocking(r_jni, False)
            bridge.start_server()
            try:
                # 1. Verify holdover stop fires on a single step() call with timeout=None.
                bridge.fd_w = w_cmd
                bridge.fd_r = r_jni
                bridge.sel.register(r_jni, 1, data="gnss_rx")

                client = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                client.connect(sock_path)
                bridge.step(timeout=0.05)
                self.assertTrue(bridge.gnss_active)
                self.assertEqual(os.read(r_cmd, 64), gnss.build_start_cmd())

                line = b"$GPGGA,000001.00,,,,,0,00,999.9,,M,,M,,*67\r\n"
                payload = (
                    gnss.pack_bytes(struct.pack("<q", 1796065764136))
                    + gnss.pack_int(len(line))
                    + gnss.pack_bytes(line)
                )
                os.write(w_jni, gnss.pack_ipc_message(gnss.CAT_HAL_CB, gnss.CB_NMEA, payload))
                bridge.step(timeout=0.05)
                self.assertIsNotNone(bridge.first_rx_at)

                client.close()
                bridge.step(timeout=0.05)
                self.assertTrue(bridge.gnss_active)

                # Blocking step() (timeout=None) wakes at holdover deadline and sends gps_stop.
                bridge.step()
                self.assertFalse(bridge.gnss_active)
                self.assertEqual(os.read(r_cmd, 64), gnss.build_stop_cmd())

                # 2. Verify idle step() blocks with no wakeup until request_stop().
                def _run_loop() -> None:
                    while bridge.running:
                        bridge.step()

                th = threading.Thread(target=_run_loop, daemon=True)
                th.start()
                time.sleep(0.05)
                self.assertTrue(th.is_alive())
                t0 = time.monotonic()
                bridge.request_stop()
                th.join(timeout=0.5)
                self.assertFalse(th.is_alive())
                self.assertLess(time.monotonic() - t0, 0.25)
            finally:
                bridge.close()
                for fd in (r_cmd, w_jni):
                    try:
                        os.close(fd)
                    except OSError:
                        pass


class TestGpsdXmlConfig(unittest.TestCase):
    def test_write_config_only_disables_rild(self):
        import subprocess
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            android_root = os.path.join(tmp, "android")
            linker_dir = os.path.join(android_root, "system/system/apex/com.android.runtime/bin")
            vendor_dir = os.path.join(android_root, "vendor")
            bbd_dir = os.path.join(tmp, "bbd")
            run_dir = os.path.join(tmp, "run")
            nv_dir = os.path.join(run_dir, "nv")
            os.makedirs(linker_dir)
            os.makedirs(vendor_dir)
            os.makedirs(bbd_dir)
            os.makedirs(nv_dir)
            for exe in (os.path.join(linker_dir, "linker64"), os.path.join(vendor_dir, "gpsd")):
                with open(exe, "w") as f:
                    f.write("#!/bin/sh\nexit 0\n")
                os.chmod(exe, 0o755)
            with open(os.path.join(bbd_dir, "bbd_control"), "w") as f:
                f.write("esw_ready=1\n")
            os.mkfifo(os.path.join(nv_dir, ".pipe.gpsd_to_lhd.to_server"), 0o660)

            env = os.environ.copy()
            env.update(
                S10_ANDROID_ROOT=android_root,
                S10_BBD_SPI=bbd_dir,
                S10_SENSORHUB_RUN=run_dir,
                S10_NV_DIR=nv_dir,
                S10_LHD_WAIT_SEC="1",
            )
            script = os.path.join(THIS_DIR, "s10-gnss-gpsd.sh")
            subprocess.run(["sh", script, "--write-config-only"], env=env, check=True)
            with open(os.path.join(run_dir, "gps.xml")) as f:
                xml = f.read()
            self.assertIn('RILEnabled="false"', xml)


class TestLhdLibpropShim(unittest.TestCase):
    def test_shim_exports_and_return_values(self):
        import ctypes
        import subprocess
        import tempfile

        src = os.path.join(THIS_DIR, "lhd-libpropshim.c")
        with tempfile.TemporaryDirectory() as tmp:
            so_path = os.path.join(tmp, "lhd-libpropshim.so")
            subprocess.run(
                [
                    os.environ.get("CC", "cc"),
                    "-shared",
                    "-fPIC",
                    "-nostdlib",
                    "-O2",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-o",
                    so_path,
                    src,
                ],
                check=True,
            )
            needed = subprocess.check_output(["readelf", "-d", so_path], text=True)
            self.assertNotIn("NEEDED", needed)

            lib = ctypes.CDLL(so_path)
            lib.acquire_wake_lock.argtypes = [ctypes.c_int, ctypes.c_char_p]
            lib.acquire_wake_lock.restype = ctypes.c_int
            lib.release_wake_lock.argtypes = [ctypes.c_char_p]
            lib.release_wake_lock.restype = ctypes.c_int
            self.assertEqual(lib.acquire_wake_lock(1, b"geo"), 0)
            self.assertEqual(lib.release_wake_lock(b"geo"), 0)

            wait_prop = getattr(
                lib,
                "_ZN7android4base15WaitForPropertyERKNSt3__112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEES9_NS1_6chrono8durationIxNS1_5ratioILl1ELl1000EEEEE",
            )
            wait_prop.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_longlong]
            wait_prop.restype = ctypes.c_bool
            self.assertTrue(wait_prop(None, None, 1000))

            wait_create = getattr(
                lib,
                "_ZN7android4base23WaitForPropertyCreationERKNSt3__112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEENS1_6chrono8durationIxNS1_5ratioILl1ELl1000EEEEE",
            )
            wait_create.argtypes = [ctypes.c_void_p, ctypes.c_longlong]
            wait_create.restype = ctypes.c_bool
            self.assertTrue(wait_create(None, 1000))


class TestSensorhubShutdownUnit(unittest.TestCase):
    def test_sensorhub_service_stops_cleanly_with_lhd_stop(self):
        unit_path = os.path.join(THIS_DIR, "s10-sensorhub.service")
        with open(unit_path) as f:
            unit = f.read()
        self.assertIn('printf "LHD:STOP" > /dev/bbd_control', unit)
        self.assertIn('kill -KILL "$MAINPID"', unit)
        self.assertIn("gps_pwr_en", unit)
        self.assertIn("KillSignal=SIGKILL", unit)
        self.assertIn("SuccessExitStatus=SIGKILL", unit)

    def test_sensorhub_sh_write_config_only(self):
        import subprocess
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            bbd_dir = os.path.join(tmp, "bbd")
            run_dir = os.path.join(tmp, "run")
            os.makedirs(bbd_dir)
            script = os.path.join(THIS_DIR, "s10-sensorhub.sh")
            env = os.environ.copy()
            env.update(
                S10_BBD_SPI=bbd_dir,
                S10_SENSORHUB_RUN=run_dir,
                S10_NV_DIR=os.path.join(run_dir, "nv"),
            )
            subprocess.run(["sh", script, "--write-config-only"], env=env, check=True)
            with open(os.path.join(run_dir, "lhd.conf")) as f:
                conf = f.read()
            self.assertIn("LheBbdControl=/dev/bbd_control", conf)


if __name__ == "__main__":
    unittest.main()
