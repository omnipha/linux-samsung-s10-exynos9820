#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Enable the Samsung Galaxy S10 modem once per boot when a SIM is present.

Idempotent oneshot helper:
- no-op when already enabled/enabling/registered or PIN-locked
- no-op when SIM is absent
- bounded D-Bus signal wait during cold-boot SIM probe (no periodic retry)
- never activates a data connection or attaches packet service
"""

import argparse
import sys
from gi.repository import Gio, GLib

MM_BUS = 'org.freedesktop.ModemManager1'
MM_PATH = '/org/freedesktop/ModemManager1'
MM_MODEM_IFACE = 'org.freedesktop.ModemManager1.Modem'
DBUS_OM_IFACE = 'org.freedesktop.DBus.ObjectManager'
DBUS_PROPS_IFACE = 'org.freedesktop.DBus.Properties'

MM_MODEM_STATE_FAILED = -1
MM_MODEM_STATE_UNKNOWN = 0
MM_MODEM_STATE_INITIALIZING = 1
MM_MODEM_STATE_LOCKED = 2
MM_MODEM_STATE_DISABLED = 3
MM_MODEM_STATE_DISABLING = 4
MM_MODEM_STATE_ENABLING = 5


def select_s10_modem(objects):
    """Return (path, props) for the s10-modem ModemManager object, or (None, None)."""
    fallback = None
    for path in sorted(objects):
        ifaces = objects[path]
        props = ifaces.get(MM_MODEM_IFACE)
        if not props:
            continue
        if props.get('Device') == 's10-modem' or props.get('PrimaryPort') == 'ttyCP0':
            return path, props
        if fallback is None:
            fallback = (path, props)
    return fallback if fallback is not None else (None, None)


def decide_enable_action(props):
    """Decide one-shot enable action from ModemManager Modem properties."""
    if not props:
        return 'wait'
    state = props.get('State', MM_MODEM_STATE_UNKNOWN)
    if state >= MM_MODEM_STATE_ENABLING:
        return 'noop_enabled'
    if state == MM_MODEM_STATE_LOCKED:
        return 'noop_locked'
    if state == MM_MODEM_STATE_DISABLED:
        sim = props.get('Sim', '/')
        if sim and sim != '/':
            return 'enable'
        return 'noop_no_sim'
    return 'wait'


def _unpack_objects(raw):
    out = {}
    for path, ifaces in raw.items():
        out[path] = dict(ifaces)
    return out


class OneShotEnabler:
    def __init__(self, bus, timeout_s=35.0):
        self.bus = bus
        self.timeout_s = timeout_s
        self.loop = GLib.MainLoop()
        self.done = False
        self.rc = 0
        self._subs = []
        self._timer_id = None

    def _get_objects(self):
        res = self.bus.call_sync(
            MM_BUS, MM_PATH, DBUS_OM_IFACE, 'GetManagedObjects',
            None, GLib.VariantType('(a{oa{sa{sv}}})'),
            Gio.DBusCallFlags.NONE, 5000, None,
        )
        return _unpack_objects(res.unpack()[0])

    def _enable_modem(self, path):
        self.bus.call_sync(
            MM_BUS, path, MM_MODEM_IFACE, 'Enable',
            GLib.Variant('(b)', (True,)), None,
            Gio.DBusCallFlags.NONE, 15000, None,
        )

    def _finish(self, msg, rc=0):
        if self.done:
            return
        self.done = True
        self.rc = rc
        print(msg, flush=True)
        for sid in self._subs:
            self.bus.signal_unsubscribe(sid)
        self._subs.clear()
        if self._timer_id is not None:
            GLib.source_remove(self._timer_id)
            self._timer_id = None
        if self.loop.is_running():
            self.loop.quit()

    def evaluate(self):
        if self.done:
            return True
        try:
            objects = self._get_objects()
        except GLib.Error as e:
            if self.timeout_s <= 0:
                self._finish(f's10-modem-enable: ModemManager unavailable ({e.message}); no-op')
                return True
            return False
        path, props = select_s10_modem(objects)
        action = decide_enable_action(props)
        if action == 'enable':
            try:
                self._enable_modem(path)
                self._finish(f's10-modem-enable: enabled {path} (SIM present)')
            except GLib.Error as e:
                # Re-check in case NetworkManager enabled the modem concurrently.
                try:
                    _, cur_props = select_s10_modem(self._get_objects())
                except GLib.Error:
                    cur_props = None
                if decide_enable_action(cur_props) == 'noop_enabled':
                    self._finish(
                        f's10-modem-enable: {path} already enabled during race '
                        f'(state={cur_props.get("State")}); no-op'
                    )
                else:
                    self._finish(f's10-modem-enable: Enable({path}) failed: {e.message}', rc=1)
            return True
        if action == 'noop_enabled':
            self._finish(f's10-modem-enable: {path} already enabled (state={props.get("State")}); no-op')
            return True
        if action == 'noop_locked':
            self._finish(f's10-modem-enable: {path} SIM PIN locked; no-op')
            return True
        if action == 'noop_no_sim':
            self._finish(f's10-modem-enable: {path} SIM absent; no-op')
            return True
        return False

    def _on_signal(self, *_args):
        self.evaluate()

    def _on_timeout(self):
        self._timer_id = None
        if not self.evaluate():
            self._finish('s10-modem-enable: no SIM-ready modem within timeout; no-op')
        return False

    def run(self):
        if self.evaluate():
            return self.rc
        if self.timeout_s <= 0:
            self._finish('s10-modem-enable: modem not ready; no-op')
            return self.rc
        self._subs.append(self.bus.signal_subscribe(
            MM_BUS, DBUS_OM_IFACE, 'InterfacesAdded', MM_PATH,
            None, Gio.DBusSignalFlags.NONE, self._on_signal,
        ))
        self._subs.append(self.bus.signal_subscribe(
            MM_BUS, DBUS_PROPS_IFACE, 'PropertiesChanged', None,
            MM_MODEM_IFACE, Gio.DBusSignalFlags.NONE, self._on_signal,
        ))
        self._subs.append(self.bus.signal_subscribe(
            MM_BUS, MM_MODEM_IFACE, 'StateChanged', None,
            None, Gio.DBusSignalFlags.NONE, self._on_signal,
        ))
        self._timer_id = GLib.timeout_add_seconds(int(max(1, round(self.timeout_s))), self._on_timeout)
        # Re-check after subscribing to close any signal race before mainloop entry.
        if not self.evaluate():
            self.loop.run()
        return self.rc


def main(argv=None):
    ap = argparse.ArgumentParser(description='One-shot boot modem enabler')
    ap.add_argument('--timeout', type=float, default=35.0,
                    help='Max seconds to wait for SIM-ready modem via D-Bus signals')
    args = ap.parse_args(argv)
    bus = Gio.bus_get_sync(Gio.BusType.SYSTEM, None)
    return OneShotEnabler(bus, timeout_s=args.timeout).run()


if __name__ == '__main__':
    sys.exit(main())
