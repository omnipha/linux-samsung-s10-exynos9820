# GLib Warning Filter Shim for `samsung,beyond2lte`

`libbeyond2lte-glib-log-filter.so` intercepts `g_log()` in targeted Debian
`trixie` system daemons to suppress two known upstream false-positive warnings
without patching distribution binaries (surviving `apt` upgrades):

1. **`iio-sensor-proxy` (`3.7-3`, `BEYOND2LTE_LOG_SUPPRESS=iio-not-switch`)**:
   `iio-sensor-proxy` `3.7` runs `input_proximity.discover()` on `iio` subsystem
   devices before checking whether the device is on the `input` subsystem (fixed
   upstream in `iio-sensor-proxy` `master`), logging
   `Not a switch [/sys/devices/.../iio:device*/../capabilities/sw]`. Real
   `input` subsystem warnings are still emitted.
2. **`upowerd` (`1.90.9-1`, `BEYOND2LTE_LOG_SUPPRESS=upower-wireless`)**:
   `upower` `1.90.9` `up_device_supply_guess_type()` does not recognize Linux
   `POWER_SUPPLY_TYPE_WIRELESS` (`"Wireless"` from `s10-mfc-charger`), logging
   `did not recognize type Wireless, please report` before immediately promoting
   the device to `UP_DEVICE_KIND_LINE_POWER` via its `online` attribute. Other
   unrecognized power supply types still warn.

## Build, Test, and Install

```sh
make -C tools/s10-debian/log-filter test
sudo make -C tools/s10-debian/log-filter install
sudo systemctl daemon-reload
```
