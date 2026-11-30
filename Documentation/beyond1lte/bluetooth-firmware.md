# Galaxy S10 (`beyond1lte`) Bluetooth patch firmware loading at boot

Automatic loading of the BCM4375 / BCM4362A2 Bluetooth patch firmware (`.hcd`)
after rootfs mount on Samsung Galaxy S10 (SM-G973F, `beyond1lte`).

**Policy:** No proprietary firmware blobs, BD/MAC addresses, serial numbers or
credentials are committed to this repository. The `.hcd` patch file stays
device-private on the unit's root filesystem.

## Why early boot runs build `0000`

On the `beyond1lte` kernel (`CONFIG_BT_HCIUART_BCM=y`, `CONFIG_BT_BCM=y`),
`hci_uart_bcm` is built into the kernel image and probes `serial0-0`
(`/soc@0/usi@108400c0/serial@10840000/bluetooth`, `brcm,bcm4329-bt`) at ~0.28 s
while the system is still in the initramfs:

```text
[    0.282346] hci_uart_bcm serial0-0: supply vbat not found, using dummy regulator
[    0.650430] Bluetooth: hci0: BCM: chip id 149
[    0.706624] Bluetooth: hci0: BCM4362A2 (000.017.017) build 0000
[    1.632898] Bluetooth: hci0: BCM: firmware Patch file not found, tried:
[    1.636306] Bluetooth: hci0: BCM: 'brcm/BCM4362A2.samsung,beyond1lte.hcd'
```

Because `btbcm_initialize()` treats a missing patch file as non-fatal, `hci0`
registers on unpatched ROM firmware (`build 0000`, `hci_revision = 0`) and does
not automatically retry once rootfs (`/lib/firmware/brcm/`) is mounted.

## Mechanism choice

Issue #96 lists two blob-free options:

- **(a) Pack `.hcd` into the local `/boot/initramfs-*` archive**
- **(b) Rebind `serial0-0` via a boot service after rootfs mount**

This implementation uses **(b)** via a POSIX shell helper
(`beyond1lte-bt-firmware`) and a `systemd` oneshot unit
(`beyond1lte-bt-firmware.service`):

- Does not modify `/boot`, boot entries or initramfs archives.
- Survives kernel updates and initramfs rebuilds without repacking proprietary
  blobs into `/boot`.
- Matches the live init system on `mb013` (Nura / postmarketOS edge runs
  `systemd 262`, not OpenRC).
- Orders itself `After=local-fs.target sys-kernel-debug.mount` and
  `Before=bluetooth.service bluetooth.target`, so `bluetoothd` starts after
  `hci0` finishes patching (~19 s over UART).
- Starts in parallel with `sshd.service` under `multi-user.target` so SSH
  bring-up is not delayed.
- Is idempotent: if `hci_revision` in debugfs is already non-zero (for example
  if a local initramfs already loaded the patch), it exits 0 without touching
  `unbind`/`bind`.
- Refuses to unbind `serial0-0` if no non-empty `.hcd` file exists under
  `/lib/firmware/brcm/` or `/usr/lib/firmware/brcm/`.

Note for OpenRC-based postmarketOS installs: the `beyond1lte-bt-firmware` helper
is plain POSIX `/bin/sh` with no systemd dependency and can be invoked directly
from an OpenRC init script (ordered `need localmount`, `before bluetooth`) or
`/etc/local.d/*.start`.

## Files

- `Documentation/beyond1lte/beyond1lte-bt-firmware` — POSIX `/bin/sh` helper
  supporting default boot run, `--status`, and `--force`.
- `Documentation/beyond1lte/beyond1lte-bt-firmware.service` — `systemd` oneshot
  unit.
- `Documentation/beyond1lte/test-beyond1lte-bt-firmware` — mock-sysfs/debugfs
  unit test suite (runs without root).

## 1. Device-private firmware prerequisite

The `.hcd` file must be installed locally on the phone's root filesystem before
the service can patch the controller. On `mb013` (SEMCO BCM4375B1 combo module),
the stock file resides on the device's `vendor` partition (`PARTLABEL=vendor`,
ext4) and is copied read-only:

```sh
sudo mkdir -p /mnt/vendor-ro /lib/firmware/brcm
sudo mount -o ro /dev/disk/by-partlabel/vendor /mnt/vendor-ro
sudo install -m 0644 /mnt/vendor-ro/firmware/bcm4375B1_semco.hcd \
  /lib/firmware/brcm/BCM4362A2.samsung,beyond1lte.hcd
sudo umount /mnt/vendor-ro
sudo rmdir /mnt/vendor-ro
```

Hardware variants with a different Wi-Fi/BT module revision (for example Murata)
must select the matching `.hcd` from their own vendor partition. Do not commit
or publish `.hcd` files.

## 2. Install and enable on `beyond1lte` (`systemd`)

