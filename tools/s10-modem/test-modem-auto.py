#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Unit tests for s10-modem-enable, s10-modem-autoconnect, and s10-mobile.nmconnection."""

import configparser
import importlib.util
import os
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))


def _load_mod(name, filename):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, filename))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


enable_mod = _load_mod('s10_modem_enable', 's10-modem-enable.py')
auto_mod = _load_mod('s10_modem_autoconnect', 's10-modem-autoconnect.py')


class ModemAutoTests(unittest.TestCase):
    def test_select_s10_modem_prefers_s10_device_or_ttycp0(self):
        objs = {
            '/org/freedesktop/ModemManager1/Modem/0': {
                enable_mod.MM_MODEM_IFACE: {'Device': 'other', 'PrimaryPort': 'ttyUSB0', 'State': 3},
            },
            '/org/freedesktop/ModemManager1/Modem/1': {
                enable_mod.MM_MODEM_IFACE: {'Device': 's10-modem', 'PrimaryPort': 'ttyCP0', 'State': 3},
            },
        }
        path, props = enable_mod.select_s10_modem(objs)
        self.assertEqual(path, '/org/freedesktop/ModemManager1/Modem/1')
        self.assertEqual(props['PrimaryPort'], 'ttyCP0')

    def test_decide_enable_action_idempotent_and_sim_gated(self):
        self.assertEqual(enable_mod.decide_enable_action(None), 'wait')
        self.assertEqual(enable_mod.decide_enable_action({'State': -1, 'Sim': '/'}), 'wait')
        self.assertEqual(enable_mod.decide_enable_action({'State': 1, 'Sim': '/'}), 'wait')
        self.assertEqual(enable_mod.decide_enable_action({'State': 2, 'Sim': '/SIM/0'}), 'noop_locked')
        self.assertEqual(enable_mod.decide_enable_action({'State': 3, 'Sim': '/'}), 'noop_no_sim')
        self.assertEqual(
            enable_mod.decide_enable_action({'State': 3, 'Sim': '/org/freedesktop/ModemManager1/SIM/0'}),
            'enable',
        )
        for st in (5, 6, 7, 8, 11):
            self.assertEqual(
                enable_mod.decide_enable_action({'State': st, 'Sim': '/org/freedesktop/ModemManager1/SIM/0'}),
                'noop_enabled',
            )

    def test_decide_autoconnect_never_activates_while_unregistered(self):
        for st in (None, -1, 0, 1, 2, 3, 5, 6, 7):
            action, attempted = auto_mod.decide_autoconnect_action(st, True, True, None, False)
            self.assertEqual(action, 'noop')
            self.assertFalse(attempted)

    def test_decide_autoconnect_activates_only_when_registered_and_bounds_retries(self):
        # Unregistered -> registered: activates once
        action, attempted = auto_mod.decide_autoconnect_action(8, True, True, None, False)
        self.assertEqual(action, 'activate')
        self.assertTrue(attempted)

        # Staying registered without active connection does not retry-loop
        action, attempted = auto_mod.decide_autoconnect_action(8, True, True, None, True)
        self.assertEqual(action, 'noop')
        self.assertTrue(attempted)

        # Already active -> noop
        action, attempted = auto_mod.decide_autoconnect_action(11, True, True, '/Active/1', True)
        self.assertEqual(action, 'noop')
        self.assertTrue(attempted)

        # Dropping below registered while active -> deactivate and clear latch
        action, attempted = auto_mod.decide_autoconnect_action(6, True, True, '/Active/1', True)
        self.assertEqual(action, 'deactivate')
        self.assertFalse(attempted)

        # WWAN disabled or device unavailable -> never activates
        action, attempted = auto_mod.decide_autoconnect_action(8, False, True, None, False)
        self.assertEqual(action, 'noop')
        self.assertFalse(attempted)
        action, attempted = auto_mod.decide_autoconnect_action(8, True, False, None, False)
        self.assertEqual(action, 'noop')
        self.assertFalse(attempted)

    def test_nmconnection_profile_defaults(self):
        cp = configparser.ConfigParser(interpolation=None)
        with open(os.path.join(HERE, 's10-mobile.nmconnection'), 'r', encoding='utf-8') as f:
            cp.read_file(f)
        self.assertEqual(cp.get('connection', 'id'), 's10-mobile')
        self.assertEqual(cp.get('connection', 'type'), 'gsm')
        self.assertEqual(cp.get('connection', 'autoconnect'), 'false')
        self.assertEqual(cp.get('connection', 'interface-name'), 'ttyCP0')
        self.assertEqual(cp.get('gsm', 'auto-config'), 'true')
        self.assertFalse(cp.has_option('gsm', 'apn'))

    def test_systemd_units_avoid_multi_user_cp_bringup_cycle(self):
        # s10-cp-bringup.timer is After=graphical.target multi-user.target, so
        # modem boot helpers pulled by multi-user.target must disable default
        # Before=multi-user.target ordering and must not pull s10modemd.service.
        for unit in ('s10-modem-enable.service', 's10-modem-autoconnect.service'):
            cp = configparser.ConfigParser(interpolation=None)
            with open(os.path.join(HERE, unit), 'r', encoding='utf-8') as f:
                cp.read_file(f)
            self.assertEqual(cp.get('Unit', 'DefaultDependencies'), 'no', unit)
            after = cp.get('Unit', 'After').split()
            self.assertIn('multi-user.target', after, unit)
            self.assertIn('graphical.target', after, unit)
            self.assertIn('ModemManager.service', after, unit)
            self.assertIn('NetworkManager.service', after, unit)
            wants = cp.get('Unit', 'Wants').split()
            self.assertNotIn('s10modemd.service', wants, unit)
            self.assertEqual(cp.get('Install', 'WantedBy'), 'multi-user.target', unit)


if __name__ == '__main__':
    unittest.main()
