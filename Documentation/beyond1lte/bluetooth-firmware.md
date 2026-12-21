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
  supporting default boot run, `--status`, and `--force` (including waiting for
  an active early-boot `hdev->setup()` before deciding whether to rebind).
- `Documentation/beyond1lte/beyond1lte-bt-firmware.service` — `systemd` oneshot
  unit.
- `Documentation/beyond1lte/20-beyond1lte-bt-firmware.files` — optional
  `mkinitfs` file list for `/etc/mkinitfs/files/` so local `.hcd` blobs are
  included in generated initramfs archives without committing blobs to git.
- `Documentation/beyond1lte/install-beyond1lte-bt-firmware` — installer script
  supporting `DESTDIR`, `--no-enable`, and `--pack-initramfs PATH` for
  updating an existing initramfs archive with the device-local `.hcd`.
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

## 2. Install and enable on `beyond1lte` (`systemd` + local initramfs)

From a checkout of this repository on the phone:

```sh
sudo ./Documentation/beyond1lte/install-beyond1lte-bt-firmware \
  --pack-initramfs "/boot/initramfs-$(uname -r)-beyond1lte"
```

Pass without `--pack-initramfs` if you prefer not to touch `/boot` (the
`beyond1lte-bt-firmware.service` fallback still rebinds `serial0-0` after
`local-fs.target`).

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

## 5. Post-reboot verification (`mb013`, 2026-12-01)

Environment: `mb013` (SM-G973F, `beyond1lte`), fresh operator-initiated boot
running kernel `7.2.0-rc2-g9d36288c3cee #1 SMP PREEMPT Mon Nov 30 20:06:46 CET 2026 aarch64`,
`systemd 262`, `/lib/firmware/brcm/BCM4362A2.samsung,beyond1lte.hcd` present
(176,645 bytes, mode `0644`, device-private). Installed `/usr/local/sbin/beyond1lte-bt-firmware`
and `/etc/systemd/system/beyond1lte-bt-firmware.service` verified byte-identical
to the repository copies via `cmp`.

Measured without manual steps after boot:

- Boot `dmesg` (`dmesg | grep -E 'hci_uart_bcm|Bluetooth: hci0:'`):
  ```text
  [    0.291733] hci_uart_bcm serial0-0: supply vbat not found, using dummy regulator
  [    0.297372] hci_uart_bcm serial0-0: supply vddio not found, using dummy regulator
  [    0.685283] Bluetooth: hci0: BCM: chip id 149
  [    0.699161] Bluetooth: hci0: BCM: features 0x0f
  [    0.723196] Bluetooth: hci0: BCM4375B1
  [    0.732818] Bluetooth: hci0: BCM4362A2 (000.017.017) build 0000
  [    1.686476] Bluetooth: hci0: BCM: firmware Patch file not found, tried:
  [    1.690149] Bluetooth: hci0: BCM: 'brcm/BCM4362A2.samsung,beyond1lte.hcd'
  [    1.696141] Bluetooth: hci0: BCM: 'brcm/BCM4362A2.hcd'
  [    1.699123] Bluetooth: hci0: BCM: 'brcm/BCM.samsung,beyond1lte.hcd'
  [    1.704786] Bluetooth: hci0: BCM: 'brcm/BCM.hcd'
  [    8.610620] hci_uart_bcm serial0-0: supply vbat not found, using dummy regulator
  [    8.610933] hci_uart_bcm serial0-0: supply vddio not found, using dummy regulator
  [    8.973536] Bluetooth: hci0: BCM: chip id 149
  [    8.977416] Bluetooth: hci0: BCM: features 0x0f
  [    9.002087] Bluetooth: hci0: BCM4375B1
  [    9.002127] Bluetooth: hci0: BCM4362A2 (000.017.017) build 0000
  [    9.005260] Bluetooth: hci0: BCM4362A2 'brcm/BCM4362A2.samsung,beyond1lte.hcd' Patch
  [   27.566734] Bluetooth: hci0: BCM: features 0x0f
  [   27.590793] Bluetooth: hci0: BCM4375B1 Beyond E43 Ant0 [Baseline: 0173]
  [   27.590806] Bluetooth: hci0: BCM4362A2 (000.017.017) build 0173
  ```
