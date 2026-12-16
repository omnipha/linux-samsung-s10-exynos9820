# `beyond2lte`: Fix `ModemManager` `Unsupported subsystem: platform` Warning (Issue #484)

Elimination of the `<wrn> [modem0] couldn't build device ids: Unsupported subsystem: platform`
warning in `ModemManager` (`1.24.0-1+deb13u1`) on Galaxy S10+ (`beyond2lte`, unit
`mb007`, kernel `7.3.8-gf5f4122be0a6`) for
[omnipha/linux-samsung-s10-exynos9820#484](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/484).

Every statement below is either **measured** (directly observed on `mb007`) or
**in-tree** (verified in repository source or Debian's `modemmanager`
`1.24.0-1+deb13u1` source).

---

## 1. Root Cause (`measured` + `in-tree`)

- On every boot, `ModemManager` logs:
  ```text
  ModemManager: <wrn> [modem0] couldn't build device ids: Unsupported subsystem: platform
  ```
- In Debian's `modemmanager` `1.24.0-1+deb13u1` (`src/mm-broadband-modem.c` and
  `src/mm-iface-modem-firmware.c`):
  1. `S10Modem` ([`tools/s10-modem/mm-plugin-s10.c`](../../tools/s10-modem/mm-plugin-s10.c))
     subclasses `MMBroadbandModem`, which implements `MMIfaceModemFirmware`
     via `mm_iface_modem_firmware_load_update_settings_in_port()`.
  2. That default handler returns an `MMFirmwareUpdateSettings` object with
     `method = MM_MODEM_FIRMWARE_UPDATE_METHOD_NONE` and `device_ids = NULL`.
  3. `load_update_settings_ready()` sees `device_ids == NULL` and falls back to
     `mm_iface_firmware_build_generic_device_ids()`, which only accepts `"USB"`
     and `"PCI"` physdev subsystems.
  4. Because `s10-modem` is a platform device (`/sys/devices/platform/s10-modem`,
     tagged in [`78-s10-modem.rules`](../../tools/s10-modem/78-s10-modem.rules)
     with `ENV{ID_MM_PHYSDEV_UID}="s10-modem"`), `mm_kernel_device_get_physdev_subsystem()`
     returns `"platform"`, causing `mm_iface_firmware_build_generic_device_ids()`
     to fail with `"Unsupported subsystem: platform"`, log the warning, and clear
     `UpdateSettings` back to `(0, {})`.

---

## 2. Implementation (`in-tree`)

- [`tools/s10-modem/mm-plugin-s10.c`](../../tools/s10-modem/mm-plugin-s10.c):
  - Implemented `MM_TYPE_IFACE_MODEM_FIRMWARE` on `S10Modem`
    (`iface_modem_firmware_init()` -> `firmware_load_update_settings()` /
    `firmware_load_update_settings_finish()`).
  - Returns `MMFirmwareUpdateSettings` with
    `MM_MODEM_FIRMWARE_UPDATE_METHOD_NONE` and an explicit device ID built from
    `mm_kernel_device_get_physdev_subsystem()` and
    `mm_kernel_device_get_physdev_uid()` (tagged by
    [`78-s10-modem.rules`](../../tools/s10-modem/78-s10-modem.rules)):
    `"PLATFORM\\S10-MODEM"`.
  - Because `device_ids` is already populated, `load_update_settings_ready()`
    skips `mm_iface_firmware_build_generic_device_ids()` and proceeds cleanly to
    `add_generic_version()`.

---

## 3. Verification on `mb007` (`measured`)

### 3.1 Pre-reboot `ModemManager` restart (`7.3.8-gf5f4122be0a6`)

- Built `libmm-plugin-s10.so` via
  [`build-mm-plugin.sh`](../../tools/s10-modem/build-mm-plugin.sh) against
  Debian trixie `modemmanager` `1.24.0-1+deb13u1` source (`-Wall -Wextra -Werror`)
  and installed to `/usr/lib/aarch64-linux-gnu/ModemManager/libmm-plugin-s10.so`.
- Restarted `ModemManager.service` (`PID 13517`):
  - `journalctl -u ModemManager` shows `0` `Unsupported subsystem: platform` or
    `couldn't build device ids` warnings.
  - `mmcli -L` lists `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`
    (`plugin: s10`, `primary port: ttyCP0`, `ports: rmnet0 (net), ttyCP0 (at)`,
    `firmware revision: G975FXXSGHWC2`, `state: failed`, `failed reason: sim-missing`).
  - `busctl get-property org.freedesktop.ModemManager1 /org/freedesktop/ModemManager1/Modem/0 org.freedesktop.ModemManager1.Modem.Firmware UpdateSettings`
    returns `(ua{sv}) 0 2 "device-ids" as 1 "PLATFORM\\S10-MODEM" "version" s "G975FXXSGHWC2"`.
- `make -C tools/s10-modem check`: `57/57` unit tests (`17` `test-daemon` + `20`
  `test-sms` + `20` `test-telephony-policy`), `py_compile`, and `sh -n` passed.

### 3.2 Fresh default boot (`7.3.8-gf5f4122be0a6`, `boot_id=7fede2fa-a565-4149-8398-c7fa57e2c528`)

- Clean default `debian-s10.conf` boot (`uname -r == 7.3.8-gf5f4122be0a6`):
  - `sudo journalctl -u ModemManager -b | grep -c 'Unsupported subsystem'` == `0` (down from `1`).
  - `ModemManager` (`PID 6124`) creates `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F` (`plugin: s10`, `primary port: ttyCP0`, `ports: rmnet0 (net), ttyCP0 (at)`, `firmware revision: G975FXXSGHWC2`, `state: failed`, `failed reason: sim-missing`). Two benign `[plugin-manager] task 1: port context already scheduled` warnings occur when `ttyCP0` and `rmnet0` probe together before `sim-missing`.
  - `busctl get-property org.freedesktop.ModemManager1 /org/freedesktop/ModemManager1/Modem/0 org.freedesktop.ModemManager1.Modem.Firmware UpdateSettings` returns `(ua{sv}) 0 2 "device-ids" as 1 "PLATFORM\\S10-MODEM" "version" s "G975FXXSGHWC2"`.
- System & daemon regression check on the same boot:
  - `systemd-analyze`: `16.568s (firmware) + 5.262s (loader) + 4.929s (kernel) + 4.870s (userspace) = 31.631s` (`graphical.target` `4.861s`).
  - `systemctl is-system-running == running`, `0` failed units (`system`, `user@1000`, `user@10000`), `s10-sensorhub`, `s10-gnss-gpsd`, `s10-gnss-geoclue`, `s10modemd`, `s10-cp-bringup`, `ModemManager` all active.
  - `dmesg -l err,crit,alert,emerg`, `journalctl -b -p err..emerg`, and `/sys/fs/pstore/` empty; `debian-s10-boot-health-gate` `healthy` (`0/5`), `s10-bt-health --json` `healthy` (`exit_code=0`), `card1-DSI-1` `connected`.
  - `make -C tools/s10-modem check`: `57/57` unit tests, `py_compile`, and `sh -n` passed.
