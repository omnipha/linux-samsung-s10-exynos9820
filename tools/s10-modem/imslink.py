# SPDX-License-Identifier: GPL-2.0-only
"""Minimal ImsLink stand-in for s10modemd.

The real IMS client (imsd, VoWiFi) is not published here. This stand-in keeps
the daemon importable and marks the modem as unregistered, so voice and
SMS-over-IP features report 'no service' instead of crashing. SMS still works
when the network allows circuit-switched fallback. Replace this file with the
real implementation when imsd is available.
"""
import json
import socket


class ImsLink:
    """Duck-typed subset used by s10modemd, voice.py and s10sms.py."""

    def __init__(self, path='/run/imsd/sock'):
        self.path = path
        self.sock = None
        self.registered = False
        self.call_events = []
        self._buf = b''

    def _connect(self):
        if self.sock is not None:
            return
        try:
            self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            self.sock.connect(self.path)
            self.sock.setblocking(False)
        except OSError:
            self.sock = None
            self.registered = False

    def poll(self):
        """Try to connect, read queued events, return them (never raises)."""
        self._connect()
        if self.sock is None:
            return []
        try:
            data = self.sock.recv(4096)
        except BlockingIOError:
            data = b''
        except OSError:
            self.sock = None
            self.registered = False
            return []
        if not data:
            return []
        self._buf += data
        return self._decode()

    def _decode(self):
        """Line-delimited JSON events; unknown lines are dropped."""
        events = []
        while b'\n' in self._buf:
            line, self._buf = self._buf.split(b'\n', 1)
            try:
                ev = json.loads(line)
            except Exception:
                continue
            if ev.get('op') == 'call':
                self.call_events.append(ev)
        return events

    def command(self, name, **kw):
        """Dial/answer/hangup; without imsd this is a no-op failure."""
        self._connect()
        if self.sock is None:
            raise OSError('imsd unreachable')
        req = dict(kw)
        req['op'] = name
        try:
            self.sock.sendall((json.dumps(req) + '\n').encode())
        except OSError:
            self.sock = None
            self.registered = False
            raise

    def send(self, head, pdu):
        """SMS-over-IP submit; unsupported without imsd."""
        raise OSError('imsd unreachable')

    def ack(self, rid, ok):
        pass