- Boot service execution and ordering (`journalctl -b -u beyond1lte-bt-firmware.service`
  and `systemctl show`):
  - `beyond1lte-bt-firmware.service`: `ActiveState=active`, `SubState=exited`,
    `Result=success`, `ExecMainStatus=0`; started `2026-12-01 22:59:13 CET`,
    finished `2026-12-01 22:59:33 CET` (~20 s); logged
    `rebinding serial0-0 on hci_uart_bcm using BCM4362A2.samsung,beyond1lte.hcd (previous hci=hci0, hci_revision=0)`
    followed by `hci0 on serial0-0 ready (hci_revision=173, firmware=BCM4362A2.samsung,beyond1lte.hcd)`;
    created `/run/beyond1lte-bt-firmware.done`.
  - `sshd.service`: started and active at `2026-12-01 22:59:15 CET` (not blocked
    by Bluetooth firmware patching).
  - `bluetooth.service`: started `2026-12-01 22:59:33 CET` after patch loading
    completed, `ActiveState=active`, `SubState=running` at `22:59:34 CET`.
- Status check (`sudo /usr/local/sbin/beyond1lte-bt-firmware --status`):
  `serdev=serial0-0`, `hci=hci0`,
  `firmware=/lib/firmware/brcm/BCM4362A2.samsung,beyond1lte.hcd`,
  `hci_revision=173`, `patched=yes` (matching
  `/sys/kernel/debug/bluetooth/hci0/hci_revision` = `173`).
- `bluetoothctl`: controller `Powered: yes`, `PowerState: on`,
  `Roles: central, peripheral`, `Manufacturer: 0x000f (15)`.
  `bluetoothctl --timeout 8 scan on` exited 0, reported `Discovery started`
  with 17 RSSI events and 40 unique devices observed on the first scan
  (52 RSSI events and 74 `[CHG] Device` events on a second 8 s scan), and
  `bluetoothctl devices` listed 39 nearby devices (BD addresses omitted).
- Unit test suite (`./Documentation/beyond1lte/test-beyond1lte-bt-firmware`):
  20 passed, 0 failed; `sh -n` and `systemd-analyze verify` exited 0.

## 6. Phosh UI race root cause and early-boot / baudrate fix (`mb013`, 2026-12-04, #211)

Environment: `mb013` (SM-G973F, `beyond1lte`), kernel `7.2.0-rc2-g2357922d9c22`,
`phosh 0.59.0-r1`, `gnome-bluetooth 47.2`, `bluez 5.87`, `pulseaudio 17.0`.

Measured boot timeline and UI behavior:

- On `7.2.0-rc2-g2357922d9c22` (`journalctl -b -o short-monotonic`):
  - `4.875 s`: `hci_uart_bcm` probed `serial0-0` in initramfs and logged
    `firmware Patch file not found` (only `brcmfmac` firmware was in
    `/boot/initramfs-7.2.0-rc2-g2357922d9c22-beyond1lte`).
  - `6.481 s`: `beyond1lte-bt-firmware.service` started, rebound `serial0-0`,
    and uploaded the 176,645-byte `.hcd` at `115200` bps (`max-speed` was not
    set in `arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts`), completing
    at `27.001 s` (`~20.5 s` elapsed).
  - `11.425 s -> 12.959 s`: `phosh` started and became ready (`--unlocked`),
    **14.4 s before** `bluetooth.service` started at `27.352 s`.
