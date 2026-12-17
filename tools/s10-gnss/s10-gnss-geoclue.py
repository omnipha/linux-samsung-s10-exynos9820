#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""On-demand Broadcom gpsd HAL IPC -> GeoClue network-nmea Unix socket bridge.

Listens on /run/gps-share.sock (or --socket). When at least one client (such as
geoclue's [network-nmea] source) connects, opens the gpsd HAL pipes, starts a
1-Hz STANDALONE GNSS session, and forwards standard NMEA sentences. When the
last client disconnects, stops the GNSS session so the BCM47752 core sleeps.
"""
from __future__ import annotations

import argparse
import errno
import importlib.util
import os
import selectors
import signal
import socket
import struct
import sys
import time
from typing import Any

DEFAULT_NV_DIR = "/run/s10-sensorhub/nv"
DEFAULT_SOCKET_PATH = "/run/gps-share.sock"
STANDARD_NMEA_PREFIXES = ("$GP", "$GN", "$GL", "$GA", "$BD", "$GB", "$QZ", "$GI")


def _load_session_module():
    here = os.path.dirname(os.path.abspath(__file__))
    for name in ("s10-gnss-session.py", "s10-gnss-session"):
        candidate = os.path.join(here, name)
        if os.path.exists(candidate):
            spec = importlib.util.spec_from_file_location("s10_gnss_session", candidate)
            assert spec is not None and spec.loader is not None
            mod = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(mod)
            return mod
    raise FileNotFoundError("s10-gnss-session(.py) not found beside s10-gnss-geoclue")


_session = _load_session_module()


def is_standard_nmea(sentence: str) -> bool:
    return sentence.startswith(STANDARD_NMEA_PREFIXES) and "*" in sentence


class GnssNmeaBridge:
    def __init__(
        self,
        nv_dir: str = DEFAULT_NV_DIR,
        socket_path: str = DEFAULT_SOCKET_PATH,
        interval_ms: int = 1000,
        stop_grace_s: float = 5.0,
        min_session_s: float = 5.0,
        startup_timeout_s: float = 30.0,
    ) -> None:
        self.nv_dir = nv_dir
        self.socket_path = socket_path
        self.interval_ms = interval_ms
        self.stop_grace_s = stop_grace_s
        self.min_session_s = min_session_s
        self.startup_timeout_s = startup_timeout_s
        self.sel = selectors.DefaultSelector()
        self.server: socket.socket | None = None
        self.clients: dict[int, socket.socket] = {}
        self.fd_w: int | None = None
        self.fd_r: int | None = None
        self.rx_buf = bytearray()
        self.gnss_active = False
        self.running = True
        self.last_connect_attempt = 0.0
        self.session_started_at = 0.0
        self.first_rx_at: float | None = None
        self.last_client_left_at: float | None = None
        stop_r, stop_w = os.pipe()
        os.set_blocking(stop_r, False)
        os.set_blocking(stop_w, False)
        self._stop_r: int | None = stop_r
        self._stop_w: int | None = stop_w
        self.sel.register(stop_r, selectors.EVENT_READ, data="stop")

    def request_stop(self) -> None:
        self.running = False
        if self._stop_w is not None:
            try:
                os.write(self._stop_w, b"\x01")
            except OSError:
                pass

    def start_server(self) -> None:
        parent = os.path.dirname(self.socket_path)
        if parent:
            os.makedirs(parent, exist_ok=True)
        if os.path.exists(self.socket_path):
            os.unlink(self.socket_path)
        srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        srv.bind(self.socket_path)
        os.chmod(self.socket_path, 0o666)
        srv.listen(8)
        srv.setblocking(False)
        self.server = srv
        self.sel.register(srv, selectors.EVENT_READ, data="accept")

    def _close_gnss_pipes(self, send_stop: bool = True) -> None:
        if self.fd_r is not None:
            try:
                self.sel.unregister(self.fd_r)
            except KeyError:
                pass
            try:
                os.close(self.fd_r)
            except OSError:
                pass
            self.fd_r = None
        if self.fd_w is not None:
            if send_stop and self.gnss_active:
                try:
                    os.write(self.fd_w, _session.build_stop_cmd())
                except OSError:
                    pass
            try:
                os.close(self.fd_w)
            except OSError:
                pass
            self.fd_w = None
        self.gnss_active = False
        self.session_started_at = 0.0
        self.first_rx_at = None
        self.last_client_left_at = None
        self.rx_buf.clear()

    def _send_start(self) -> bool:
        if self.fd_w is None:
            return False
        try:
            os.write(self.fd_w, _session.build_start_cmd())
        except OSError as exc:
            print(f"[gnss-geoclue] gps_start write failed: {exc}", flush=True)
            self._close_gnss_pipes(send_stop=False)
            return False
        self.gnss_active = True
        self.session_started_at = time.monotonic()
        self.first_rx_at = None
        self.last_client_left_at = None
        print("[gnss-geoclue] GNSS session started for GeoClue clients", flush=True)
        return True

    def _send_stop(self) -> None:
        if self.fd_w is None or not self.gnss_active:
            return
        try:
            os.write(self.fd_w, _session.build_stop_cmd())
            self.gnss_active = False
            self.session_started_at = 0.0
            self.first_rx_at = None
            self.last_client_left_at = None
            print("[gnss-geoclue] Stopped GNSS session (no active clients)", flush=True)
        except OSError:
            self._close_gnss_pipes(send_stop=False)

    def _maybe_stop_session(self) -> None:
        """Send gps_stop after grace/min-session holdover to avoid GL_STOP_RESTART."""
        if self.clients or not self.gnss_active or self.last_client_left_at is None:
            return
        now = time.monotonic()
        if now - self.last_client_left_at < self.stop_grace_s:
            return
        if self.first_rx_at is not None:
            if now - self.first_rx_at < self.min_session_s:
                return
        elif self.min_session_s > 0 and (
            now - self.session_started_at < max(self.startup_timeout_s, self.min_session_s)
        ):
            return
        self._send_stop()

    def _open_gnss_pipes(self) -> bool:
        now = time.monotonic()
        if now - self.last_connect_attempt < 1.0:
            return False
        self.last_connect_attempt = now

        pipe_to_gpsd = os.path.join(self.nv_dir, ".gps.interface.pipe.to_gpsd")
        pipe_to_jni = os.path.join(self.nv_dir, ".gps.interface.pipe.to_jni")
        if not os.path.exists(pipe_to_gpsd):
            return False
        if not os.path.exists(pipe_to_jni):
            os.mkfifo(pipe_to_jni, 0o660)

        fd_w = None
        fd_r = None
        try:
            # Open non-blocking first to avoid hanging if gpsd is not listening.
            fd_w = os.open(pipe_to_gpsd, os.O_WRONLY | os.O_NONBLOCK)
            fd_r = os.open(pipe_to_jni, os.O_RDONLY | os.O_NONBLOCK)
            os.write(fd_w, _session.build_init_cmd())
            time.sleep(0.2)
            os.write(
                fd_w,
                _session.build_set_position_mode_cmd(min_interval_ms=self.interval_ms),
            )
            time.sleep(0.2)
        except OSError as exc:
            for fd in (fd_r, fd_w):
                if fd is not None:
                    try:
                        os.close(fd)
                    except OSError:
                        pass
            if exc.errno not in (errno.ENXIO, errno.EAGAIN):
                print(f"[gnss-geoclue] open pipe failed: {exc}", flush=True)
            return False

        self.fd_w = fd_w
        self.fd_r = fd_r
        self.rx_buf.clear()
        self.sel.register(fd_r, selectors.EVENT_READ, data="gnss_rx")
        return self._send_start()

    def _accept_client(self) -> None:
        assert self.server is not None
        try:
            conn, _ = self.server.accept()
        except OSError:
            return
        conn.setblocking(False)
        fd = conn.fileno()
        self.clients[fd] = conn
        self.sel.register(conn, selectors.EVENT_READ, data="client")
        self.last_client_left_at = None
        print(f"[gnss-geoclue] Client connected (active={len(self.clients)})", flush=True)
        if self.fd_r is not None and not self.gnss_active:
            self._send_start()

    def _drop_client(self, fd: int) -> None:
        conn = self.clients.pop(fd, None)
        if conn is not None:
            try:
                self.sel.unregister(conn)
            except KeyError:
                pass
            try:
                conn.close()
            except OSError:
                pass
        print(f"[gnss-geoclue] Client disconnected (active={len(self.clients)})", flush=True)
        if not self.clients and self.gnss_active:
            if self.stop_grace_s <= 0 and self.min_session_s <= 0:
                self._send_stop()
            elif self.last_client_left_at is None:
                self.last_client_left_at = time.monotonic()

    def _broadcast_nmea(self, sentence: str) -> None:
        if not is_standard_nmea(sentence):
            return
        payload = (sentence + "\r\n").encode("ascii", errors="ignore")
        dead: list[int] = []
        for fd, conn in self.clients.items():
            try:
                conn.sendall(payload)
            except OSError:
                dead.append(fd)
        for fd in dead:
            self._drop_client(fd)

    def _drain_gnss_rx(self) -> None:
        assert self.fd_r is not None
        try:
            while True:
                chunk = os.read(self.fd_r, 8192)
                if not chunk:
                    print("[gnss-geoclue] gpsd closed .to_jni pipe", flush=True)
                    self._close_gnss_pipes(send_stop=False)
                    return
                self.rx_buf.extend(chunk)
        except BlockingIOError:
            pass
        except OSError as exc:
            print(f"[gnss-geoclue] read error: {exc}", flush=True)
            self._close_gnss_pipes(send_stop=False)
            return

        while len(self.rx_buf) >= 4:
            (tlen,) = struct.unpack_from("<I", self.rx_buf, 0)
            if tlen < 4 or tlen > _session.IPC_MAX_MSG_LEN:
                print(f"[gnss-geoclue] Invalid IPC length {tlen}; resetting", flush=True)
                self._close_gnss_pipes(send_stop=False)
                return
            if len(self.rx_buf) < tlen:
                break
            body = bytes(self.rx_buf[4:tlen])
            del self.rx_buf[:tlen]
            try:
                ev: dict[str, Any] = _session.decode_ipc_body(body)
            except Exception as exc:
                print(f"[gnss-geoclue] Decode error: {exc}", flush=True)
                continue
            if ev.get("type") == "nmea" and is_standard_nmea(ev["sentence"]):
                if self.gnss_active and self.first_rx_at is None:
                    self.first_rx_at = time.monotonic()
                self._broadcast_nmea(ev["sentence"])

    def _next_step_timeout(self, now: float | None = None) -> float | None:
        """Compute select() timeout: block indefinitely when idle with no pending timers."""
        if not self.running:
            return 0.0
        if now is None:
            now = time.monotonic()
        deadlines: list[float] = []
        if self.clients and self.fd_r is None and self.last_connect_attempt > 0.0:
            deadlines.append(self.last_connect_attempt + 1.0)
        if not self.clients and self.gnss_active and self.last_client_left_at is not None:
            stop_at = self.last_client_left_at + self.stop_grace_s
            if self.first_rx_at is not None:
                stop_at = max(stop_at, self.first_rx_at + self.min_session_s)
            elif self.min_session_s > 0:
                stop_at = max(
                    stop_at,
                    self.session_started_at + max(self.startup_timeout_s, self.min_session_s),
                )
            deadlines.append(stop_at)
        if not deadlines:
            return None
        earliest = min(deadlines)
        return max(0.0, (earliest - now) + 0.001)

    def step(self, timeout: float | None = None) -> None:
        if not self.running:
            return
        if self.clients and self.fd_r is None:
            self._open_gnss_pipes()
        self._maybe_stop_session()

        select_timeout = self._next_step_timeout()
        if timeout is not None:
            select_timeout = timeout if select_timeout is None else min(timeout, select_timeout)

        events = self.sel.select(timeout=select_timeout)
        for key, _ in events:
            if key.data == "stop":
                if self._stop_r is not None:
                    try:
                        os.read(self._stop_r, 64)
                    except OSError:
                        pass
            elif key.data == "accept":
                self._accept_client()
            elif key.data == "client":
                conn = key.fileobj
                assert isinstance(conn, socket.socket)
                try:
                    data = conn.recv(256)
                except BlockingIOError:
                    continue
                except OSError:
                    data = b""
                if not data:
                    self._drop_client(conn.fileno())
            elif key.data == "gnss_rx":
                self._drain_gnss_rx()

        if not self.running:
            return
        self._maybe_stop_session()

    def close(self) -> None:
        for fd in list(self.clients):
            self._drop_client(fd)
        self._close_gnss_pipes(send_stop=True)
        if self._stop_r is not None:
            try:
                self.sel.unregister(self._stop_r)
            except KeyError:
                pass
            try:
                os.close(self._stop_r)
            except OSError:
                pass
            self._stop_r = None
        if self._stop_w is not None:
            try:
                os.close(self._stop_w)
            except OSError:
                pass
            self._stop_w = None
        if self.server is not None:
            try:
                self.sel.unregister(self.server)
            except KeyError:
                pass
            try:
                self.server.close()
            except OSError:
                pass
            self.server = None
        if os.path.exists(self.socket_path):
            try:
                os.unlink(self.socket_path)
            except OSError:
                pass
        self.sel.close()


def main() -> int:
    parser = argparse.ArgumentParser(description="On-demand gpsd HAL -> GeoClue NMEA bridge")
    parser.add_argument("--nv-dir", default=DEFAULT_NV_DIR)
    parser.add_argument("--socket", default=DEFAULT_SOCKET_PATH)
    parser.add_argument("--interval-ms", type=int, default=1000)
    parser.add_argument("--stop-grace", type=float, default=5.0)
    parser.add_argument("--min-session", type=float, default=5.0)
    parser.add_argument("--startup-timeout", type=float, default=30.0)
    args = parser.parse_args()

    bridge = GnssNmeaBridge(
        nv_dir=args.nv_dir,
        socket_path=args.socket,
        interval_ms=args.interval_ms,
        stop_grace_s=args.stop_grace,
        min_session_s=args.min_session,
        startup_timeout_s=args.startup_timeout,
    )

    def _stop(_signum, _frame):
        bridge.request_stop()

    signal.signal(signal.SIGINT, _stop)
    signal.signal(signal.SIGTERM, _stop)

    bridge.start_server()
    print(f"[gnss-geoclue] Listening on {args.socket} (nv_dir={args.nv_dir})", flush=True)
    try:
        while bridge.running:
            bridge.step()
    finally:
        bridge.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
