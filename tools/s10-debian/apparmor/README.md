# `tools/s10-debian/apparmor`: AppArmor Policy for `beyond2lte` (#472)

Device-local AppArmor profiles, `local/` overrides, systemd attachment drop-ins,
and offline validation tests for Galaxy S10+ (`beyond2lte`, Debian `trixie` +
`keel`/`deck`/`rudder`).

## Contents

- `profiles/usr.sbin.avahi-daemon` — enforces confinement on `avahi-daemon`
  (mDNS/DNS-SD daemon).
- `profiles/usr.libexec.bluetooth.bluetoothd` — enforces confinement on BlueZ
  `bluetoothd`.
- `profiles/usr.libexec.iio-sensor-proxy` — enforces confinement on
  `iio-sensor-proxy` (SSP IIO sensors).
- `profiles/usr.libexec.feedbackd` — enforces confinement on `feedbackd`
  (`/dev/input/event*` haptics).
- `profiles/usr.local.bin.rudder` — enforces confinement on `rudder` (Wayland OSK).
- `profiles/s10-gnss-geoclue` + `systemd/10-apparmor-s10-gnss-geoclue.conf` —
  enforces confinement on `s10-gnss-geoclue` across `#!/usr/bin/env python3` via
  `AppArmorProfile=-s10-gnss-geoclue`.
- `local/usr.libexec.geoclue` — local override extending Debian's enforced
  `/usr/libexec/geoclue` profile with `@{run}/gps-share.sock` access for
  `s10-gnss-geoclue`.

See [`Documentation/beyond2lte/apparmor-472.md`](../../../Documentation/beyond2lte/apparmor-472.md)
for the full policy rationale (including why `greetd`, `keel`, `deck`,
`chromium`, `ModemManager`, `s10modemd`, `s10-sensorhub`, and `s10-gnss-gpsd`
remain unconfined) and on-device measurement records.

## Test & Install

```sh
make -C tools/s10-debian/apparmor test
sudo make -C tools/s10-debian/apparmor install
sudo systemctl daemon-reload
sudo systemctl reload apparmor.service
```