- Controlled reproduction (`systemctl mask/stop bluetooth` + `serial0-0` unbind
  before `systemctl restart greetd`, inspected via AT-SPI):
  - While `hci0` is absent and `bluetoothd` is stopped (matching the post-boot
    rebind window): Phosh top-bar `btinfo` indicator is hidden
    (`visible=False, showing=False`), the quick-settings Bluetooth tile is
    greyed out (`label='Bluetooth', sensitive=False`), and
    `gnome-control-center bluetooth` displays `"No Bluetooth Found"`.
  - After `beyond1lte-bt-firmware --force` (`hci_revision=173`) and
    `systemctl unmask/start bluetooth` without restarting `phosh`: `phosh` and
    `gnome-bluetooth` dynamically pick up `hci0` and `org.bluez` (`btinfo`
    becomes visible in top bar, quick-settings tile shows `'On'` and
    `sensitive=True`, `gnome-control-center` displays `"Visible as ..."` and
    `Enable` switch).
  - Opening `PhoshBtStatusPage` (`>`) with 0 paired devices displays upstream
    Phosh's `bluetooth-disabled` placeholder icon and
    `"No connectable Bluetooth Devices found"`.
  - `bluetoothctl show` reports `Pairable: no` at idle (`AlwaysPairable = false`
    default in `/etc/bluetooth/main.conf`); opening
    `gnome-control-center bluetooth` automatically sets `Pairable: yes` and
    `Discoverable: yes`.
  - `pactl list modules short` confirms `module-bluetooth-policy`,
    `module-bluetooth-discover`, and `module-bluez5-discover` are active.

Fixes applied:

1. `arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts`: added
   `max-speed = <2000000>;` to `&serial1 { bluetooth { ... }; };` (exact `6.25`
   divisor on `10840000.serial`'s 200 MHz `clk_uart_baud0`, within
   `samsung_tty.c`'s 3 Mbps limit and `hci_bcm.c`'s `0xfc18` baudrate command).
2. `Documentation/beyond1lte/beyond1lte-bt-firmware`: waits up to `BT_TIMEOUT`
   when `hci0` exists and debugfs `hci_revision` is not yet created
   (in-progress `hdev->setup()` from initramfs) so it never interrupts early
   patchram upload.
3. `Documentation/beyond1lte/20-beyond1lte-bt-firmware.files` and
   `Documentation/beyond1lte/install-beyond1lte-bt-firmware`: blob-free
   `mkinitfs` file list and installer/initramfs packer (`--pack-initramfs`).
4. `Documentation/beyond1lte/test-beyond1lte-bt-firmware`: expanded to 30
   assertions covering in-progress setup and `--pack-initramfs` (30/30 passed).

Verified on `mb013` before reboot:

- `make ARCH=arm64 LLVM=1 W=1 exynos/exynos9820-beyond1lte.dtb`: clean build
  (`52.1K`), `dtc` decompile confirmed `max-speed = <0x1e8480>;`; installed to
  `/boot/dtbs/exynos/7.2.0-rc2-g2357922d9c22-beyond1lte.dtb` (`cmp` verified).
- Installed helper, service, and `20-beyond1lte-bt-firmware.files` (`cmp`
  verified byte-identical); packed local `BCM4362A2.samsung,beyond1lte.hcd`
  into `/boot/initramfs-7.2.0-rc2-g2357922d9c22-beyond1lte` (`xz -t` and
  `cpio -t` verified).
- `systemctl restart greetd`: AT-SPI verified `phosh` top-bar `btinfo` and
  quick-settings `'On'` tile (`sensitive=True`) plus
  `gnome-control-center bluetooth` `Enable` switch active.
- Note: full OS reboot of `mb013` (to measure cold-boot timing of the new
  initramfs + `max-speed` DTB) was not triggered from inside the `mb013`-hosted
  automation session; no BR/EDR audio sink was in pairing mode on-site for an
  A2DP playback test (`LE-Bose Revolve+ SoundLink` advertised BLE standby only).

## 7. Debian 13 (`7.3.8-g096d34b20b7b`) artifact check & install (`mb013`, 2026-12-20, #211)

