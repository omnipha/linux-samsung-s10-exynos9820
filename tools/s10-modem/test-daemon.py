#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Exercise actual daemon classes with synthetic IPC; no modem or SIM access."""
import ast
import ipaddress
import os
from pathlib import Path
import struct
import tempfile
import time
import traceback
import unittest
from unittest.mock import Mock, patch
from s10sms import SMSBridge
from voice import VoiceBridge

source = Path(__file__).with_name('s10modemd.py').read_text()
tree = ast.parse(source)
tree.body = [n for n in tree.body if isinstance(n, ast.ClassDef) and n.name in ('Modem', 'AT')]
ns = {'struct': struct, 'time': time, 'traceback': traceback,
      'RUN': '/unused-test-path', 'log': lambda *a: None}
exec(compile(tree, 'actual-modem-classes', 'exec'), ns)
Modem, AT = ns['Modem'], ns['AT']


class Tests(unittest.TestCase):
    def setUp(self):
        self.m = Modem.__new__(Modem)
        self.m.pdp, self.m.trace = {}, []
        self.m.ipc = Mock()
        # Production constructs the voice dispatcher before the AT interface.
        # Data-path tests need its non-voice pass-through, not a missing field
        # that the daemon's exception handler converts into a generic ERROR.
        self.m.voice = Mock()
        self.m.voice.handle.return_value = False
        self.m.request = Mock(side_effect=AssertionError('SET must not await RESP'))
        self.at = AT.__new__(AT)
        self.at.m, self.at.pdp, self.at.cmee = self.m, {}, 0
        self.at.lines, self.at.err = Mock(), Mock()

    def test_ipv6_notifications(self):
        p = bytearray(0x9c)
        p[0] = 1
        struct.pack_into('<H', p, 1, 0x2040)
        for offset, ip in ((0x23, '2001:db8::2'), (0x63, '2001:db8::53'), (0x73, '2001:db8::54')):
            p[offset:offset+16] = ipaddress.IPv6Address(ip).packed
        struct.pack_into('<I', p, 0x98, 1500 << 16)
        self.m.on_ipc(0x0d, 9, 3, 0, 0, p)
        self.m.on_ipc(0x0d, 0x10, 3, 0, 0, bytes([1, 1, 0]))
        self.at.handle('AT+S10IPCFG=1')
        self.at.lines.assert_called_once_with([
            '+S10IPCFG: 6,2001:db8::2,64,,2001:db8::53,2001:db8::54,1500'])
        self.at.handle('AT+CGCONTRDP=1')  # IPv6-only must not access absent prefix/gw keys.
        self.at.err.assert_not_called()

    def test_disconnected_has_no_stale_config(self):
        self.m.pdp[1] = {'status': 0, 'ip6': '2001:db8::2'}
        self.at.handle('AT+S10IPCFG=1')
        self.at.err.assert_called_once_with(30)
        self.at.lines.assert_not_called()

    def test_async_binary_commands(self):
        self.m.define_pdp(1, 'example.invalid', 6)
        args = self.m.ipc.tx.call_args.args
        self.assertEqual(args[:3], (0x0d, 1, 3))
        self.assertEqual(len(args[3]), 149 - 7)
        self.assertEqual(args[3][:3], bytes([1, 1, 6]))
        self.m.activate_pdp(1)
        args = self.m.ipc.tx.call_args.args
        self.assertEqual(args[:3], (0x0d, 4, 3))
        self.assertEqual(len(args[3]), 248 - 7)
        self.assertEqual(args[3][:2], bytes([1, 1]))
        self.m.deactivate_pdp(1)
        self.assertEqual(self.m.ipc.tx.call_args.args[3][:2], bytes([0, 1]))

    def test_registration(self):
        for raw, expected in ((2, 1), (3, 2), (4, 3), (6, 5), (7, 4), (9, 3), (10, 4)):
            self.m.reg = {3: bytes([0x21, 3, raw])}
            self.assertEqual(self.m.reg_stat(3), expected)

    def test_only_the_implemented_data_channel_is_advertised(self):
        self.at.handle('AT+CGDCONT=?')
        self.assertIn('(1-1)', self.at.lines.call_args.args[0][0])
        self.at.handle('AT+CGDCONT=2,"IPV4V6","example.invalid"')
        self.at.err.assert_called_once_with(4)

    def test_teardown_waits_for_the_real_notification(self):
        self.m.pdp[1] = {'status': 1}
        def pump():
            if self.m.pump.call_count == 2:
                self.m.pdp[1]['status'] = 3
        self.m.pump = Mock(side_effect=pump)
        self.m.wait_evt = Mock()
        self.assertTrue(self.m.wait_pdp_down(1))
        self.assertEqual(self.m.pump.call_count, 2)
        self.assertFalse(self.m.wait_pdp_down(1, timeout=0))

    def test_identity_notification_payloads_are_not_logged(self):
        logger = Mock()
        old = ns['log']
        ns['log'] = logger
        try:
            for main in (2, 4, 5, 10):
                self.m.on_ipc(main, 3, 3, 0, 0, bytes([1, 2, 3, 4]))
                self.assertIn('payload omitted', logger.call_args.args[0])
                self.assertNotIn('01 02 03 04', logger.call_args.args[0])
                self.assertEqual(self.m.trace[-1][-1], b'')
        finally:
            ns['log'] = old

    def test_imsi_decoder_fails_closed_without_logging(self):
        value = b'1' * 15  # synthetic; never print subscriber identifiers
        self.m.request = Mock(return_value=value + b'\0')
        self.assertEqual(self.m.get_imsi(), value.decode())
        self.m.request.return_value = bytes([15]) + value
        self.assertEqual(self.m.get_imsi(), value.decode())
        for invalid in (bytes(16), b'0' * 15, bytes([255]) * 15, b'12x34', b'1' * 17):
            self.m.request.return_value = invalid
            self.assertIsNone(self.m.get_imsi())

    def test_sms_prompt_never_echoes_or_logs_pdu(self):
        with tempfile.TemporaryDirectory() as directory:
            self.m.sms = SMSBridge(Mock(return_value=7), Path(directory) / 'sms.json')
            self.at.buf, self.at.echo, self.at.master = b'', True, 123
            self.at.out = Mock()
            logger = Mock()
            old = ns['log']
            ns['log'], ns['os'] = logger, os
            try:
                with patch('os.write') as write:
                    self.at.feed(b'AT+CMGS=10\r02912101000481214300000141\x1a')
                echoed = b''.join(c.args[1] for c in write.call_args_list)
                self.assertNotIn(b'029121', echoed)
                self.assertEqual(logger.call_args.args, ('AT<', '<private command omitted>'))
                self.assertIsNotNone(self.m.sms.pending)
            finally:
                ns['log'] = old

    def test_detect_model_from_dt_compatible(self):
        with tempfile.TemporaryDirectory() as directory:
            for compat, expected in (
                (b'samsung,beyond2lte\x00samsung,exynos9820\x00', 'SM-G975F'),
                (b'samsung,beyond1lte\x00samsung,exynos9820\x00', 'SM-G973F'),
                (b'samsung,beyond0lte\x00samsung,exynos9820\x00', 'SM-G970F'),
                (b'samsung,unknown\x00', 'SM-G973F'),
            ):
                p = Path(directory) / 'compatible'
                p.write_bytes(compat)
                self.assertEqual(Modem.detect_model(str(p)), expected)
            self.assertEqual(Modem.detect_model(str(Path(directory) / 'missing')), 'SM-G973F')

    def test_at_model_uses_detected_model(self):
        self.m.model = 'SM-G975F'
        self.m.version = 'G975FXXSGHWC2'
        self.m.imei = ''
        self.at.handle('AT+CGMM')
        self.at.lines.assert_called_with(['SM-G975F'])
        self.at.handle('ATI')
        self.assertIn('Model: SM-G975F', self.at.lines.call_args.args[0])

    def test_at_cscs_query_and_set(self):
        self.at.ok = Mock()
        self.at.handle('AT+CSCS=?')
        self.at.lines.assert_called_with(['+CSCS: ("IRA","GSM","UCS2")'])
        self.at.handle('AT+CSCS="UCS2"')
        self.at.ok.assert_called_once()
        self.at.handle('AT+CSCS?')
        self.at.lines.assert_called_with(['+CSCS: "UCS2"'])
        self.at.handle('AT+CSCS="BAD"')
        self.at.err.assert_called_with(4)

    def test_voice_ccwa_query_and_setup(self):
        vb = VoiceBridge(Mock(sock=None, call_events=[]))
        at = Mock()
        self.assertTrue(vb.handle('+CCWA=?', at))
        at.lines.assert_called_with(['+CCWA: (0,1)'])
        self.assertTrue(vb.handle('+CCWA=1,2', at))
        at.lines.assert_called_with(['+CCWA: 1,1'])
        self.assertTrue(vb.handle('+CCWA?', at))
        at.lines.assert_called_with(['+CCWA: 1,1'])
        self.assertTrue(vb.handle('+CCWA=1,0', at))
        at.ok.assert_called_once()
        self.assertTrue(vb.handle('+CCWA=1,2', at))
        at.lines.assert_called_with(['+CCWA: 0,1'])
        # Non-voice class (4) leaves voice call waiting disabled and emits OK on query.
        at.lines.reset_mock()
        self.assertTrue(vb.handle('+CCWA=1,1,4', at))
        self.assertTrue(vb.handle('+CCWA=1,2,4', at))
        at.lines.assert_not_called()
        self.assertTrue(vb.handle('+CCWA=1,2,1', at))
        at.lines.assert_called_with(['+CCWA: 0,1'])
        self.assertTrue(vb.handle('+CCWA=1,1,1', at))
        self.assertTrue(vb.handle('+CCWA=1,2', at))
        at.lines.assert_called_with(['+CCWA: 1,1'])
        self.assertTrue(vb.handle('+CCWA=1,9', at))
        at.err.assert_called_with(4)

    def test_voice_clcc_test_and_query(self):
        vb = VoiceBridge(Mock(sock=object(), registered=True, call_events=[]))
        at = Mock()
        self.assertTrue(vb.handle('+CLCC=?', at))
        at.ok.assert_called_once()
        at.ok.reset_mock()
        self.assertTrue(vb.handle('+CLCC', at))
        at.ok.assert_called_once()
        vb.call = {'dir': 0, 'stat': 0, 'number': '+15551234'}
        self.assertTrue(vb.handle('+CLCC', at))
        at.lines.assert_called_with(['+CLCC: 1,0,0,0,0,"+15551234",145'])

    def test_at_clck_query(self):
        self.at.ok = Mock()
        self.at.handle('AT+CLCK=?')
        self.assertIn('"SC"', self.at.lines.call_args.args[0][0])
        self.m.pin = 0x80
        self.at.handle('AT+CLCK="SC",2')
        self.at.err.assert_called_with(10)
        self.at.err.reset_mock()
        self.at.handle('AT+CLCK="FD",2')
        self.at.err.assert_called_with(10)
        self.m.pin = 0x01
        self.m.imsi_ready = Mock(return_value=False)
        self.at.lines.reset_mock()
        self.at.handle('AT+CLCK="SC",2')
        self.at.lines.assert_called_with(['+CLCK: 1'])
        self.m.imsi_ready.return_value = True
        self.at.err.reset_mock()
        self.at.handle('AT+CLCK="SC",2')
        self.at.err.assert_called_with(4)
        for bad in ('AT+CLCK="XX",2', 'AT+CLCK="SC",1', 'AT+CLCK="SC"'):
            self.at.err.reset_mock()
            self.at.handle(bad)
            self.at.err.assert_called_with(4)

    def test_at_pdp_and_ip_queries(self):
        self.at.ok = Mock()
        self.at.handle('AT+CGACT=?')
        self.at.lines.assert_called_with(['+CGACT: (0,1)'])
        self.at.handle('AT+CGPADDR=?')
        self.at.lines.assert_called_with(['+CGPADDR: (1)'])

        self.m.pin = 0x80
        self.at.handle('AT+CGACT=1,1')
        self.at.err.assert_called_with(10)

        self.m.pin = 0x01
        for bad in ('AT+CGDCONT=bad,"IP","x"', 'AT+CGACT=2,1', 'AT+CGACT=1',
                    'AT+CGACT=1,bad', 'AT+CGPADDR=bad', 'AT+CGPADDR=2',
                    'AT+S10IPCFG=bad', 'AT+CGCONTRDP=bad'):
            self.at.err.reset_mock()
            self.at.handle(bad)
            self.at.err.assert_called_with(4)

        self.at.handle('AT+CGDCONT=1,"IPV4V6","example.invalid"')
        self.at.ok.assert_called_once()
        self.m.define_pdp = Mock()
        self.m.activate_pdp = Mock()
        self.m.deactivate_pdp = Mock()
        self.m.wait_pdp = Mock(side_effect=lambda cid: self.m.pdp.__setitem__(
            cid, {'status': 1, 'flags': 1, 'ip': '10.0.0.2', 'gw': '10.0.0.1',
                  'prefix': 24, 'dns': ['1.1.1.1', '9.9.9.9'], 'mtu4': 1420}) is None)
        self.m.wait_pdp_down = Mock(return_value=True)

        self.at.ok.reset_mock()
        self.at.handle('AT+CGACT=1,1')
        self.m.define_pdp.assert_called_once_with(1, 'example.invalid', 6)
        self.m.activate_pdp.assert_called_once_with(1)
        self.at.ok.assert_called_once()

        self.at.lines.reset_mock()
        self.at.handle('AT+CGACT?')
        self.at.lines.assert_called_with(['+CGACT: 1,1'])
        self.at.handle('AT+CGPADDR=1')
        self.at.lines.assert_called_with(['+CGPADDR: 1,"10.0.0.2"'])
        self.at.handle('AT+CGCONTRDP=1')
        self.at.lines.assert_called_with([
            '+CGCONTRDP: 1,0,"example.invalid","10.0.0.2/24","10.0.0.1","1.1.1.1","9.9.9.9"'])

        self.at.ok.reset_mock()
        self.at.handle('AT+CGACT=0,1')
        self.m.deactivate_pdp.assert_called_once_with(1)
        self.at.ok.assert_called_once()
        self.at.lines.reset_mock()
        self.at.handle('AT+CGPADDR=1')
        self.at.lines.assert_called_with([])
        self.at.err.reset_mock()
        self.at.handle('AT+CGCONTRDP=1')
        self.at.err.assert_called_with(30)

    def test_sd_notify_ready(self):
        import socket as sock_mod
        fn_tree = ast.parse(source)
        fn_tree.body = [n for n in fn_tree.body if isinstance(n, ast.FunctionDef) and n.name == '_sd_notify_ready']
        fn_ns = {'os': os, 'socket': sock_mod}
        exec(compile(fn_tree, 'actual-sd-notify', 'exec'), fn_ns)
        notify = fn_ns['_sd_notify_ready']
        with patch.dict(os.environ, {}, clear=False):
            os.environ.pop('NOTIFY_SOCKET', None)
            self.assertFalse(notify())
        with tempfile.TemporaryDirectory() as directory:
            sock_path = os.path.join(directory, 'notify.sock')
            srv = sock_mod.socket(sock_mod.AF_UNIX, sock_mod.SOCK_DGRAM)
            srv.bind(sock_path)
            srv.settimeout(2)
            try:
                with patch.dict(os.environ, {'NOTIFY_SOCKET': sock_path}):
                    self.assertTrue(notify())
                    self.assertNotIn('NOTIFY_SOCKET', os.environ)
                self.assertEqual(srv.recv(64), b'READY=1')
            finally:
                srv.close()

    def test_set_radio_stops_waiting_on_pwr_noti_and_supports_no_wait(self):
        self.m.telephony = None
        self.m.pwr_seq = 0
        self.m.wait_evt = Mock()
        def pump():
            self.m.on_ipc(0x01, 0x07, 3, 0, 0, b'\x02')
        self.m.pump = Mock(side_effect=pump)
        self.assertTrue(self.m.set_radio(1, wait=1.0))
        self.assertEqual(self.m.pump.call_count, 1)
        self.m.wait_evt.assert_not_called()

        self.m.pump.reset_mock()
        self.m.ipc.tx.reset_mock()
        self.assertTrue(self.m.set_radio(1, wait=0.0))
        self.m.pump.assert_not_called()
        self.m.ipc.tx.assert_not_called()
        self.assertEqual(self.m.cfun, 1)

        # Transitioning to radio-off (4) emits 01.07.01 01 00; repeating 4 skips redundant wait/IPC.
        def pump_off():
            self.m.on_ipc(0x01, 0x07, 3, 0, 0, b'\x01')
        self.m.pump = Mock(side_effect=pump_off)
        self.assertTrue(self.m.set_radio(4, wait=1.0))
        self.m.ipc.tx.assert_called_once_with(0x01, 0x07, 1, b'\x01\x00')
        self.assertEqual(self.m.cfun, 4)
        self.assertEqual(self.m.pwr_state, 0x01)

        self.m.ipc.tx.reset_mock()
        self.m.pump.reset_mock()
        self.assertTrue(self.m.set_radio(4, wait=1.0))
        self.m.ipc.tx.assert_not_called()
        self.m.pump.assert_not_called()
        self.m.wait_evt.assert_not_called()

    def test_cfun_and_crsm_unsupported_at_handlers(self):
        self.m.telephony = None
        self.m.pwr_seq = 0
        self.m.pwr_state = 0x02
        self.m.cfun = 1
        self.m.wait_evt = Mock()
        self.m.pump = Mock(side_effect=lambda: self.m.on_ipc(0x01, 0x07, 3, 0, 0, b'\x01'))
        self.at.ok = Mock()

        self.at.handle('AT+CFUN=4,0')
        self.at.ok.assert_called_once()
        self.assertEqual(self.m.cfun, 4)

        self.at.handle('AT+CFUN?')
        self.at.lines.assert_called_once_with(['+CFUN: 4'])

        for bad in ('AT+CFUN=9', 'AT+CFUN=bad'):
            self.at.err.reset_mock()
            self.at.handle(bad)
            self.at.err.assert_called_once_with(4)

        for sim_cmd in ('AT+ICCID', 'AT+ICCID?', 'AT+CCID'):
            self.at.err.reset_mock()
            self.at.handle(sim_cmd)
            self.at.err.assert_called_once_with(4)

    def test_crsm_reads_sim_ef_via_rsim_access_and_validates_args(self):
        self.m.pin = 0
        self.m.sim_aid = None
        self.at.ok = Mock()
        usim_aid = bytes.fromhex('a0000000871002ff49ff0589')
        apps_pl = bytes([2, 0, len(usim_aid)]) + usim_aid.ljust(16, b'\x00') + bytes(6)
        apps_pl += bytes([6, 4]) + b'\x01\x02\x03\x04'.ljust(16, b'\x00') + bytes(6)
        iccid_raw = bytes.fromhex('98001122334455667788')
        ad_raw = bytes.fromhex('00000002')

        self.m.request = Mock(side_effect=[
            apps_pl,
            bytes([0x90, 0x00, len(iccid_raw)]) + iccid_raw,
            bytes([0x90, 0x00, len(ad_raw)]) + ad_raw,
            bytes([0x69, 0x81, 0]),
        ])

        # AT+CRSM=? succeeds.
        self.at.handle('AT+CRSM=?')
        self.at.ok.assert_called_once()

        # 0x2FE2 (12258): queries 05/0f once, caches AID, uses path [0x3F00].
        self.at.handle('AT+CRSM=176,12258,0,0,10')
        self.at.lines.assert_called_once_with(['+CRSM: 144,0,"98001122334455667788"'])
        req_apps, req_iccid = self.m.request.call_args_list[0].args, self.m.request.call_args_list[1].args
        self.assertEqual(req_apps, (0x05, 0x0f, 2))
        self.assertEqual(req_iccid[:3], (0x05, 0x05, 2))
        self.assertEqual(len(req_iccid[3]), 37)
        self.assertEqual(req_iccid[3][0:3], bytes([0xB0, 0, len(usim_aid)]))
        self.assertEqual(req_iccid[3][3:3 + len(usim_aid)], usim_aid)
        self.assertEqual(struct.unpack_from('<HB', req_iccid[3], 19), (0x2FE2, 1))
        self.assertEqual(struct.unpack_from('<H', req_iccid[3], 22)[0], 0x3F00)
        self.assertEqual(req_iccid[3][34:37], bytes([0, 0, 10]))

        # 0x6FAD (28589): reuses cached AID and uses explicit pathid "3F007FFF".
        self.at.lines.reset_mock()
        self.at.handle('AT+CRSM=176,28589,0,0,4,,"3F007FFF"')
        self.at.lines.assert_called_once_with(['+CRSM: 144,0,"00000002"'])
        req_ad = self.m.request.call_args_list[2].args
        self.assertEqual(struct.unpack_from('<HBHH', req_ad[3], 19), (0x6FAD, 2, 0x3F00, 0x7FFF))
        self.assertEqual(req_ad[3][34:37], bytes([0, 0, 4]))

        # Empty response payload (SW=6981) omits trailing hex string.
        self.at.lines.reset_mock()
        self.at.handle('AT+CRSM=176,28599,0,0,15')
        self.at.lines.assert_called_once_with(['+CRSM: 105,129'])

        # Validation, write rejection, and SIM-absent handling.
        for bad in (
            'AT+CRSM=214,12258,0,0,1,"AA"',   # write command rejected
            'AT+CRSM=176',                    # missing fileid
            'AT+CRSM=176,12258,0,0,256',      # P3 out of range
            'AT+CRSM=176,12258,0,0,10,"AA"',  # non-empty data on read
            'AT+CRSM=176,12258,0,0,10,,"3F0"',  # odd pathid
        ):
            self.at.err.reset_mock()
            self.at.handle(bad)
            self.at.err.assert_called_once_with(4)

        self.m.pin = 0x80
        self.at.err.reset_mock()
        self.at.handle('AT+CRSM=176,12258,0,0,10')
        self.at.err.assert_called_once_with(10)

        # SIM removal clears cached AID.
        self.m.pin = 0
        self.m.sim_aid = usim_aid
        self.m.on_ipc(0x05, 0x01, 3, 0, 0, b'\x80')
        self.assertIsNone(self.m.sim_aid)

    def test_refresh_static_does_not_block_for_rssi_when_wait_rssi_zero(self):
        self.m.asu = 99
        self.m.imei = None
        self.m.version = None
        self.m.request = Mock(side_effect=[
            b'\x00\x0f123456789012345',
            b'\x00TESTVER\x00',
        ])
        self.m.refresh_dynamic = Mock()
        self.m.pump = Mock()
        self.m.wait_evt = Mock()
        self.m.refresh_static(wait_rssi=0.0)
        self.assertEqual(self.m.imei, '123456789012345')
        self.assertEqual(self.m.version, 'TESTVER')
        self.m.ipc.tx.assert_called_once_with(0x07, 0x06, 2, b'\x01')
        self.m.pump.assert_not_called()
        self.m.wait_evt.assert_not_called()
        self.m.refresh_dynamic.assert_called_once()

    def test_loop_select_timeout_deadline_and_no_evt_fallback(self):
        fn_tree = ast.parse(source)
        fn_tree.body = [
            n for n in fn_tree.body
            if isinstance(n, (ast.Assign, ast.FunctionDef))
            and (isinstance(n, ast.FunctionDef) and n.name in ('_active_loop_deadlines', '_loop_select_timeout')
                 or isinstance(n, ast.Assign) and any(getattr(t, 'id', None) == 'REFRESH_INTERVAL' for t in n.targets))
        ]
        fn_ns = {}
        exec(compile(fn_tree, 'actual-loop-timeout', 'exec'), fn_ns)
        loop_timeout = fn_ns['_loop_select_timeout']
        active_deadlines = fn_ns['_active_loop_deadlines']

        # Without evt fd, keep the exact 5 ms fallback unchanged.
        self.assertEqual(loop_timeout(None, 100.0, 99.0), 0.005)
        self.assertEqual(loop_timeout(None, 100.0, None), 0.005)

        # With evt fd open, timeout tracks the 30 s refresh_dynamic() deadline (+1 ms slack).
        self.assertEqual(loop_timeout(4, 100.0, None), 0.0)
        self.assertAlmostEqual(loop_timeout(4, 100.0, 100.0), 30.001, places=4)
        self.assertAlmostEqual(loop_timeout(4, 118.5, 100.0), 11.501, places=4)
        self.assertEqual(loop_timeout(4, 130.0, 100.0), 0.0)
        self.assertEqual(loop_timeout(4, 131.0, 100.0), 0.0)

        # Active voice/SMS/telephony timers still cap the wait earlier than 30 s.
        self.m.voice = Mock(call={'stat': 4}, last_ring=105.0)
        self.m.sms = Mock(input={'expired': False, 'deadline': 107.0}, pending=None)
        self.m.telephony = Mock(applied_at=102.0)
        deadlines = active_deadlines(self.m, 100.0)
        self.assertIn(130.0, deadlines)
        self.assertIn(108.0, deadlines)
        self.assertIn(107.0, deadlines)
        self.assertIn(192.0, deadlines)
        self.assertAlmostEqual(loop_timeout(4, 106.0, 100.0, extra_deadlines=deadlines[1:]), 1.001, places=4)

        self.m.sim_recheck_at = 104.5
        deadlines = active_deadlines(self.m, 100.0)
        self.assertIn(104.5, deadlines)
        self.assertAlmostEqual(loop_timeout(4, 104.0, 100.0, extra_deadlines=deadlines[1:]), 0.501, places=4)

    def test_sim_hot_insert_and_eject_state_machine(self):
        self.m.pin = None
        self.m.attach_sent = False
        self.m.sim_dirty = False
        self.m.sim_recheck_at = None
        self.m._sim_recheck_left = 0
        self.m._last_sim_present = None
        self.m.imsi_ready = Mock(return_value=False)
        self.m.sim_ef_ready = Mock(return_value=True)
        self.m.send_attach_profile = Mock(return_value=True)
        self.at.emit_sim_state = Mock()

        # Cold boot with unknown pin=None emits nothing.
        self.assertFalse(self.m.check_sim_change(self.at, force_emit=True, now=10.0))
        self.at.emit_sim_state.assert_not_called()

        # 0x05/07 arrives, transitions None -> 0x80 (absent -> absent): emits nothing.
        self.m.on_ipc(0x05, 0x07, 3, 0, 0, b'\x01')
        self.assertTrue(self.m.sim_dirty)
        self.m.request = Mock(return_value=b'\x80')
        self.assertFalse(self.m.check_sim_change(self.at, now=11.0))
        self.assertEqual(self.m.pin, 0x80)
        self.assertIsNotNone(self.m.sim_recheck_at)
        self.at.emit_sim_state.assert_not_called()

        # Delayed SIM ready: 0x05/0c triggers recheck, pin=0, IMSI first False then True.
        self.m.on_ipc(0x05, 0x0c, 3, 0, 0, b'\x01')
        self.m.request = Mock(return_value=b'\x00')
        self.assertFalse(self.m.check_sim_change(self.at, now=15.0))
        self.at.emit_sim_state.assert_not_called()
        self.assertAlmostEqual(self.m.sim_recheck_at, 15.5)

        self.m.imsi_ready.return_value = True
        self.assertTrue(self.m.check_sim_change(self.at, now=15.5))
        self.at.emit_sim_state.assert_called_once_with(True)
        self.assertTrue(self.m.attach_sent)
        self.assertIsNone(self.m.sim_recheck_at)

        # Hot-eject (pin=0x80) resets attach_sent and emits False.
        self.at.emit_sim_state.reset_mock()
        self.m.on_ipc(0x05, 0x01, 3, 0, 0, b'\x80')
        self.assertFalse(self.m.attach_sent)
        self.assertTrue(self.m.check_sim_change(self.at, now=20.0))
        self.at.emit_sim_state.assert_called_once_with(False)

        # Hot-insert with PIN lock (pin=0x01, IMSI not ready yet) emits True immediately.
        self.at.emit_sim_state.reset_mock()
        self.m.imsi_ready.return_value = False
        self.m.on_ipc(0x05, 0x01, 3, 0, 0, b'\x01')
        self.assertTrue(self.m.check_sim_change(self.at, now=25.0))
        self.at.emit_sim_state.assert_called_once_with(True)

        # PIN unlock (pin 0x01 -> 0x00) keeps sim_present=True -> emits nothing.
        self.at.emit_sim_state.reset_mock()
        self.m.imsi_ready.return_value = True
        self.m.on_ipc(0x05, 0x01, 3, 0, 0, b'\x00')
        self.assertFalse(self.m.check_sim_change(self.at, now=30.0))
        self.at.emit_sim_state.assert_not_called()

        # Startup force_emit=True with SIM present emits True; with 0x80 emits False.
        self.at.emit_sim_state.reset_mock()
        self.m._last_sim_present = None
        self.assertTrue(self.m.check_sim_change(self.at, force_emit=True, now=35.0))
        self.at.emit_sim_state.assert_called_once_with(True)
        self.at.emit_sim_state.reset_mock()
        self.m.pin = 0x80
        self.m._last_sim_present = None
        self.assertTrue(self.m.check_sim_change(self.at, force_emit=True, now=36.0))
        self.at.emit_sim_state.assert_called_once_with(False)

    def test_sim_appears_after_initial_pin_none(self):
        """SIM appears after initial pin None via bounded timer without SEC notifications."""
        self.m.pin = None
        self.m.attach_sent = False
        self.m.sim_dirty = False
        self.m.sim_recheck_at = None
        self.m._sim_recheck_left = 0
        self.m._sim_init_deadline = None
        self.m._sim_init_done = False
        self.m._last_sim_present = None
        self.m.imsi_ready = Mock(return_value=False)
        self.m.sim_ef_ready = Mock(return_value=True)
        self.m.send_attach_profile = Mock(return_value=True)
        self.m.request = Mock(return_value=None)
        self.at.emit_sim_state = Mock()

        # Startup with pin=None arms bounded timer poll without emitting.
        self.assertFalse(self.m.check_sim_change(self.at, force_emit=True, now=10.0))
        self.assertAlmostEqual(self.m.sim_recheck_at, 13.0)
        self.assertAlmostEqual(self.m._sim_init_deadline, 34.0)
        self.at.emit_sim_state.assert_not_called()

        # First bounded timer poll still gets None -> schedules next poll, no tight loop.
        self.assertFalse(self.m.check_sim_change(self.at, now=13.0))
        self.m.request.assert_called_once_with(0x05, 0x01)
        self.assertAlmostEqual(self.m.sim_recheck_at, 16.0)
        self.at.emit_sim_state.assert_not_called()

        # Second timer poll resolves pin=0 and IMSI ready -> emits +S10SIM: 1 and stops timer.
        self.m.request.reset_mock()
        self.m.request.return_value = b'\x00\x00'
        self.m.imsi_ready.return_value = True
        self.assertTrue(self.m.check_sim_change(self.at, now=16.0))
        self.m.request.assert_called_once_with(0x05, 0x01)
        self.at.emit_sim_state.assert_called_once_with(True)
        self.assertTrue(self.m.attach_sent)
        self.assertIsNone(self.m.sim_recheck_at)
        self.assertIsNone(self.m._sim_init_deadline)
        self.assertTrue(self.m._sim_init_done)

        # If pin stays None past the bounded deadline, timer stops permanently.
        self.m.pin = None
        self.m.sim_dirty = False
        self.m.sim_recheck_at = None
        self.m._sim_init_deadline = None
        self.m._sim_init_done = False
        self.m._last_sim_present = None
        self.m.request = Mock(return_value=None)
        self.at.emit_sim_state.reset_mock()
        self.assertFalse(self.m.check_sim_change(self.at, force_emit=True, now=100.0))
        self.assertAlmostEqual(self.m._sim_init_deadline, 124.0)
        for t in (103.0, 106.0, 109.0, 112.0, 115.0, 118.0, 121.0):
            self.assertFalse(self.m.check_sim_change(self.at, now=t))
            self.assertIsNotNone(self.m.sim_recheck_at)
        self.assertFalse(self.m.check_sim_change(self.at, now=124.0))
        self.assertIsNone(self.m.sim_recheck_at)
        self.assertIsNone(self.m._sim_init_deadline)
        self.assertTrue(self.m._sim_init_done)
        self.assertEqual(self.m.request.call_count, 8)
        self.at.emit_sim_state.assert_not_called()

    def test_absent_to_present_transition_rereads_aid_and_ef_before_emit(self):
        """Absent (0x80) -> present (0x00) drops stale AID, re-reads 05/0f + 05/05 EF_ICCID, then emits +S10SIM: 1."""
        old_aid = bytes.fromhex('a0000000871002ffffffff01')
        new_aid = bytes.fromhex('a0000000871002ff49ff0589')
        apps_pl = bytes([1, 0, len(new_aid)]) + new_aid.ljust(16, b'\x00') + bytes(6)
        iccid_raw = bytes.fromhex('98001122334455667788')
        imsi_raw = b'1' * 15 + b'\x00'

        self.m.pin = 0x80
        self.m.sim_aid = old_aid
        self.m._sim_efs_ready = False
        self.m._sim_needs_readiness = False
        self.m.attach_sent = False
        self.m.sim_dirty = False
        self.m.sim_recheck_at = None
        self.m._sim_recheck_left = 0
        self.m._sim_init_deadline = None
        self.m._sim_init_done = True
        self.m._last_sim_present = False
        self.m.send_attach_profile = Mock(return_value=False)
        self.at.emit_sim_state = Mock()

        # SEC 05/0c arrives on SIM insertion; pin=0x00 and IMSI ready, but 05/05 EF_ICCID first returns SW=6981.
        self.m.on_ipc(0x05, 0x0c, 3, 0, 0, b'\x01')
        calls = []

        def req_initializing(main, sub, typ=2, payload=b''):
            calls.append((main, sub, payload))
            if (main, sub) == (0x05, 0x01):
                return b'\x00'
            if (main, sub) == (0x0a, 0x02):
                return imsi_raw
            if (main, sub) == (0x05, 0x0f):
                return apps_pl
            if (main, sub) == (0x05, 0x05):
                return bytes([0x69, 0x81, 0])
            return None

        self.m.request = Mock(side_effect=req_initializing)
        self.assertFalse(self.m.check_sim_change(self.at, now=10.0))
        self.at.emit_sim_state.assert_not_called()
        self.assertIsNotNone(self.m.sim_recheck_at)
        self.assertEqual(self.m.sim_aid, new_aid)
        self.assertFalse(self.m._sim_efs_ready)
        rsim_reqs = [p for m, s, p in calls if (m, s) == (0x05, 0x05)]
        self.assertEqual(len(rsim_reqs), 1)
        self.assertEqual(rsim_reqs[0][3:3 + len(new_aid)], new_aid)
        self.assertEqual(struct.unpack_from('<H', rsim_reqs[0], 19)[0], 0x2FE2)

        # Retry at +0.5 s: AID-aware 05/05 EF_ICCID succeeds with SW=9000 -> +S10SIM: 1 emitted once.
        calls.clear()

        def req_ready(main, sub, typ=2, payload=b''):
            calls.append((main, sub, payload))
            if (main, sub) == (0x05, 0x01):
                return b'\x00'
            if (main, sub) == (0x0a, 0x02):
                return imsi_raw
            if (main, sub) == (0x05, 0x05):
                return bytes([0x90, 0x00, len(iccid_raw)]) + iccid_raw
            return None

        self.m.request = Mock(side_effect=req_ready)
        self.assertTrue(self.m.check_sim_change(self.at, now=10.5))
        self.at.emit_sim_state.assert_called_once_with(True)
        self.assertTrue(self.m._sim_efs_ready)
        self.assertIsNone(self.m.sim_recheck_at)
        self.assertEqual(self.m.sim_aid, new_aid)

        # Routine steady-state loop and 05/07 notification emit nothing and do not re-query 05/0f or 05/05.
        self.at.emit_sim_state.reset_mock()
        calls.clear()
        self.assertFalse(self.m.check_sim_change(self.at, now=11.0))
        self.assertEqual(calls, [])
        self.m.on_ipc(0x05, 0x07, 3, 0, 0, b'\x00')
        self.assertFalse(self.m.check_sim_change(self.at, now=12.0))
        tags = [(m, s) for m, s, _ in calls]
        self.assertIn((0x05, 0x01), tags)
        self.assertNotIn((0x05, 0x0f), tags)
        self.assertNotIn((0x05, 0x05), tags)
        self.at.emit_sim_state.assert_not_called()

    def test_direct_05_01_absent_to_present_and_05_0f_aid_invalidation(self):
        """Direct 05/01 0x80->0x00 waits for AID-aware EF read; 05/0f refreshes AID without spurious emit."""
        old_aid = bytes.fromhex('a0000000871002ffffffff01')
        new_aid = bytes.fromhex('a0000000871002ff49ff0589')
        apps_pl = bytes([1, 0, len(new_aid)]) + new_aid.ljust(16, b'\x00') + bytes(6)
        iccid_raw = bytes.fromhex('98001122334455667788')
        imsi_raw = b'2' * 15 + b'\x00'

        self.m.pin = 0x80
        self.m.sim_aid = old_aid
        self.m._sim_efs_ready = False
        self.m._sim_needs_readiness = False
        self.m.attach_sent = False
        self.m.sim_dirty = False
        self.m.sim_recheck_at = None
        self.m._sim_recheck_left = 0
        self.m._sim_init_deadline = None
        self.m._sim_init_done = True
        self.m._last_sim_present = False
        self.m.send_attach_profile = Mock(return_value=False)
        self.at.emit_sim_state = Mock()

        def req_direct(main, sub, typ=2, payload=b''):
            if (main, sub) == (0x05, 0x01):
                return b'\x00'
            if (main, sub) == (0x0a, 0x02):
                return imsi_raw
            if (main, sub) == (0x05, 0x0f):
                return apps_pl
            if (main, sub) == (0x05, 0x05):
                return bytes([0x90, 0x00, len(iccid_raw)]) + iccid_raw
            return None

        self.m.request = Mock(side_effect=req_direct)
        self.m.on_ipc(0x05, 0x01, 3, 0, 0, b'\x00')
        self.assertIsNone(self.m.sim_aid)
        self.assertTrue(self.m.check_sim_change(self.at, now=20.0))
        self.at.emit_sim_state.assert_called_once_with(True)
        self.assertEqual(self.m.sim_aid, new_aid)
        self.assertTrue(self.m._sim_efs_ready)

        # Unsolicited 05/0f invalidates cached AID and re-reads EFs without emitting a duplicate +S10SIM: 1.
        self.at.emit_sim_state.reset_mock()
        refreshed_aid = bytes.fromhex('a0000000871002ff49ff0599')
        refreshed_apps = bytes([1, 0, len(refreshed_aid)]) + refreshed_aid.ljust(16, b'\x00') + bytes(6)
        self.m.request = Mock(side_effect=[b'\x00', imsi_raw, refreshed_apps, bytes([0x90, 0x00, len(iccid_raw)]) + iccid_raw])
        self.m.on_ipc(0x05, 0x0f, 3, 0, 0, b'\x01')
        self.assertIsNone(self.m.sim_aid)
        self.assertFalse(self.m.check_sim_change(self.at, now=25.0))
        self.at.emit_sim_state.assert_not_called()
        self.assertEqual(self.m.sim_aid, refreshed_aid)
        self.assertTrue(self.m._sim_efs_ready)

    def test_request_matches_main_sub_and_gen_phone_res(self):
        """request() matches (main, sub) and distinguishes 0x8000 GEN_PHONE_RES OK vs error."""
        m = Modem.__new__(Modem)
        m.resp, m.trace, m.trace_seq = {}, [], 0
        m.reg = {2: None, 3: None}
        m.sms = None
        m.telephony = None
        m.wait_evt = Mock()

        # Stale/mismatched response with same ack=7 is ignored until matching (0x08, 0x05) arrives.
        m.ipc = Mock()
        m.ipc.tx.return_value = 7
        events = [
            (0x05, 0x01, 2, 0, 7, b'\x00\x00'),
            (0x08, 0x05, 2, 0, 7, b'\x21\x03\x02'),
        ]
        m.pump = Mock(side_effect=lambda: m.on_ipc(*events.pop(0)) if events else None)
        self.assertEqual(m.request(0x08, 0x05, 2, timeout=1.0), b'\x21\x03\x02')

        # 0x80/0x01 with 0x8000 returns b'' (non-None) on default request and raw tuple when raw=True.
        m.ipc.tx.return_value = 8
        m.pump = Mock(side_effect=lambda: m.on_ipc(0x80, 0x01, 2, 0, 8, b'\x08\x0a\x03\x00\x80'))
        self.assertEqual(m.request(0x08, 0x0a, 3, b'\x0b', timeout=1.0), b'')
        m.ipc.tx.return_value = 9
        m.pump = Mock(side_effect=lambda: m.on_ipc(0x80, 0x01, 2, 0, 9, b'\x08\x0a\x03\x00\x80'))
        self.assertEqual(m.request(0x08, 0x0a, 3, b'\x0b', timeout=1.0, raw=True),
                         (0x80, 0x01, b'\x08\x0a\x03\x00\x80'))

        # 0x80/0x01 with error 0x8001 returns None by default and raw tuple when raw=True.
        m.ipc.tx.return_value = 10
        m.pump = Mock(side_effect=lambda: m.on_ipc(0x80, 0x01, 2, 0, 10, b'\x08\x0a\x03\x01\x80'))
        self.assertIsNone(m.request(0x08, 0x0a, 3, b'\x04', timeout=1.0))
        m.ipc.tx.return_value = 11
        m.pump = Mock(side_effect=lambda: m.on_ipc(0x80, 0x01, 2, 0, 11, b'\x08\x0a\x03\x01\x80'))
        self.assertEqual(m.request(0x08, 0x0a, 3, b'\x04', timeout=1.0, raw=True),
                         (0x80, 0x01, b'\x08\x0a\x03\x01\x80'))

    def test_s10ipc_trace_slice_and_gen_phone_res_when_ring_full(self):
        """AT+S10IPC= reports 0x8000 vs 0x8001 and new trace frames even when len(trace)==200."""
        m = Modem.__new__(Modem)
        m.resp, m.trace, m.trace_seq = {}, [], 0
        m.reg = {2: None, 3: None}
        m.sms = None
        m.telephony = None
        m.wait_evt = Mock()
        m.ipc = Mock()
        m.voice = Mock()
        m.voice.handle.return_value = False
        for i in range(205):
            m.on_ipc(0x08, 0x05, 3, 0, i & 0xff, b'\x21\x03\x01')
        self.assertEqual(len(m.trace), 200)
        self.assertEqual(m.trace_seq, 205)

        at = AT.__new__(AT)
        at.m, at.pdp, at.cmee = m, {}, 0
        at.lines, at.err = Mock(), Mock()

        m.ipc.tx.return_value = 12
        m.pump = Mock(side_effect=lambda: m.on_ipc(0x80, 0x01, 2, 0, 12, b'\x08\x0a\x03\x00\x80'))
        at.handle('AT+S10IPC=08,0a,03,0b')
        at.lines.assert_called_once_with([
            '+S10IPC: ok (80/01 08 0a 03 00 80)',
            '  frame 80/01 t2 ack12 08 0a 03 00 80',
        ])

        at.lines.reset_mock()
        m.ipc.tx.return_value = 13
        m.pump = Mock(side_effect=lambda: m.on_ipc(0x80, 0x01, 2, 0, 13, b'\x08\x0a\x03\x01\x80'))
        at.handle('AT+S10IPC=08,0a,03,04')
        at.lines.assert_called_once_with([
            '+S10IPC: error (80/01 08 0a 03 01 80)',
            '  frame 80/01 t2 ack13 08 0a 03 01 80',
        ])

    def test_unsolicited_08_05_emits_creg_cgreg_cereg_urcs_when_enabled(self):
        """Unsolicited 08/05 registration changes emit +CREG/+CGREG/+CEREG URCs without duplicates."""
        m = Modem.__new__(Modem)
        m.resp, m.trace, m.trace_seq = {}, [], 0
        m.reg = {2: b'\x21\x02\x01', 3: b'\x21\x03\x01'}
        m.reg_dirty = set()
        m.sms = None
        m.telephony = None
        m.voice = Mock()
        m.voice.handle.return_value = False
        m.refresh_dynamic = Mock()

        at = AT.__new__(AT)
        at.m, at.pdp, at.cmee = m, {}, 0
        at.creg = {'CREG': 0, 'CGREG': 0, 'CEREG': 0}
        at._last_reg_stat = {}
        at.out, at.lines, at.ok, at.err = Mock(), Mock(), Mock(), Mock()

        at.handle('AT+CREG=2')
        at.handle('AT+CGREG=2')
        at.handle('AT+CEREG=2')
        at.handle('AT+CREG?')
        at.handle('AT+CGREG?')
        at.handle('AT+CEREG?')
        at.out.reset_mock()

        # Unsolicited PS registration (home: 2 -> stat 1) and CS denial (4 -> stat 3)
        m.on_ipc(0x08, 0x05, 3, 0, 1, b'\x21\x03\x02')
        m.on_ipc(0x08, 0x05, 3, 0, 2, b'\x21\x02\x04')
        at.flush_reg()
        self.assertEqual(
            [c.args[0] for c in at.out.call_args_list],
            ['\r\n+CREG: 3\r\n', '\r\n+CGREG: 1\r\n', '\r\n+CEREG: 1\r\n'],
        )

        # Duplicate 08/05 or type-2 query response must not emit duplicate URCs
        at.out.reset_mock()
        m.on_ipc(0x08, 0x05, 3, 0, 3, b'\x21\x03\x02')
        m.on_ipc(0x08, 0x05, 2, 0, 4, b'\x21\x02\x02')
        at.flush_reg()
        at.out.assert_not_called()

        # Disabling +CEREG=0 suppresses +CEREG URC on next transition
        at.handle('AT+CEREG=0')
        m.on_ipc(0x08, 0x05, 3, 0, 5, b'\x21\x03\x03')
        at.flush_reg()
        self.assertEqual([c.args[0] for c in at.out.call_args_list], ['\r\n+CGREG: 2\r\n'])

    def test_signal_lte_rsrp_and_gsm_cesq_csq(self):
        """07/06 and 07/01 LTE RSRP/RSRQ and GSM bars map accurately to +CSQ and +CESQ."""
        m = Modem.__new__(Modem)
        m.resp, m.trace, m.trace_seq = {}, [], 0
        m.reg, m.reg_dirty = {1: None, 2: None, 3: None}, set()
        m.asu, m.sms, m.telephony = 99, None, None
        m.voice = Mock()
        m.voice.handle.return_value = False
        m._save_state = Mock()

        at = AT.__new__(AT)
        at.m, at.pdp, at.cmee = m, {}, 0
        at.lines, at.err, at.ok = Mock(), Mock(), Mock()

        at.handle('AT+CESQ=?')
        at.lines.assert_called_with(['+CESQ: (0-63,99),(0-7,99),(0-96,255),(0-49,255),(0-34,255),(0-97,255)'])

        # LTE 07/06 sends pl[1]=99, pl[4]=102 (-102 dBm RSRP); 07/01 adds RSRQ pl[6]=10 (-10 dB).
        m.on_ipc(0x07, 0x06, 3, 0, 1, bytes([0, 99, 0, 0, 102]))
        at.lines.reset_mock()
        at.handle('AT+CSQ')
        at.lines.assert_called_once_with(['+CSQ: 6,99'])
        at.lines.reset_mock()
        at.handle('AT+CESQ')
        at.lines.assert_called_once_with(['+CESQ: 99,99,255,255,255,39'])

        m.on_ipc(0x07, 0x01, 3, 0, 2, bytes.fromhex('01 02 00 00 63 66 0a e6 00 00 02 00'))
        at.lines.reset_mock()
        at.handle('AT+CESQ')
        at.lines.assert_called_once_with(['+CESQ: 99,99,255,255,20,39'])

        # LTE -> GSM 07/01 (bars=4, no RSRP) clears LTE RSRP and provides fallback until 07/06 exact ASU.
        m.on_ipc(0x07, 0x01, 3, 0, 3, bytes.fromhex('01 04 00 00 00 00 ff ff ff ff 04 00'))
        at.lines.reset_mock()
        at.handle('AT+CSQ')
        at.lines.assert_called_once_with(['+CSQ: 20,99'])
        m.on_ipc(0x07, 0x06, 3, 0, 4, bytes([0, 19, 0]))
        at.lines.reset_mock()
        at.handle('AT+CSQ')
        at.lines.assert_called_once_with(['+CSQ: 19,99'])
        at.lines.reset_mock()
        at.handle('AT+CESQ')
        at.lines.assert_called_once_with(['+CESQ: 36,99,255,255,255,255'])

        m.on_ipc(0x07, 0x01, 3, 0, 5, bytes.fromhex('01 00 00 00 00 00 ff ff ff ff 00 00'))
        at.lines.reset_mock()
        at.handle('AT+CSQ')
        at.lines.assert_called_once_with(['+CSQ: 99,99'])

    def test_cops_and_08_02_selection_and_act(self):
        """AT+COPS=0/1 use 8-byte 08/02 frames; AT+COPS? reports AcT and gates on registration."""
        m = Modem.__new__(Modem)
        m.pin, m.cops_mode = 0, 0
        m.reg = {1: None, 2: b'\x03\x02\x04', 3: b'\x03\x03\x01' + b'\x00' * 7 + b'\x07'}
        m.serving = b'\x00\x00\x03' + b'26203#' + b'\x00\x00'
        m.refresh_dynamic = Mock()
        m.request = Mock(return_value=b'')
        m.voice = Mock()
        m.voice.handle.return_value = False

        at = AT.__new__(AT)
        at.m, at.pdp, at.cmee, at.cops_fmt = m, {}, 0, 2
        at.lines, at.err, at.ok = Mock(), Mock(), Mock()

        # Unregistered/denied must not report serving PLMN as active operator
        at.handle('AT+COPS?')
        at.lines.assert_called_once_with(['+COPS: 0'])

        # Registered on GSM vs LTE reports matching AcT
        m.reg[2] = b'\x03\x02\x02'
        at.lines.reset_mock()
        at.handle('AT+COPS?')
        at.lines.assert_called_once_with(['+COPS: 0,2,"26203",3'])

        m.reg[3] = b'\x21\x03\x02'
        at.lines.reset_mock()
        at.handle('AT+COPS?')
        at.lines.assert_called_once_with(['+COPS: 0,2,"26203",7'])

        # Manual then AUTO 8-byte IPC 08/02 payloads
        at.handle('AT+COPS=1,2,"26203",7')
        m.request.assert_called_with(0x08, 0x02, 3, b'\x0326203#\x21', timeout=15.0)
        at.ok.assert_called_once()
        self.assertEqual(m.cops_mode, 1)

        at.ok.reset_mock()
        at.handle('AT+COPS=0')
        m.request.assert_called_with(0x08, 0x02, 3, b'\x02\x00\x00\x00\x00\x00\x00\xff')
        at.ok.assert_called_once()
        self.assertEqual(m.cops_mode, 0)

        # Boot-time stale 08/02 mode 0x05 is synchronized to AUTO (0x02)
        m.request.reset_mock()
        m.request.side_effect = [b'\x05', b'']
        self.assertTrue(m.sync_plmn_auto())
        self.assertEqual(m.request.call_args_list[0].args, (0x08, 0x02, 2))
        self.assertEqual(m.request.call_args_list[1].args, (0x08, 0x02, 3, b'\x02\x00\x00\x00\x00\x00\x00\xff'))

    def test_emm_and_gmm_reject_causes_map_to_denied_stat_3(self):
        """dom=1 EMM rejects and dom=3 fail_cause != 0 map reg_stat(3) to denied (3) until registered."""
        m = Modem.__new__(Modem)
        m.resp, m.trace, m.trace_seq = {}, [], 0
        m.reg = {1: None, 2: None, 3: b'\x21\x03\x07' + b'\x00' * 8}
        m.reg_dirty = set()
        m.sms, m.telephony = None, None
        m.voice = Mock()
        m.voice.handle.return_value = False

        # LTE limited with fail_cause=0 stays unknown (4)
        self.assertEqual(m.reg_stat(3), 4)

        # LTE EMM reject #14 on dom=1 upgrades dom=3 to denied (3) and marks dirty
        m.on_ipc(0x08, 0x05, 3, 0, 1, b'\x21\x01\x01\x00' + b'\xff' * 6 + b'\x0e')
        self.assertEqual(m.reg_stat(3), 3)
        self.assertIn(3, m.reg_dirty)

        # Registration clears stale EMM reject
        m.reg_dirty.clear()
        m.on_ipc(0x08, 0x05, 3, 0, 2, b'\x21\x03\x02' + b'\x00' * 8)
        self.assertEqual(m.reg_stat(3), 1)
        self.assertIsNone(m.reg[1])

        # GSM GMM Reject #7 (dom=3, st=1, fail_cause=7) reports denied (3)
        m.on_ipc(0x08, 0x05, 3, 0, 3, b'\x03\x03\x01' + b'\x00' * 7 + b'\x07')
        self.assertEqual(m.reg_stat(3), 3)

    def test_cgdcont_syncs_lte_attach_profile_bounded_without_apn_file(self):
        """AT+CGDCONT=1 sends 0d/14 once per unique (apn, ptype) when SIM is unlocked."""
        self.m.pin = 0
        self.m.attach_sent = False
        self.m._last_attach_cfg = None
        self.m._pending_attach_cfg = None

        self.at.handle('AT+CGDCONT=1,"IPV4V6","example.invalid"')
        self.assertTrue(self.m.attach_sent)
        self.assertEqual(self.m.ipc.tx.call_count, 1)
        main, sub, typ, payload = self.m.ipc.tx.call_args.args
        self.assertEqual((main, sub, typ), (0x0d, 0x14, 3))
        self.assertEqual(payload[:3], b'\x01\x01\x06')
        self.assertTrue(payload[3:].startswith(b'example.invalid\x00'))

        # Repeating the same CGDCONT must not re-send 0d/14
        self.at.handle('AT+CGDCONT=1,"IPV4V6","example.invalid"')
        self.assertEqual(self.m.ipc.tx.call_count, 1)

        # Changing protocol triggers one bounded update
        self.at.handle('AT+CGDCONT=1,"IP","example.invalid"')
        self.assertEqual(self.m.ipc.tx.call_count, 2)


unittest.main()
