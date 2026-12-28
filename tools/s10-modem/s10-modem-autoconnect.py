#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Event-driven ModemManager -> NetworkManager activation gate for s10-mobile.

NetworkManager-dispatcher (1.52.1) does not emit events on ModemManager
registration transitions. This lightweight D-Bus watcher listens to
org.freedesktop.ModemManager1 and org.freedesktop.NetworkManager signals with
zero polling timers and activates the autoconnect=false NM gsm profile ONLY
while ModemManager reports State >= MM_MODEM_STATE_REGISTERED (8).
"""

import argparse
import signal
import sys
from gi.repository import Gio, GLib

MM_BUS = 'org.freedesktop.ModemManager1'
MM_PATH = '/org/freedesktop/ModemManager1'
MM_MODEM_IFACE = 'org.freedesktop.ModemManager1.Modem'
NM_BUS = 'org.freedesktop.NetworkManager'
NM_PATH = '/org/freedesktop/NetworkManager'
NM_IFACE = 'org.freedesktop.NetworkManager'
NM_SETTINGS_PATH = '/org/freedesktop/NetworkManager/Settings'
NM_SETTINGS_IFACE = 'org.freedesktop.NetworkManager.Settings'
NM_CON_IFACE = 'org.freedesktop.NetworkManager.Settings.Connection'
NM_DEV_IFACE = 'org.freedesktop.NetworkManager.Device'
NM_ACTIVE_IFACE = 'org.freedesktop.NetworkManager.Connection.Active'
DBUS_OM_IFACE = 'org.freedesktop.DBus.ObjectManager'
DBUS_PROPS_IFACE = 'org.freedesktop.DBus.Properties'

MM_MODEM_STATE_REGISTERED = 8
NM_DEVICE_STATE_UNAVAILABLE = 20
DEFAULT_PROFILE_ID = 's10-mobile'
DEFAULT_IFACE = 'ttyCP0'


def decide_autoconnect_action(
    modem_state,
    wwan_enabled,
    nm_device_available,
    active_con_path,
    attempted_for_reg,
):
    """Pure state decision for registration-gated NM profile activation.

    Returns (action, new_attempted_for_reg) where action is one of:
    'activate', 'deactivate', or 'noop'.
    """
    if modem_state is None or modem_state < MM_MODEM_STATE_REGISTERED:
        if active_con_path:
            return 'deactivate', False
        return 'noop', False

    if not wwan_enabled or not nm_device_available:
        return 'noop', attempted_for_reg

    if active_con_path:
        return 'noop', True

    if modem_state == MM_MODEM_STATE_REGISTERED and not attempted_for_reg:
        return 'activate', True

    return 'noop', attempted_for_reg


class ModemAutoconnectWatcher:
    def __init__(self, bus, profile_id=DEFAULT_PROFILE_ID, iface=DEFAULT_IFACE):
        self.bus = bus
        self.profile_id = profile_id
        self.iface = iface
        self.loop = GLib.MainLoop()
        self.attempted_for_reg = False
        self._subs = []

    def _call(self, dest, path, iface, method, params=None, reply_type=None):
        return self.bus.call_sync(
            dest, path, iface, method, params, reply_type,
            Gio.DBusCallFlags.NONE, 5000, None,
        )

    def _get_prop(self, dest, path, iface, prop):
        res = self._call(
            dest, path, DBUS_PROPS_IFACE, 'Get',
            GLib.Variant('(ss)', (iface, prop)), GLib.VariantType('(v)'),
        )
        return res.unpack()[0]

    def _get_modem_state(self):
        try:
            res = self._call(
                MM_BUS, MM_PATH, DBUS_OM_IFACE, 'GetManagedObjects',
                None, GLib.VariantType('(a{oa{sa{sv}}})'),
            )
            objects = res.unpack()[0]
        except GLib.Error:
            return None
        fallback = None
        for path in sorted(objects):
            props = objects[path].get(MM_MODEM_IFACE)
            if not props:
                continue
            if props.get('Device') == 's10-modem' or props.get('PrimaryPort') == self.iface:
                return props.get('State')
            if fallback is None:
                fallback = props.get('State')
        return fallback

    def _find_profile_path(self):
        try:
            conns = self._call(
                NM_BUS, NM_SETTINGS_PATH, NM_SETTINGS_IFACE, 'ListConnections',
                None, GLib.VariantType('(ao)'),
            ).unpack()[0]
        except GLib.Error:
            return None
        for cpath in conns:
            try:
                settings = self._call(
                    NM_BUS, cpath, NM_CON_IFACE, 'GetSettings',
                    None, GLib.VariantType('(a{sa{sv}})'),
                ).unpack()[0]
            except GLib.Error:
                continue
            conn = settings.get('connection', {})
            if conn.get('id') == self.profile_id and conn.get('type') == 'gsm':
                return cpath
        return None

    def _find_nm_device(self):
        try:
            devs = self._call(
                NM_BUS, NM_PATH, NM_IFACE, 'GetAllDevices',
                None, GLib.VariantType('(ao)'),
            ).unpack()[0]
        except GLib.Error:
            return None, False, None
        for dpath in devs:
            try:
                iface = self._get_prop(NM_BUS, dpath, NM_DEV_IFACE, 'Interface')
                if iface != self.iface:
                    continue
                state = self._get_prop(NM_BUS, dpath, NM_DEV_IFACE, 'State')
                ac_path = self._get_prop(NM_BUS, dpath, NM_DEV_IFACE, 'ActiveConnection')
                if ac_path == '/':
                    ac_path = None
                return dpath, (state > NM_DEVICE_STATE_UNAVAILABLE), ac_path
            except GLib.Error:
                continue
        return None, False, None

    def _is_target_active_conn(self, ac_path, conn_path):
        if not ac_path:
            return False
        if conn_path:
            try:
                c = self._get_prop(NM_BUS, ac_path, NM_ACTIVE_IFACE, 'Connection')
                return c == conn_path
            except GLib.Error:
                return False
        try:
            cid = self._get_prop(NM_BUS, ac_path, NM_ACTIVE_IFACE, 'Id')
            return cid == self.profile_id
        except GLib.Error:
            return False

    def reconcile(self):
        modem_state = self._get_modem_state()
        try:
            wwan_enabled = bool(self._get_prop(NM_BUS, NM_PATH, NM_IFACE, 'WwanEnabled'))
        except GLib.Error:
            wwan_enabled = False
        dev_path, dev_avail, dev_ac = self._find_nm_device()
        conn_path = self._find_profile_path()
        active_con = dev_ac if self._is_target_active_conn(dev_ac, conn_path) else None

        action, self.attempted_for_reg = decide_autoconnect_action(
            modem_state, wwan_enabled, dev_avail, active_con, self.attempted_for_reg,
        )
        if action == 'activate':
            if not conn_path or not dev_path:
                print(f's10-modem-autoconnect: profile={self.profile_id} or device={self.iface} missing', flush=True)
                return
            try:
                self._call(
                    NM_BUS, NM_PATH, NM_IFACE, 'ActivateConnection',
                    GLib.Variant('(ooo)', (conn_path, dev_path, '/')),
                    GLib.VariantType('(o)'),
                )
                print(f's10-modem-autoconnect: activated {self.profile_id} on {self.iface} (state={modem_state})', flush=True)
            except GLib.Error as e:
                print(f's10-modem-autoconnect: ActivateConnection failed: {e.message}', flush=True)
        elif action == 'deactivate' and active_con:
            try:
                self._call(
                    NM_BUS, NM_PATH, NM_IFACE, 'DeactivateConnection',
                    GLib.Variant('(o)', (active_con,)),
                )
                print(f's10-modem-autoconnect: deactivated {self.profile_id} (state={modem_state})', flush=True)
            except GLib.Error as e:
                print(f's10-modem-autoconnect: DeactivateConnection failed: {e.message}', flush=True)

    def _on_signal(self, *_args):
        self.reconcile()

    def stop(self):
        for sid in self._subs:
            self.bus.signal_unsubscribe(sid)
        self._subs.clear()
        if self.loop.is_running():
            self.loop.quit()
        return False

    def run(self):
        self._subs.append(self.bus.signal_subscribe(
            MM_BUS, DBUS_OM_IFACE, 'InterfacesAdded', MM_PATH,
            None, Gio.DBusSignalFlags.NONE, self._on_signal,
        ))
        self._subs.append(self.bus.signal_subscribe(
            MM_BUS, DBUS_OM_IFACE, 'InterfacesRemoved', MM_PATH,
            None, Gio.DBusSignalFlags.NONE, self._on_signal,
        ))
        self._subs.append(self.bus.signal_subscribe(
            MM_BUS, MM_MODEM_IFACE, 'StateChanged', None,
            None, Gio.DBusSignalFlags.NONE, self._on_signal,
        ))
        self._subs.append(self.bus.signal_subscribe(
            MM_BUS, DBUS_PROPS_IFACE, 'PropertiesChanged', None,
            MM_MODEM_IFACE, Gio.DBusSignalFlags.NONE, self._on_signal,
        ))
        self._subs.append(self.bus.signal_subscribe(
            NM_BUS, DBUS_PROPS_IFACE, 'PropertiesChanged', NM_PATH,
            NM_IFACE, Gio.DBusSignalFlags.NONE, self._on_signal,
        ))
        self._subs.append(self.bus.signal_subscribe(
            NM_BUS, NM_DEV_IFACE, 'StateChanged', None,
            None, Gio.DBusSignalFlags.NONE, self._on_signal,
        ))
        GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, signal.SIGTERM, self.stop)
        GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, signal.SIGINT, self.stop)
        self.reconcile()
        self.loop.run()
        return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description='Event-driven registration-gated WWAN activation')
    ap.add_argument('--profile', default=DEFAULT_PROFILE_ID)
    ap.add_argument('--iface', default=DEFAULT_IFACE)
    ap.add_argument('--once', action='store_true', help='Run one reconcile pass and exit')
    args = ap.parse_args(argv)
    bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
    watcher = ModemAutoconnectWatcher(bus, profile_id=args.profile, iface=args.iface)
    if args.once:
        watcher.reconcile()
        return 0
    return watcher.run()


if __name__ == '__main__':
    sys.exit(main())