Environment: `mb013` (SM-G973F, `beyond1lte`), Debian GNU/Linux 13 (`trixie`),
kernel `7.3.8-g096d34b20b7b`, booted with `initramfs-7.3.8-g096d34b20b7b-fw`
(`/boot/loader/loader.conf` default `k7.3.8-g096d34b20b7b.conf`; `debian-s10.conf`
uses `initramfs-debian-s10-fw`, left untouched). UI stack: `greetd`, `keel`,
`deck`, `rudder`, `pipewire 1.4.2-1`, `bluez 5.82-1.1`.

Pre-install audit:

- Present: live DT `max-speed = 2000000` (`0x001e8480`),
  `/lib/firmware/brcm/BCM4362A2.samsung,beyond1lte.hcd` (`176,645` bytes,
  device-private), `/usr/local/sbin/s10-bt-bluez-config` (identical),
  `/etc/systemd/system/bluetooth.service.d/10-s10-dbus-resilience.conf`
  (identical), `/etc/bluetooth/main.conf` (`AlwaysPairable = true`,
  `PairableTimeout = 0`).
- Missing: `/usr/local/sbin/beyond1lte-bt-firmware`,
  `/etc/systemd/system/beyond1lte-bt-firmware.service`,
  `/etc/mkinitfs/files/20-beyond1lte-bt-firmware.files`, and `.hcd` inside
  `/boot/initramfs-7.3.8-g096d34b20b7b-fw` (`dmesg` showed ROM `build 0000`,
  `hci_revision=0`).

Installed from repo without code changes:

- Backed up `/boot/initramfs-7.3.8-g096d34b20b7b-fw` to
  `/var/backups/beyond1lte-211/initramfs-7.3.8-g096d34b20b7b-fw.pre-211`
  (`22,060,696` bytes).
- Ran `Documentation/beyond1lte/install-beyond1lte-bt-firmware --pack-initramfs /boot/initramfs-7.3.8-g096d34b20b7b-fw`
  (exit 0): all 5 installed files verified byte-identical via `cmp`;
  `systemd-analyze verify` clean; enabled under `bluetooth.target.wants` and
  `multi-user.target.wants` (`Before=bluetooth.service bluetooth.target multi-user.target`).
- Repacked `/boot/initramfs-7.3.8-g096d34b20b7b-fw` (`22,184,632` bytes,
  `xz -t` OK, `439` cpio entries including
  `usr/lib/firmware/brcm/BCM4362A2.samsung,beyond1lte.hcd` and existing
  `brcmfmac4375b1-pcie.*`). Boot entries (`issue34.conf`, `safemode.conf`,
  `fsck.conf`, `debian-s10.conf`, `k7.3.8-g096d34b20b7b.conf`, `loader.conf`)
  untouched.
- Unit tests (`./Documentation/beyond1lte/test-beyond1lte-bt-firmware`):
  `37 passed, 0 failed`; `sh -n` OK.

Live verification (no reboot):

- `systemctl start beyond1lte-bt-firmware.service`: exit 0 in `4.67 s`;
  `dmesg` patchram upload `14882.646345 -> 14884.711444` (**`2.065 s`** at
  `2000000` bps) -> `BCM4375B1 Beyond E43 Ant0 [Baseline: 0173]`,
  `BCM4362A2 (000.017.017) build 0173`.
- `--status`: `serdev=serial0-0`, `hci=hci0`,
  `firmware=/lib/firmware/brcm/BCM4362A2.samsung,beyond1lte.hcd`,
  `hci_revision=173`, `patched=yes`; idempotent re-run skipped rebind cleanly.
- `bluetooth.service` active (`MainPID=23878`), `bluetoothctl show`:
  `Powered: yes`, `PowerState: on`, `Pairable: yes`, `SupportedInstances: 16`,
  `SecondaryChannels: 1M, 2M, Coded`.
- `bluetoothctl --timeout 10 scan on`: `Discovery started`, `24` RSSI events,
  `55` unique devices seen (addresses/names omitted).

Remaining not-verified items for #211 closure (at the time of Section 7):