From a checkout of this repository on the phone (does not touch `/boot`):

```sh
sudo install -m 0755 Documentation/beyond1lte/beyond1lte-bt-firmware \
  /usr/local/sbin/beyond1lte-bt-firmware
sudo install -m 0644 Documentation/beyond1lte/beyond1lte-bt-firmware.service \
  /etc/systemd/system/beyond1lte-bt-firmware.service
sudo systemctl daemon-reload
systemd-analyze verify /etc/systemd/system/beyond1lte-bt-firmware.service
sudo systemctl enable beyond1lte-bt-firmware.service
```

To test immediately without rebooting:

```sh
sudo /usr/local/sbin/beyond1lte-bt-firmware --status
sudo /usr/local/sbin/beyond1lte-bt-firmware --force
```

## 3. Verification commands

After a reboot (unattended boot verification):

```sh
sudo /usr/local/sbin/beyond1lte-bt-firmware --status
systemctl status beyond1lte-bt-firmware.service bluetooth.service --no-pager
dmesg | grep -E 'hci_uart_bcm|Bluetooth: hci0:'
bluetoothctl --timeout 8 scan on
```

Expected indicators:

- `beyond1lte-bt-firmware --status` reports `hci_revision=173` and `patched=yes`.
- `dmesg` shows `BCM4362A2 'brcm/BCM4362A2.samsung,beyond1lte.hcd' Patch`,
  `BCM4375B1 Beyond E43 Ant0 [Baseline: 0173]`, and
  `BCM4362A2 (000.017.017) build 0173`.
- `bluetoothctl scan` starts discovery and lists nearby devices.

## 4. Measured evidence (`mb013`, 2026-11-30)

Environment: `mb013` (SM-G973F, `beyond1lte`), kernel `7.2.0-rc2-gcf43bd497a47`,
`systemd 262`, `/lib/firmware/brcm/BCM4362A2.samsung,beyond1lte.hcd` present
(176,645 bytes, device-private).

Measured:

- Unit test suite (`./Documentation/beyond1lte/test-beyond1lte-bt-firmware`):
  20 passed, 0 failed (`sh -n` clean on both scripts).
- `systemd-analyze verify /etc/systemd/system/beyond1lte-bt-firmware.service`:
  exit 0, no warnings or ordering cycles.
- `systemctl enable beyond1lte-bt-firmware.service`: enabled under
  `bluetooth.target.wants` and `multi-user.target.wants`.
- `systemctl show beyond1lte-bt-firmware.service`:
  - `After=systemd-journald.socket local-fs.target sysinit.target system.slice sys-kernel-debug.mount basic.target`
  - `Before=shutdown.target bluetooth.target bluetooth.service multi-user.target`
- `systemctl start beyond1lte-bt-firmware.service` when already patched:
  `ActiveState=active`, `SubState=exited`, `Result=success`, skipped rebind in
  23 ms (`hci_revision=173`).
- Live forced reload (`sudo /usr/local/sbin/beyond1lte-bt-firmware --force`):
  exit 0 in 20 s; fresh `dmesg`:
  ```text
  [90438.438478] hci_uart_bcm serial0-0: supply vbat not found, using dummy regulator
  [90438.440534] hci_uart_bcm serial0-0: supply vddio not found, using dummy regulator
  [90438.794334] Bluetooth: hci0: BCM: chip id 149
  [90438.797512] Bluetooth: hci0: BCM: features 0x0f
  [90438.821588] Bluetooth: hci0: BCM4375B1
  [90438.821618] Bluetooth: hci0: BCM4362A2 (000.017.017) build 0000
  [90438.822990] Bluetooth: hci0: BCM4362A2 'brcm/BCM4362A2.samsung,beyond1lte.hcd' Patch
  [90457.567967] Bluetooth: hci0: BCM: features 0x0f
  [90457.592085] Bluetooth: hci0: BCM4375B1 Beyond E43 Ant0 [Baseline: 0173]
  [90457.592114] Bluetooth: hci0: BCM4362A2 (000.017.017) build 0173
  ```
- Post-reload `--status`: `serdev=serial0-0`, `hci=hci0`,
  `firmware=/lib/firmware/brcm/BCM4362A2.samsung,beyond1lte.hcd`,
  `hci_revision=173`, `patched=yes`.
- Post-reload `bluetoothctl`: controller `Powered: yes`, `PowerState: on`,
  `Roles: central, peripheral`; `bluetoothctl --timeout 8 scan on` reported
  `Discovery started` with 9 RSSI events and 13 discovered devices (addresses
  omitted).

Not performed:

- Unattended reboot verification on `mb013` (issue #96 item 3): not executed
  because the standing device-protection boundary forbids rebooting `mb013`.
  The service is installed and enabled on `mb013` and ready for operator-initiated
  reboot verification.
