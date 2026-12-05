# Bluetooth D-Bus Restart Resilience & `Pairable` Default (`beyond2lte`, Issue #237)

Ensures `bluetooth.service` (`bluetoothd`) automatically recovers across
system D-Bus (`dbus-broker`) restarts and transient exits, and keeps
`Pairable: yes` enabled by default on cold boot and after restarts.

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause (`measured` + `in-tree`)

- `/usr/lib/systemd/system/bluetooth.service` has `#Restart=on-failure`
  commented out and no `BindsTo=dbus.service` / `After=dbus.service` unit
  binding, so `bluetoothd` exits without restarting when `dbus-broker` restarts
  or drops connections.
- `/etc/bluetooth/main.conf` leaves `#AlwaysPairable = false` and
  `#PairableTimeout = 0` commented out, causing `bluetoothctl show` to report
  `Pairable: no` on cold boot and after `bluetoothd` restarts.

---

## 2. Implementation (`in-tree`)

- **`tools/s10-bt/bluetooth-dbus-resilience.conf`** (installed to
  `/etc/systemd/system/bluetooth.service.d/10-s10-dbus-resilience.conf`):
  - `[Unit]`: `After=dbus.service`, `BindsTo=dbus.service`,
    `StartLimitIntervalSec=60s`, `StartLimitBurst=10`.
  - `[Service]`: `Restart=always`, `RestartSec=3s`.
- **`tools/s10-bt/s10-bt-bluez-config.sh`** (installed to
  `/usr/local/sbin/s10-bt-bluez-config`):
  - Idempotent helper ensuring `AlwaysPairable = true` and
    `PairableTimeout = 0` under `[General]` in `/etc/bluetooth/main.conf`.
  - Invoked during `make -C tools/s10-bt install` (when `main.conf` exists) and
    via `ExecStartPre=-/usr/local/sbin/s10-bt-bluez-config` in
    `tools/s10-bt/beyond2lte-bt-setup.service` so `Pairable: yes` is preserved
    before `bluetooth.service` starts on every boot.
- **`tools/s10-bt/test-s10-bt-health.py`**:
  - Added offline tests for `bluetooth-dbus-resilience.conf`,
    `beyond2lte-bt-setup.service` `ExecStartPre`, `s10-bt-bluez-config.sh`
    idempotency, and `Makefile` coverage.

---

## 3. Verification on `mb007` (`7.2.0-rc2-g74e51ba6be8e`, `measured`)

- **Offline unit suite (`make -C tools/s10-bt test`)**: `64/64` tests passed
  (`18` setup + `16` pairing + `9` retry + `21` health);
  `sh -n tools/s10-bt/s10-bt-bluez-config.sh` exit `0`; `systemd-analyze verify`
  reported `0` unit errors on `beyond2lte-bt-setup.service` and
  `bluetooth.service`.
- **`bluetoothd` termination recovery**: killed `bluetoothd` with `SIGTERM`;
  `systemd` restarted `bluetooth.service` cleanly (`Powered: yes`,
  `PowerState: on`, `Pairable: yes`, `s10-bt-health` `status=healthy`,
  `exit_code=0`).
- **System D-Bus restart recovery (`sudo systemctl restart dbus-broker`)**:
  - `bluetoothd` restarted and reached `Powered: yes`, `PowerState: on`,
    `Pairable: yes` in **`3.00 s`** (`< 30 s` target).
  - `s10-bt-health`: `bdaddr_class=valid-unicast-global`, `matches_target=yes`,
    `status=healthy`, `exit_code=0`.
  - `bluetoothctl --timeout 4 scan on` actively discovered nearby BLE devices.
  - `NetworkManager`, `wpa_supplicant`, and `bluetooth` all returned `active`;
    `wlan0` stayed `UP` with `0%` gateway ping loss (`2/2` packets).
- **Cold-boot verification on promoted default `7.2.0-rc2-g74e51ba6be8e` (`pmos-s10-prod-74e51ba6b.conf`)**:
  - `beyond2lte-bt-setup.service` (`ExecStartPre=/usr/local/sbin/s10-bt-bluez-config` + `ExecStart=/usr/local/sbin/s10-bt-setup-boot`) exited `0/SUCCESS`; `bluetooth.service` started with `/etc/systemd/system/bluetooth.service.d/10-s10-dbus-resilience.conf` active (`running`).
  - `bluetoothctl show`: `Powered: yes`, `PowerState: on`, `Pairable: yes`.
  - `s10-bt-health`: `adapter_present=yes`, `powered=yes`, `power_state=on`, `pairable=yes`, `address_type=public`, `bdaddr_class=valid-unicast-global`, `bdaddr_is_default=no`, `matches_target=yes`, `powered_flips=0`, `status=healthy`, `exit_code=0`.
  - `bluetoothctl --timeout 4 scan on` discovered nearby BLE devices cleanly.
  - Companion cold-boot checks: `mb007-audio-route.service` `0/SUCCESS` (`S10` and `S10Mic` present, capture-only `arecord` `48,000` frames with `ch0_rms=52.60`, `ch1_rms=86.48`, no playback), `wlan0` `UP` (`0%` gateway ping loss), `/sys/fs/pstore` empty.