- **Second cold boot:** verified subsequently on `7.3.8-g0860dabd419c` (see
  Section 8).
- **A2DP playback to a physical sink:** still blocked on hardware availability
  (Section 8).

## 8. Cold-boot, D-Bus restart, and BT audio check (`mb013`, 2026-12-21, #237)

Environment: `mb013` (SM-G973F, `beyond1lte`), Debian GNU/Linux 13 (`trixie`),
kernel `7.3.8-g0860dabd419c`, boot `656af77f-c6af-4d58-bd07-1c0f0b65b89d`
(started `2026-12-21 17:29:54 CET`, `/boot/loader/loader.conf` default
`k7.3.8-g0860dabd419c.conf`). System bus is `dbus.service` (`dbus-daemon`, not
`dbus-broker.service`). Installed PR #251 files verified byte-identical via `cmp`
(`10-s10-dbus-resilience.conf`, `s10-bt-bluez-config`,
`beyond1lte-bt-firmware`, `beyond1lte-bt-firmware.service`);
`/etc/bluetooth/main.conf` contains `AlwaysPairable = true` and
`PairableTimeout = 0`. `s10-bt-health` is not installed on Debian 13.

### Post-cold-boot verification (no manual action after boot)

- Kernel `dmesg` early patchram load:
  - `2.864254 s -> 4.634785 s` (`1.771 s`): `BCM4362A2 'brcm/BCM4362A2.samsung,beyond1lte.hcd' Patch` -> `BCM4375B1 Beyond E43 Ant0 [Baseline: 0173]`, `build 0173`.
- Monotonic unit timeline (`journalctl -b -o short-monotonic` / `systemctl show`):
  - `6.406891 s -> 6.537308 s`: `beyond1lte-bt-firmware.service` (`ActiveState=active`, `SubState=exited`, `Result=success`; logged `already patched (hci_revision=173); skipping rebind`).
  - `6.416255 s -> 6.468755 s`: `dbus.service` (`ActiveState=active`, `SubState=running`, PID `4651`, wall `17:30:01 CET`).
  - `6.562600 s -> 6.620343 s`: `bluetooth.service` (`ActiveState=active`, `SubState=running`, PID `4714`, wall `17:30:01 CET`, `DropInPaths=/etc/systemd/system/bluetooth.service.d/10-s10-dbus-resilience.conf`, `BindsTo=dbus.service`, `Restart=always`, `RestartUSec=3s`, `StartLimitIntervalUSec=1min`, `StartLimitBurst=10`, `LimitNPROC=1`).
  - `8.951305 s -> 8.961939 s`: WirePlumber registered `19` A2DP endpoints (`ldac`, `aptx_hd`, `aptx`, `opus_g`, `sbc`, `aptx_ll_*`, `faststream*`, `opus_05*`) on `bluetoothd[4714]`.
- `beyond1lte-bt-firmware --status`: `serdev=serial0-0`, `hci=hci0`, `hci_revision=173`, `patched=yes`.
- `bluetoothctl show` (controller BD address omitted): `Powered: yes`, `PowerState: on`, `Pairable: yes`, `Audio Source (0000110a)` and `Audio Sink (0000110b)` registered.

### D-Bus restart resilience (`sudo systemctl restart dbus.service`)

- Pre-restart PIDs: `dbus.service` `4651`, `bluetooth.service` `4714`, `NetworkManager.service` `4682`, `beyond1lte-wifi-watchdog.service` `4768`, `systemd-logind.service` `4656`, `greetd.service` `4775`.
- `systemctl restart dbus.service`: exit `0` in `1.265 s`.
- `bluetooth.service` recovery: `ActiveState=active`, `SubState=running`, new PID `8750` (`ExecMainStartTimestamp=17:47:20 CET`), `Powered: yes`, `PowerState: on`, `Pairable: yes` in **`1.708 s`** (`< 30 s` requirement).
- Side effects observed on `dbus-daemon` restart (session subsequently restored):
  - `NetworkManager` (`4682 -> 8748`) and `wpa_supplicant` (`8781`) restarted; `brcmfmac` hit `CTRL-EVENT-SCAN-FAILED ret=-5` during the restart window, `beyond1lte-wifi-watchdog` (`4768`, stayed active) reloaded `brcmfmac`, and `wlp1s0` returned to `connected` (ping `3/3`, `0%` packet loss, avg `73.8 ms`).
  - `systemd-logind` (`4656`) lost its D-Bus name (`org.freedesktop.login1` fell back to `(activatable)`) until `systemctl restart systemd-logind.service` (`9102`).
  - `systemd-resolved` (`org.freedesktop.resolve1` fell back to `(activatable)`, causing DNS resolution failure for `github.com`) and `systemd-networkd` (`org.freedesktop.network1`) also lost their D-Bus registrations until `systemctl restart systemd-resolved.service systemd-networkd.service`.
  - `mpris-proxy.service` exited `status=1/FAILURE` for both users (`uid 1000`, `uid 10000`); `deck` and `rudder` exited (leaving `keel` running under `greetd`).
  - `bluetoothd[8750]` initially had no WirePlumber A2DP endpoints (`Audio Source`/`Audio Sink` absent) until `systemd-logind.service` restarted (`17:49:02`, `19` endpoints re-registered as `:1.30`, then re-registered as `:1.32` at `17:49:04` after `systemctl restart greetd.service`).
  - After restoring `systemd-logind`, `systemd-resolved`, `systemd-networkd`, `greetd`, and `mpris-proxy`: `deck`, `rudder`, `keel`, `mpris-proxy`, DNS resolution, `bluetooth.service`, `beyond1lte-wifi-watchdog.service`, and `wlp1s0` all healthy; `Audio Source`/`Audio Sink`/`Handsfree` UUIDs and `19` A2DP endpoints active.

### Bluetooth audio userspace and A2DP sink scan

- Already present on Debian 13 (installed `2026-12-20 18:30`):
  `libspa-0.2-bluetooth 1.4.2-1`, `wireplumber 0.5.8-2`,
  `pipewire-pulse 1.4.2-1`, `pipewire 1.4.2-1`, `bluez 5.82-1.1`.
  `/usr/lib/aarch64-linux-gnu/spa-0.2/bluez5/` contains `libspa-bluez5.so` and
  codec plugins (`aptx`, `faststream`, `g722`, `lc3`, `ldac`, `opus-g`, `opus`,
  `sbc`).
- `bluetoothctl show`: `Audio Source (0000110a)`, `Audio Sink (0000110b)`,
  `Handsfree (0000111e)`, `Handsfree Audio Gateway (0000111f)` registered; `19`
  `/MediaEndpoint/A2DP*` endpoints active via WirePlumber.
- Reachable A2DP sink check (`bluetoothctl --timeout 10 scan on`, addresses and
  names omitted): `Paired: 0`, `Trusted: 0`, `Connected: 0`; `scan_rc=0`,
  `elapsed=10.13 s`, `discovery_started=True`, `rssi_events=31`,
  `total_devices=58`, `devices_with_uuids=9`, `a2dp_sink_uuid_0000110b=0`,
  `audio_icons={'phone': 1}`, `av_major_class_devices={}`.
- Offline tests: `TMPDIR=/tmp make -C tools/s10-bt test` `70/70` passed (`21`
  setup + `17` pairing + `9` retry + `23` health);
  `sh Documentation/beyond1lte/test-beyond1lte-bt-firmware` `37/37` passed.

### Remaining hardware-boundary blocker (#237)

- **Physical A2DP sink pairing and playback:** blocked on hardware availability
  (`0` paired/connected devices, `0` reachable devices advertising A2DP Sink
  `0000110b`). All software/config/userspace items (`Pairable: yes` on cold
  boot, `dbus.service` restart recovery `< 30 s`, `libspa-0.2-bluetooth` +
  `wireplumber` + `Audio Source` + A2DP endpoints) are verified.
