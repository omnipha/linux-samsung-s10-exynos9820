# samsung-beyond2lte: Debian trixie bare-metal boot (#11)

Status: **Boot #3 completed persistent non-failsafe bare-metal verification: 12 min stable (`T+660s`), `keel` (`greetd`) + `deck` (`phosh`) + `rudder` (`phosh-osk-stevia`) on `DSI-1`, Mali-G76 (Panfrost) GLES2, synthetic `uinput` touch (`GDK_TOUCH_BEGIN`/`GDK_TOUCH_END`/`BUTTON_CLICKED`), `kgx` launched, clean return to Nura** — tracked in
[omnipha/images#11](https://github.com/omnipha/images/issues/11).

> [!NOTE]
> This documents staging the existing `/var/lib/machines/debian-s10` Debian
> `trixie` (`arm64`) rootfs (see [README.md](README.md) and
> [headless-session.md](headless-session.md)) for bare-metal booting beside
> Nura using kernel `7.2.0-rc2-gc08cce262d6c`. Nura remains the default boot
> entry; `/boot/loader/loader.conf` and `safemode.conf` are untouched.

## 1. Chosen root path

**Option chosen:** Subdirectory root (`pmos_rootsubdir=var/lib/machines/debian-s10`)
via a dedicated temporary initramfs `/boot/initramfs-debian-s10-fw`.

Rationale (smallest reversible change without repartitioning or risking Nura):
- `pmOS_root` (`/dev/sda32`) hosts Nura at `/` and the Debian rootfs at
  `/var/lib/machines/debian-s10`.
- Nura's `/boot/initramfs-7.2.0-rc2-gc08cce262d6c-fw` only bind-mounts
  `.stowaways/pmos` if `.stowaways/pmos/usr/lib/os-release` exists.
- Rather than modifying Nura's initramfs or repartitioning `sda32`, a copy
  `/boot/initramfs-debian-s10-fw` (packed with `xz --check=crc32`) adds
  `pmos.rootsubdir` / `pmos_rootsubdir` parsing in `init_functions.sh` and
  bind-mounts `/stowaway/$rootsubdir/` to `/sysroot` when
  `/sysroot/$rootsubdir/usr/lib/os-release` exists.

## 2. Bare-metal staging inside `/var/lib/machines/debian-s10`

- **Kernel modules & firmware:** Staged `/lib/modules/7.2.0-rc2-gc08cce262d6c`
  (`depmod -a 7.2.0-rc2-gc08cce262d6c`, verified `panfrost.ko.zst` and
  `brcmfmac.ko.zst`) and `/lib/firmware/` from the running Nura baseline.
- **`/etc/fstab`:** Mounts the `vfat` `pmOS_boot` partition (`UUID=<PMOS_BOOT_UUID>`) at
  `/boot` (`nodev,nosuid,noexec,umask=0077,nosymfollow,codepage=437,iocharset=ascii`);
  root is already mounted `rw` by the initramfs bind-mount.
- **Key-only SSH over WLAN & USB:** Installed `openssh-server`,
  `wpasupplicant`, `iw`, `rfkill`, and `dnsmasq-base`. Enforced key-only SSH
  (`PasswordAuthentication no`, `KbdInteractiveAuthentication no`,
  `AuthenticationMethods publickey`, `PermitRootLogin no`) via
  `/etc/ssh/sshd_config.d/99-key-only.conf`. Configured `NetworkManager` for
  WLAN (`wlan0`) and USB gadget (`usb0` NCM via initramfs configfs +
  `mb007-udc-rebind.service` + `dnsmasq-usb0.service`).
- **UI session (`keel` + `deck` + `rudder`), seat, and touch:** Installed
  `greetd`, `polkitd`, `libinput-tools`, `evtest`, `lsof`, and `dosfstools`.
  Configured `greetd` (`vt = 7`, `logind` seat0 PAM session) launching
  `/usr/local/libexec/omnipha-ui-session` (`WLR_BACKENDS=drm,libinput`,
  `phoc -v -S --no-xwayland -C /usr/local/share/phosh/phoc.ini` with
  `[output:DSI-1] scale = 3`, `phosh -U`, `phosh-osk-stevia --allow-replacement`).
  Staged `90-beyond2lte-touchscreen.rules` (`s6sy761` calibration) and
  `99-beyond2lte-touch-output.rules` (`ENV{WL_OUTPUT}="DSI-1"`).
- **Watchdog & fail-safe:** Enabled `RuntimeWatchdogSec=60s` in
  `/etc/systemd/system.conf.d/90-watchdog.conf` and `debian-s10-failsafe.timer`
  (`OnBootSec=8min`) to reboot back to Nura unless `/run/debian-s10-confirmed`
  is created over SSH.

## 3. Loader entry & one-shot mechanism

- Added `/boot/loader/entries/debian-s10.conf` (kept in the `systemd-boot` menu;
  default remains `pmos-s10-prod-c08cce262.conf`) referencing
  `vmlinuz-7.2.0-rc2-gc08cce262d6c`, `initramfs-debian-s10-fw`, and
  `dtbs/exynos/7.2.0-rc2-gc08cce262d6c.dtb` with
  `pmos_rootsubdir=var/lib/machines/debian-s10`.
- Verified `/boot` usage at `12%` (`248.7M / 2.0G`) and `bootctl list` parsing.
- Note on `bootctl set-oneshot`: on `beyond2lte` (Das U-Boot UEFI), `efivarfs`
  runtime `SetVariable` returns `Read-only file system`; one-shot selection is
  injected via `LoaderEntryOneShot` in `/boot/ubootefi.var` (with backup at
  `/boot/ubootefi.var.orig`), which `systemd-boot` consumes on boot so any
  subsequent reboot returns to the untouched Nura default.

## 4. Measured result — test boot #1 (2026-12-08 20:38–20:46 UTC)

The one-shot `debian-s10.conf` entry booted `/var/lib/machines/debian-s10` on
the real display (`DSI-1`) via `/boot/initramfs-debian-s10-fw` with
`pmos_rootsubdir=var/lib/machines/debian-s10`:

- **System & systemd:** `Debian GNU/Linux 13 (trixie)` (`DEBIAN_VERSION_FULL=13.8`),
  kernel `7.2.0-rc2-gc08cce262d6c`, hostname `debian-s10`; `systemd` state
  `running`, `0` failed units.
- **Display & GPU:** DRM output `DSI-1` enabled at `1440x3040` @ `60 Hz`
  (preferred and current, scale `3.0`); `/dev/dri/card0`, `/dev/dri/card1`, and
  `/dev/dri/renderD128` present; `panfrost` `1.6.0` initialized on `18500000.gpu`
  (`mali-g76`, id `0x7211`).
- **UI stack (`keel` + `deck` + `rudder`):** `greetd` active on `vt 7` with a
  `debian` (`uid 1000`) session running `phoc -v -S --no-xwayland` (PID `5923`,
  `204000` KiB RSS), `phosh -U` (PID `5937`, `152624` KiB RSS), and
  `phosh-osk-stevia --allow-replacement` (PID `5938`, `65280` KiB RSS).
- **Touch & synthetic probe:** `s6sy761` (`i2c-0` `0-0048`) probed as `input1`
  (`/dev/input/event1`, tagged `ID_INPUT_TOUCHSCREEN=1`, `WL_OUTPUT=DSI-1`).
  The GTK3 touch probe window (`omnipha-uinput-touch-probe`) logged `started`
  and `READY`, and `phosh-osk-stevia` opened via D-Bus (`SetVisible b true`),
  though no `TOUCH_EVENT` was recorded by the GTK probe window.
- **Watchdog:** `S3C2410 Watchdog` (`10050000.watchdog`, `/dev/watchdog0`),
  `timeout: 60` s, `state: active`, managed by `systemd` (`RuntimeWatchdogSec=60s`).
- **SSH & network:** `sshd` listened on port `22` (`0.0.0.0:22` and `[::]:22`)
  with key-only authentication enforced (`PasswordAuthentication no`,
  `KbdInteractiveAuthentication no`, `AuthenticationMethods publickey`,
  `PermitRootLogin no`). During boot #1, `usb0` was up with `NO-CARRIER` (no
  USB host attached) and `wlp1s0` (renamed from `wlan0`) remained `disconnected`
  because the NetworkManager Wi-Fi profile was pinned to `interface-name=wlan0`.
- **Screenshots:** Captured boot #2 screenshots [bare-metal-boot.png](bare-metal-boot.png)
  (initial `deck` overview on `DSI-1` with Wi-Fi connected) and
  [bare-metal-touch-osk.png](bare-metal-touch-osk.png) (`Omnipha Debian Touch Probe`
  showing `Touch Event Received!` and `rudder` QWERTY OSK).
- **Fail-safe & incomplete stability interval:** Because no SSH confirmation
  path was reachable during boot #1, `/run/debian-s10-confirmed` was not
  created. `mb007-udc-rebind.service` (`Type=oneshot`) also waited `~280` s for
  USB gadget enumeration before `debian-s10-verify.service` started at `20:43:50Z`,
  so `debian-s10-failsafe.timer` (`OnBootSec=8min`) fired at `20:46:29Z` (~21 s
  before the `T+180s` stability check finished). As a result, `screen-3-stable.png`,
  `STATUS`, and the `journalctl -p err` section in `report.txt` were not written
  in boot #1.
- **Return to Nura:** The fail-safe rebooted cleanly back to Nura (`mb007`) on
  kernel `7.2.0-rc2-gc08cce262d6c` with `0` failed systemd units, `/boot` at
  `12%` (`248.7M / 2.0G`), empty `pstore`, and `/boot/ubootefi.var` byte-identical
  to `/boot/ubootefi.var.orig` (one-shot consumed, Nura default preserved).

## 5. Measured result — test boot #2 (2026-12-08 21:10–21:19 UTC)

After applying the boot #2 fixes (`interface-name=wlan0` removed from the Wi-Fi
profile, `mb007-udc-rebind.service` switched to `Type=simple`, `WL_OUTPUT=DSI-1`
added for `omnipha-uinput-touch-probe`, and `OnBootSec=10min` on the temporary
fail-safe timer):

- **System & systemd:** `Debian GNU/Linux 13 (trixie)` (`DEBIAN_VERSION_FULL=13.8`),
  kernel `7.2.0-rc2-gc08cce262d6c`, `systemd` state `running`, `0` failed units.
- **Network & SSH:** `wlp1s0` reached `wifi:connected` (NM + `wpa_supplicant`)
  and `sshd` listened on port `22` (`0.0.0.0:22`, `[::]:22`) with key-only
  authentication enforced.
- **Display & UI stack (`keel` + `deck` + `rudder`):** `phoc` (`207256` KiB RSS at
  `T+180s`), `phosh -U` (`154288` KiB RSS), and `phosh-osk-stevia` (`70012` KiB RSS)
  ran on `DSI-1` (`1440x3040 @ 60 Hz`, scale `3.0`, `Mali-G76 (Panfrost)` /
  `OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1`, `libseat` `logind` backend).
- **Touch & OSK probe:** `s6sy761` (`/dev/input/event1`, `ID_INPUT_TOUCHSCREEN=1`,
  `LIBINPUT_CALIBRATION_MATRIX=1 0 0 0 1 0`, `WL_OUTPUT=DSI-1`) and the
  synthetic `uinput` probe (`/dev/input/event5`, opened by `phoc`) delivered
  `GDK_TOUCH_BEGIN`, `GDK_TOUCH_END`, and `BUTTON_CLICKED` (`Touch Event Received!`)
  while `phosh-osk-stevia` rendered on screen.
- **Stability (`T+180s`) & journal:** Reached `T+180s` (`STATUS: DONE` at
  `21:14:34Z`) with `0` failed units and `-- No entries --` from
  `journalctl -b -p err`.
- **Return to Nura:** `debian-s10-failsafe.timer` rebooted back to Nura at
  `21:19:10Z` (`10 min` from kernel boot); Nura verified `0` failed units,
  empty `pstore`, `/boot` at `12%`, and `/boot/ubootefi.var == .orig`.

![Debian trixie bare-metal boot #2 on DSI-1 showing deck overview](bare-metal-boot.png)

![Debian trixie bare-metal boot #2 showing Touch Event Received and rudder OSK](bare-metal-touch-osk.png)

## 6. Persistent menu & non-failsafe configuration (boot #3, 2026-12-08 21:36–21:48 UTC)

Per updated direction (`2026-12-08 21:25`) to keep `debian-s10.conf` in the boot
menu as a usable Debian system rather than a short one-shot test:

- **Persistent menu entry:** Kept `/boot/loader/entries/debian-s10.conf` in the
  `systemd-boot` menu with title `S10 Debian trixie arm64 (7.2.0-rc2-gc08cce262d6c)`
  (4 menu entries total: `pmos-s10-prod-c08cce262.conf` default, `pmos-mb007.conf`,
  `debian-s10.conf`, and untouched `safemode.conf`). `/boot/loader/loader.conf`,
  `safemode.conf`, and Nura's kernel/initramfs/DTB remain untouched.
- **Fail-safe removed; hardware watchdog kept:** Removed
  `debian-s10-failsafe.timer`, `debian-s10-failsafe.service`,
  `timers.target.wants/debian-s10-failsafe.timer`, and
  `/usr/local/sbin/debian-s10-failsafe-reboot` so Debian stays booted during active
  use, relying on `S3C2410 Watchdog` (`/dev/watchdog0`, `RuntimeWatchdogSec=60s`)
  for hang recovery.
- **Userspace completeness & permissions:** Installed `upower` (battery status in
  `deck`), `systemd-timesyncd` (NTP clock sync), and `gnome-console` (`kgx`
  terminal app); disabled suspend/hibernate triggers
  (`/etc/systemd/logind.conf.d/90-beyond2lte.conf`, `enable-suspend=false`,
  `favorites=['org.gnome.Console.desktop']`, `auto-maximize=true`,
  `event-sounds=false`); fixed `0644` permissions on `81-beyond2lte-sx9330.rules`
  and `90-beyond2lte-touchscreen.rules`.
- **Self-disabling one-time boot #3 verification:** Staged
  `debian-s10-verify.service`, which disabled itself immediately on first run
  (removing its `graphical.target.wants/` link) so subsequent boots of
  `debian-s10.conf` remain in Debian without running automated probes or rebooting.

### Measured result — test boot #3

Boot #3 passed the full `T+660s` (`12 min` uptime) persistent non-failsafe
verification (`STATUS: DONE` at `2026-12-08T21:48:09Z`):

- **Identity & `systemd`:** `PRETTY_NAME="Debian GNU/Linux 13 (trixie)"`,
  `DEBIAN_VERSION_FULL=13.8`, kernel `7.2.0-rc2-gc08cce262d6c`, hostname
  `debian-s10`; `systemd` state `running`, `0` failed units (`0 loaded units listed`),
  `journalctl -b -p err` empty (`-- No entries --`).
- **Display, GPU & UI stack (`keel` + `deck` + `rudder`):** DRM output `DSI-1`
  at `1440x3040` @ `60 Hz`, scale `3.0`. `phoc` (`PID 6004`, `202588` -> `219832` KiB
  RSS), `phosh -U` (`PID 6027`, `153196` -> `155540` KiB RSS), and
  `phosh-osk-stevia --allow-replacement` (`PID 6028`, `65036` -> `65612` KiB RSS)
  ran via `greetd` (`vt 7`, `libseat` `logind` backend) smoothly through `T+660s`
  (`12 min` uptime). GPU `Mali-G76 (Panfrost)` initialized with Mesa GLES2 renderer
  (`OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1`, `/dev/dri/card1` and `/dev/dri/renderD128`).
- **Touch & OSK probe (synthetic `uinput`):** `s6sy761` (`/dev/input/event1`,
  `ID_INPUT_TOUCHSCREEN=1`, `LIBINPUT_CALIBRATION_MATRIX=1 0 0 0 1 0`,
  `WL_OUTPUT=DSI-1`) and `omnipha-uinput-touch-probe` (`/dev/input/event5`, opened
  by `phoc`) delivered `GDK_TOUCH_BEGIN`, `GDK_TOUCH_END`, and `BUTTON_CLICKED`
  (`Touch Event Received!`) while `phosh-osk-stevia` rendered on screen. Note:
  only synthetic `uinput` touch injection was tested during the automated check;
  physical human finger input on the touchscreen panel was not measured.
- **`kgx`, `upower` & `systemd-timesyncd`:** `gnome-console` (`kgx`, `PID 6431`,
  `156000` KiB RSS) launched cleanly with the `rudder` terminal layout. `upower`
  reported `max170xx_battery` (`97%`, `fully-charged`) and `max77705-usbc` online;
  `systemd-timesyncd` was active (`NTP service: active`).
- **Network, SSH & Watchdog:** `wlp1s0:wifi:connected`, `sshd` listening on `:22`
  with key-only authentication (`PasswordAuthentication no`,
  `AuthenticationMethods publickey`, `PermitRootLogin no`). `S3C2410 Watchdog`
  (`/dev/watchdog0`, `RuntimeWatchdogSec=60s`) active.
- **Fail-safe removal & return to Nura:** Verified `debian-s10-failsafe.timer` and
  `/usr/local/sbin/debian-s10-failsafe-reboot` absent, and `debian-s10-verify.service`
  removed from `graphical.target.wants/`. After rebooting back to Nura (`mb007`):
  `uname -r` = `7.2.0-rc2-gc08cce262d6c`, `systemctl --failed` = `0` failed units,
  `/boot/ubootefi.var` byte-identical to `/boot/ubootefi.var.orig` (one-shot
  consumed), `/boot` usage `12%` (`248.7M / 2.0G`), and `debian-s10.conf` preserved
  in `/boot/loader/entries/` with `pmos-s10-prod-c08cce262.conf` as default and
  `safemode.conf` untouched.

![Debian trixie bare-metal boot #3 initial deck overview with upower battery and Console favorite](bare-metal-boot3-overview.png)

![Debian trixie bare-metal boot #3 showing synthetic Touch Event Received and rudder OSK](bare-metal-boot3-touch-osk.png)

![Debian trixie bare-metal boot #3 showing kgx Console and rudder terminal OSK](bare-metal-boot3-console.png)

![Debian trixie bare-metal boot #3 at T+660s stability check](bare-metal-boot3-stable.png)

### Staged finger-verify touch window (#13)

- The staged finger-verify window is now `1800` s (was `300` s) and re-runs on
  each Debian boot until `STATUS=done`, with `>= 1` real tap on `s6sy761`
  sufficient.
- On timeout, the unit still returns to the Nura default (blind reboot
  self-heals).
- The widened path has **not** yet been exercised on a real boot: no human
  finger tap has occurred, so touch on the physical panel remains unverified
  (synthetic `uinput` only).

## 7. Pre-staged Debian default switch and Nura rollback (#15)

> [!IMPORTANT]
> **The live switch has NOT been executed.** No reboot was performed, live
> `/boot/ubootefi.var` was not mutated, and `/boot/loader/loader.conf` and
> `/boot/loader/entries/*` remain untouched (`pmos-s10-prod-c08cce262.conf` is
> still the default; `/boot/ubootefi.var` remains `1336` bytes armed with
> `LoaderEntryOneShot=debian-s10.conf` for the pending #13 finger-tap test).

To remove scripting work from the critical path once #13 physical finger-tap
verification is recorded, the default-entry switch and one-command Nura
rollback are pre-staged inside `/var/lib/machines/debian-s10` (tracked in
[omnipha/images#15](https://github.com/omnipha/images/issues/15)):

- `/usr/local/lib/debian_s10_ubootefi.py`: U-Boot EFI variable store parser and
  serializer (`UbEfiVa\x01` 24-byte header with total byte length at offset `16`
  and IEEE `CRC32` over `bytes[24:]` at offset `20`; 8-byte-aligned entries with
  UTF-16LE NUL-terminated variable names and values).
- `/usr/local/sbin/debian-s10-make-default`:
  1. Performs read-only validation of `/boot/loader/loader.conf` and
     `/boot/loader/entries/` (requires `debian-s10.conf`,
     `pmos-s10-prod-c08cce262.conf`, and `safemode.conf` to exist; refuses
     `safemode.conf` as target; never edits `/boot/loader/*` or
     `safemode.conf` kernel/initramfs/DTB).
  2. Parses `/boot/ubootefi.var` and writes a verified dated backup
     `/boot/ubootefi.var.bak-<YYYYMMDDTHHMMSSZ>` before any mutation.
  3. Sets `LoaderEntryDefault` (`4a67b082-0a4c-41cf-b6c7-440b29bb8c4f`,
     `attr=0x7`) to UTF-16LE `debian-s10.conf\0`, preserving all existing
     variables verbatim.
  4. Re-serializes, re-parses in memory to verify header length, `CRC32`,
     `LoaderEntryDefault`, and all unchanged variables, writes atomically, and
     re-parses from disk. Because `/boot/loader/loader.conf` (`timeout 30`,
     `default pmos-s10-prod-c08cce262.conf`) and all 4 `/boot/loader/entries/*.conf`
     files are untouched, Nura and Safe Mode stay selectable in the menu.
- `/usr/local/sbin/debian-s10-rollback-nura`:
  1. Locates the newest valid `/boot/ubootefi.var.bak-*` backup made by
     `debian-s10-make-default` (whose `LoaderEntryDefault` is not
     `debian-s10.conf`).
  2. Parses the backup's UTF-16LE variable store, ensures
     `LoaderEntryDefault` is cleared, re-serializes, re-parses in memory,
     writes atomically to `/boot/ubootefi.var`, and re-parses from disk so
     `loader.conf`'s `pmos-s10-prod-c08cce262.conf` default is restored.

### Procedure (to run only after #13 finger-tap evidence is complete)

From a root shell in Debian (with `/boot` mounted):

```bash
# Switch default loader entry to debian-s10.conf (creates dated backup first):
/usr/local/sbin/debian-s10-make-default

# One-command rollback to Nura default from the make-default backup:
/usr/local/sbin/debian-s10-rollback-nura
```

### Dry-run verification evidence (temp copy only)

Verified against copies of `/boot/ubootefi.var` (`1336` bytes, live armed
one-shot state) and `/boot/ubootefi.var.orig` (`1232` bytes, post-oneshot
consumed state) inside a temporary `/tmp/debian-s10-dryrun.*` directory with
read-only references to `/boot/loader/loader.conf` and `/boot/loader/entries`:

- **Syntax check inside `/var/lib/machines/debian-s10`:**
  `chroot /var/lib/machines/debian-s10 python3 -m py_compile` passed for
  `debian_s10_ubootefi.py`, `debian-s10-make-default`, and
  `debian-s10-rollback-nura` (Python `3.13.5`).
- **Live checksums before dry run:**
  - `/boot/ubootefi.var`: `7aeb485e79de437098365ab235a9b722` (`1336` B)
  - `/boot/ubootefi.var.orig`: `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B)
  - `/boot/loader/loader.conf`: `81d64989ce41b16d6b9bcf80d8256b7c`
  - `/boot/loader/entries/debian-s10.conf`: `8b9766dd8d5faa832fec81784051efd2`
  - `/boot/loader/entries/pmos-mb007.conf`: `5f16f791f4bd5ebae114b14592def533`
  - `/boot/loader/entries/pmos-s10-prod-c08cce262.conf`: `2a916458013012642660872258d48794`
  - `/boot/loader/entries/safemode.conf`: `51fb0408a791aa6c96e8a050e6105fbd`
- **`debian-s10-make-default` on temp copy (`1336` B -> `1440` B):**
  - Created backup `ubootefi.var.bak-20261209T002744Z` (`7aeb485e79de437098365ab235a9b722`).
  - Mutated temp copy (`5fb41721574e984907a1be395854edec`, `1440` B), re-parsed
    `reparse_ok=True`, `LoaderEntryDefault='debian-s10.conf'` (`32` UTF-16LE bytes),
    `effective_default=debian-s10.conf`, `fallback_default=pmos-s10-prod-c08cce262.conf`,
    `timeout=30`, unchanged 4-entry set: `debian-s10.conf`, `pmos-mb007.conf`,
    `pmos-s10-prod-c08cce262.conf`, `safemode.conf`.
- **`debian-s10-rollback-nura` on temp copy (`1440` B -> `1336` B):**
  - Selected `ubootefi.var.bak-20261209T002744Z`, cleared `LoaderEntryDefault`,
    re-serialized and re-parsed to `7aeb485e79de437098365ab235a9b722` (`1336` B),
    `matches_backup: True`, `resulting_default: pmos-s10-prod-c08cce262.conf`,
    `timeout: 30`, byte-identical (`cmp -s`) to live `/boot/ubootefi.var`.
- **Additional `.orig` (`1232` B) post-oneshot dry run:**
  - `make-default`: `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B) ->
    `c9e9d904eae5f593dbe5621390ccee12` (`1336` B, `LoaderEntryDefault='debian-s10.conf'`).
  - `rollback-nura`: restored `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B,
    `matches_backup: True`, byte-identical to `/boot/ubootefi.var.orig`).
- **Live checksums after dry run:** all 7 files above remained byte-identical
  (`md5sum` unchanged; `/boot/ubootefi.var` remained `7aeb485e79de437098365ab235a9b722`).

## 8. Staged post-tap completion pipeline & 2026-12-09 field cycle (#13)

> [!IMPORTANT]
> **Measured-only status:**
> - **Touch on the physical panel is STILL UNVERIFIED** — no human finger tap
>   has occurred; the only tap evidence is synthetic (`uinput`).
> - **The live default switch has NOT been executed.**
> - **The completion pipeline has been exercised on a real boot ONLY in its
>   `WAIT` stage** (inert, no mutation); the later stages (`ARMED`, `DEFAULT`,
>   `DEBBOOT`, `ROLLBACK`, `RESTORE`, `COMPLETE`) have never run on real hardware.
> - **Debian is NOT the default boot entry; Nura
>   (`pmos-s10-prod-c08cce262.conf`) is.** The one-shot that booted Debian on
>   2026-12-09 was consumed (`/boot/ubootefi.var` is now `1232` B with no
>   `LoaderEntryOneShot`).

### Staged completion pipeline

To complete [omnipha/images#13](https://github.com/omnipha/images/issues/13)
across reboots once physical finger-tap evidence is captured on `s6sy761`, a
checkpointed state machine is staged inside `/var/lib/machines/debian-s10` and
on the Nura host:

- **Pipeline script:** `/var/lib/machines/debian-s10/usr/local/sbin/debian-s10-complete-after-tap`
  (`/usr/local/sbin/debian-s10-complete-after-tap` inside Debian).
- **Stage list:** `WAIT -> ARMED -> DEFAULT -> DEBBOOT -> ROLLBACK -> RESTORE -> COMPLETE`.
- **State directory:** `/var/lib/machines/debian-s10/var/log/debian-s10-complete/`:
  - `STAGE`: single-line checkpoint recording the latest completed stage (`WAIT`
    on real hardware so far).
  - `STATUS`: terminal status file (`STATUS=complete` or `STATUS=failed`, absent
    while waiting or in progress).
  - `report.txt`: append-only transition and measurement log.
  - Supporting state files: `BOOT_STATE`, `FAILED_REASON`, `WAIT_LOGGED`, `.lock`.
- **Systemd units (both sides):**
  - Debian side: `/var/lib/machines/debian-s10/etc/systemd/system/debian-s10-complete.service`
    (enabled in `graphical.target.wants/`) and
    `/var/lib/machines/debian-s10/etc/systemd/system/debian-s10-complete.timer`
    (enabled in `timers.target.wants/`, `OnBootSec=60s`, `OnUnitActiveSec=60s`).
  - Nura side: `/etc/systemd/system/debian-s10-complete-nura.service` (enabled in
    `multi-user.target.wants/`, running `debian-s10-complete-after-tap --root /var/lib/machines/debian-s10`)
    and `/etc/systemd/system/debian-s10-complete-nura.timer` (enabled in
    `timers.target.wants/`, `OnBootSec=25s`, `OnUnitActiveSec=60s`), both
    guarded by `ConditionPathExists=/var/lib/machines/debian-s10/var/log/debian-s10-finger-check/STATUS`
    and `ConditionPathExists=!/var/lib/machines/debian-s10/var/log/debian-s10-complete/STATUS`.
- **Arming precondition:** `/var/log/debian-s10-finger-check/STATUS` contains
  `STATUS=done` **and** `/var/log/debian-s10-finger-check/report.txt` contains
  `real_tap_ok=1` (and when running live inside Debian, `debian-s10-finger-verify.service`
  must no longer be active). Without both markers, the pipeline stops at `WAIT`
  and leaves live boot state untouched.

### Dry-run verification evidence (temp copy only)

Verified in `--dry-run` mode inside `/tmp/debian-s10-dryrun-cont12/` using a
temporary copy of `/boot/ubootefi.var.orig` (`3d85559fa46e64a5a2c44edee7cbbab5`,
`1232` B) as `--var-source` (never targeting live `/boot/ubootefi.var`):

- **No-evidence guard (`--sim-finger-ok 0`):**
  - Stopped at `STAGE=WAIT`, wrote no `STATUS` file, and left the temp
    `ubootefi.var` unchanged at `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B).
  - Re-running `--sim-finger-ok 0` over the same temp dir remained idempotent
    (`STAGE=WAIT`, no `STATUS` file, `STAGE_RECORDED=WAIT` logged once in
    `report.txt`).
- **Full state-machine walk (`WAIT -> ARMED -> DEFAULT -> DEBBOOT -> ROLLBACK -> RESTORE -> COMPLETE`):**
  1. Invocation 1 (`--sim-finger-ok 0 --sim-os debian --sim-boot-id sim-boot-0`):
     `STAGE=WAIT`, temp `ubootefi.var` `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B).
  2. Invocation 2 (`--sim-finger-ok 1 --sim-os debian --sim-boot-id sim-boot-0`):
     recorded `ARMED` and `DEFAULT` (`debian-s10-make-default` updated temp
     `ubootefi.var` to `c9e9d904eae5f593dbe5621390ccee12`, `1336` B,
     `LoaderEntryDefault='debian-s10.conf'`), requested `DEBBOOT` reboot;
     `STAGE=DEFAULT`.
  3. Mid-flight idempotency check (repeat with `--sim-boot-id sim-boot-0` while
     `PENDING=DEBBOOT`): exited `0` with no stage repeat, no var mutation, and no
     duplicate reboot request (`STAGE=DEFAULT`).
  4. Invocation 3 (`--sim-os debian --sim-boot-id sim-boot-1 --sim-uptime 610 --sim-sys-running running --sim-failed-units 0 --sim-journal-errors 0 --sim-compositor-ok 1`):
     `DEBBOOT` stability `PASS` -> `STAGE=DEBBOOT`, executed `ROLLBACK`
     (`debian-s10-rollback-nura` restored temp `ubootefi.var` to
     `3d85559fa46e64a5a2c44edee7cbbab5`, `1232` B, `matches_backup: True`),
     requested `ROLLBACK` reboot.
  5. Invocation 4 (`--sim-os nura --sim-boot-id sim-boot-2 --sim-uptime 45 --sim-sys-running running --sim-failed-units 0`):
     Nura rollback boot verified (`0` failed units) -> `STAGE=ROLLBACK`, executed
     `RESTORE` (`debian-s10-make-default` re-applied
     `c9e9d904eae5f593dbe5621390ccee12`, `1336` B), requested `RESTORE` reboot.
  6. Invocation 5 (`--sim-os debian --sim-boot-id sim-boot-3 --sim-uptime 620 --sim-sys-running running --sim-failed-units 0 --sim-journal-errors 0 --sim-compositor-ok 1`):
     `RESTORE` stability `PASS` -> recorded `RESTORE` and `COMPLETE`, wrote
     `STATUS=complete` (`STAGES=WAIT,ARMED,DEFAULT,DEBBOOT,ROLLBACK,RESTORE,COMPLETE`,
     `EFFECTIVE_DEFAULT=debian-s10.conf`, `UBOOTEFI_MD5=c9e9d904eae5f593dbe5621390ccee12`);
     `STAGE=COMPLETE`.
  7. Invocation 6 (post-`COMPLETE` idempotency check with `--sim-boot-id sim-boot-4 --sim-uptime 700`):
     exited `0` with `STAGE=COMPLETE`, `report.txt` and `STATUS` unchanged, and no
     further action or reboot requested. Every stage appeared exactly once in
     `report.txt`.
- **Live boot files BEFORE and AFTER dry runs (all 7 byte-identical, mtimes unchanged):**
  - `/boot/ubootefi.var`: `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B, `2026-12-09 01:29:04 +0000`)
  - `/boot/ubootefi.var.orig`: `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B, `2026-12-08 20:35:16 +0000`)
  - `/boot/loader/loader.conf`: `81d64989ce41b16d6b9bcf80d8256b7c` (`65` B, `2026-12-07 02:58:24 +0000`)
  - `/boot/loader/entries/debian-s10.conf`: `8b9766dd8d5faa832fec81784051efd2` (`555` B, `2026-12-08 21:30:34 +0000`)
  - `/boot/loader/entries/pmos-mb007.conf`: `5f16f791f4bd5ebae114b14592def533` (`571` B, `2026-12-07 08:53:08 +0000`)
  - `/boot/loader/entries/pmos-s10-prod-c08cce262.conf`: `2a916458013012642660872258d48794` (`533` B, `2026-12-07 02:58:24 +0000`)
  - `/boot/loader/entries/safemode.conf`: `51fb0408a791aa6c96e8a050e6105fbd` (`422` B, `2026-11-13 15:02:00 +0000`)

### Measured field cycle (2026-12-09)

- **`00:55:45` UTC:** Debian booted on the real panel (`DSI-1` `1440x3040@60 Hz`
  preferred and current, scale `3.0`, `phoc` + `phosh` + `phosh-osk-stevia`
  running).
- **`00:55:52` UTC:** `debian-s10-finger-verify` started; at `00:56` UTC the GTK
  overlay was ready with 5 touch targets and an `1800` s window, and `grim`
  screenshots were captured on-device (not committed).
- **`01:26:08` UTC:** The `1800` s window expired with `0` taps (`STATUS=timeout`,
  `TIMEOUT_TAPS 0`). `debian-s10-finger-verify` ran `systemctl reboot` as
  designed, and the Nura default came up at `01:28:46` UTC.
- **Resulting boot state:** `/boot/ubootefi.var` == `/boot/ubootefi.var.orig`
  (`3d85559fa46e64a5a2c44edee7cbbab5`, `1232` B; the one-shot was consumed),
  `loader.conf` default `pmos-s10-prod-c08cce262.conf`, exactly 4 entries
  (`debian-s10.conf`, `pmos-mb007.conf`, `pmos-s10-prod-c08cce262.conf`,
  `safemode.conf`), and `safemode.conf` mtime `2026-11-13` untouched.
- **Completion guard in the field:** `debian-s10-complete.service` ran ~20 times
  during that Debian boot and stayed at `STAGE=WAIT` without touching anything
  (confirming the no-evidence guard on hardware). On Nura,
  `debian-s10-complete-nura.timer` is active and inert.
- **Next-attempt capture reset:** The finished timeout directory was archived
  on-device as `/var/lib/machines/debian-s10/var/log/debian-s10-finger-check.timeout-20261209`
  and an empty `/var/lib/machines/debian-s10/var/log/debian-s10-finger-check/`
  (`0755`, `root:root`) was created so a future armed Debian boot starts clean;
  no one-shot was armed and no reboot was performed.

## 9. Guarded one-shot re-arm helper (#18)

> [!IMPORTANT]
> **Measured-only status:**
> - **Touch on the physical panel is STILL UNVERIFIED** — no physical human
>   finger tap has occurred yet; the next human tap attempt is what this helper
>   enables.
> - **Debian is STILL NOT the default boot entry** — Nura
>   (`pmos-s10-prod-c08cce262.conf`) remains the effective default in
>   `/boot/loader/loader.conf`.
> - **Pipeline stages `ARMED..COMPLETE` have still never run on real hardware**
>   (the completion pipeline remains gated at `STAGE=WAIT` on real tap evidence).
> - **No reboot was performed and no auto-re-arm loop or systemd timer was created.**

### Helper path and flags

- **Staged path:** `/var/lib/machines/debian-s10/usr/local/sbin/debian-s10-arm-oneshot`
  (repo source: [debian-s10-arm-oneshot](../../../tools/s10-debian/arm-oneshot/debian-s10-arm-oneshot)),
  executable Python 3 script importing `debian_s10_ubootefi` from
  `/var/lib/machines/debian-s10/usr/local/lib`.
- **Flags:**
  - `--var <path>` (default: `/boot/ubootefi.var`): target `ubootefi.var` file.
  - `--entry <entry>` (default: `/boot/loader/entries/debian-s10.conf`): must
    resolve to `/boot/loader/entries/debian-s10.conf` (`debian-s10.conf`).
  - `--loader-conf <path>` (default: `/boot/loader/loader.conf`): read-only
    `loader.conf` path.
  - `--entries-dir <dir>` (default: `/boot/loader/entries`): read-only loader
    entries directory.
  - `--dry-run`: parse, update in memory, verify `CRC32` and roundtrip, and
    print predicted MD5/size without writing any backup or var file.
- **Guardrails:**
  - Takes a dated backup (`make_dated_backup`) of `--var` before any write.
  - Hard-refuses (exits `2` before writing) any `--entry` other than
    `/boot/loader/entries/debian-s10.conf` (`debian-s10.conf`), including
    `safemode.conf`, and any `--var` target that would touch
    `safemode.conf`, `/boot/loader/entries/*`, `/boot/loader/loader.conf`,
    `/boot/ubootefi.var.orig`, symlinks, or any non-`ubootefi.var` path under
    `/boot`.
  - Writes atomically (`atomic_write_bytes`), then re-reads from disk and
    re-parses/re-serializes (`parse_varfile` / `serialize_varfile`) to prove
    `CRC32` validity and byte-identical roundtrip, printing a final `SUMMARY:`
    line with MD5, size, `LoaderEntryOneShot` status, and unchanged effective
    default.

### Dry-run verification evidence (temp copy only)

Verified against a temporary copy of `/boot/ubootefi.var` inside
`/tmp/debian-s10-arm-oneshot-dryrun.*` (initial `3d85559fa46e64a5a2c44edee7cbbab5`,
`1232` B):

- **`--dry-run` on temp copy:** predicted `7aeb485e79de437098365ab235a9b722`
  (`1336` B), `LoaderEntryOneShot=present(debian-s10.conf)`,
  `effective_default=pmos-s10-prod-c08cce262.conf` (`unchanged=True`); temp copy
  remained untouched at `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B) with no
  backup created.
- **Refusal checks (all exited `2`, no writes):**
  - `--entry safemode.conf` and `--entry /boot/loader/entries/safemode.conf`
    rejected (`temp` file unchanged at `3d85559fa46e64a5a2c44edee7cbbab5`).
  - `--var /boot/ubootefi.var.orig --dry-run`, `--var /boot/loader/loader.conf --dry-run`,
    and `--var /boot/loader/entries/debian-s10.conf --dry-run` all rejected.
- **Temp-copy write:** `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B) ->
  `7aeb485e79de437098365ab235a9b722` (`1336` B), `reparse_crc_ok: True`,
  `roundtrip_ok: True`, `LoaderEntryOneShot=present(debian-s10.conf)`,
  `effective_default=pmos-s10-prod-c08cce262.conf`.
- **Idempotency run on armed temp copy:** `before_md5: 7aeb485e79de437098365ab235a9b722`
  (`1336` B) -> `after_md5: 7aeb485e79de437098365ab235a9b722` (`1336` B), byte-identical
  without growing the file.

### Live re-arm and post-write checksums (2026-12-09)

Executed `sudo -n /var/lib/machines/debian-s10/usr/local/sbin/debian-s10-arm-oneshot`
once against live `/boot/ubootefi.var` (created backup
`/boot/ubootefi.var.bak-20261209T024439Z`, `3d85559fa46e64a5a2c44edee7cbbab5`,
`1232` B):

- `/boot/ubootefi.var`: `7aeb485e79de437098365ab235a9b722` (`1336` B,
  `LoaderEntryOneShot=present(debian-s10.conf)`, `reparse_crc_ok: True`,
  `roundtrip_ok: True`).
- `/boot/ubootefi.var.orig`: `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B, mtime
  `2026-12-08 20:35:16 +0000`, unchanged).
- `/boot/loader/loader.conf`: `81d64989ce41b16d6b9bcf80d8256b7c` (`65` B, mtime
  `2026-12-07 02:58:24 +0000`, `default pmos-s10-prod-c08cce262.conf`, unchanged).
- `/boot/loader/entries/debian-s10.conf`: `8b9766dd8d5faa832fec81784051efd2` (`555` B,
  mtime `2026-12-08 21:30:34 +0000`, unchanged).
- `/boot/loader/entries/pmos-mb007.conf`: `5f16f791f4bd5ebae114b14592def533` (`571` B,
  mtime `2026-12-07 08:53:08 +0000`, unchanged).
- `/boot/loader/entries/pmos-s10-prod-c08cce262.conf`: `2a916458013012642660872258d48794`
  (`533` B, mtime `2026-12-07 02:58:24 +0000`, unchanged).
- `/boot/loader/entries/safemode.conf`: `51fb0408a791aa6c96e8a050e6105fbd` (`422` B,
  mtime `2026-11-13 15:02:00 +0000`, unchanged).

### Current armed state & next-reboot handoff (#13)

- **Physical finger touch is STILL UNVERIFIED:** no physical human finger tap
  on the `s6sy761` touchscreen panel has been measured yet (only synthetic
  `uinput` touch injection has been verified).
- **Current armed one-shot state (verified live before handoff, no reboot performed):**
  - `/boot/ubootefi.var`: `7aeb485e79de437098365ab235a9b722` (`1336` B,
    `LoaderEntryOneShot=debian-s10.conf` armed).
  - `/boot/ubootefi.var.bak-20261209T024439Z`: `3d85559fa46e64a5a2c44edee7cbbab5`
    (`1232` B).
  - `/boot/ubootefi.var.orig`: `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B,
    mtime `2026-12-08 20:35:16 +0000`, untouched).
  - Effective default remains `pmos-s10-prod-c08cce262.conf`
    (`/boot/loader/loader.conf`: `81d64989ce41b16d6b9bcf80d8256b7c`, `65` B);
    all 4 menu entry files remain untouched, including `safemode.conf`
    (`51fb0408a791aa6c96e8a050e6105fbd`, `422` B, mtime `2026-11-13 15:02:00 +0000`).
- **Capture & completion pipeline readiness:**
  - `/var/lib/machines/debian-s10/var/log/debian-s10-finger-check/` is empty
    (`0755`, `root:root`) and ready for a fresh capture.
  - `debian-s10-finger-verify.service` and `debian-s10-complete.service` are
    enabled in the Debian rootfs, and `debian-s10-complete-nura.timer` is
    `active` on Nura; the completion pipeline remains at `STAGE=WAIT`
    (`ARMED..COMPLETE` have not run on real hardware).
- **Next reboot behavior:** the next `mb007` reboot will consume
  `LoaderEntryOneShot=debian-s10.conf`, boot Debian, and immediately start the
  `1800` s physical finger-tap capture window (`>= 1` real `s6sy761` tap
  satisfies #13 capture gating; a human should be at the screen within
  `1800` s to tap, or the timeout will reboot back to the untouched Nura
  default).

## 10. Kiosk session unlock/idle fix & clock-sync diagnosis (#13)

> [!IMPORTANT]
> **Measured-only status:**
> - **No reboot was performed** — `/boot/ubootefi.var` remains armed (`7aeb485e79de437098365ab235a9b722`,
>   `1336` B, `LoaderEntryOneShot=debian-s10.conf`), `/boot/ubootefi.var.orig`,
>   `/boot/loader/loader.conf`, and all 4 entries (including `safemode.conf`) are
>   unchanged, and `/var/lib/machines/debian-s10/var/log/debian-s10-finger-check/`
>   remains empty.
> - **Physical finger touch and live post-boot kiosk verification remain
>   pending** until the next real Debian boot.

### Measured lockout risk and kiosk session fix

Read-only inspection of `/var/lib/machines/debian-s10` identified a lockout risk
once `#13` switches the default boot to Debian:

- **Measured BEFORE state:**
  - `/home/debian/.config/dconf/user` held
    `org.gnome.desktop.session idle-delay = uint32 300` and
    `org.gnome.desktop.screensaver lock-enabled = true`.
  - `/usr/local/sbin/debian-s10-finger-verify` previously restored `idle-delay 300`
    and `lock-enabled true` at the end of every tap window.
  - `/usr/local/libexec/phosh` reads and honors `lock-enabled`
    (`DBus call SetActive: %d, lock-enabled: %d`), while the `debian` account
    password field is locked (`passwd -S debian` -> `L`; `/etc/shadow` and
    `/etc/passwd` intentionally untouched, key-only SSH unaffected).
  - **Consequence:** after `300` s of idle on a normal Debian boot, Phosh would
    lock the display with no touch-usable unlock credential.
- **Staged changes (in `/var/lib/machines/debian-s10` and committed byte-identically):**
  - Extended `/usr/local/libexec/omnipha-ui-session` (repo copy:
    [omnipha-ui-session](../../../tools/s10-debian/kiosk-session/omnipha-ui-session), MD5
    `29ceb0d0db30d9cbc6a00bf2107390fa`) right after `DBUS_SESSION_BUS_ADDRESS`
    becomes available to idempotently run
    `gsettings set org.gnome.desktop.session idle-delay 0 2>/dev/null || true`
    and
    `gsettings set org.gnome.desktop.screensaver lock-enabled false 2>/dev/null || true`
    (preserving session startup if `gsettings` fails under `set -eu`).
  - Updated `/usr/local/sbin/debian-s10-finger-verify` (repo copy:
    [debian-s10-finger-verify](../../../tools/s10-debian/kiosk-session/debian-s10-finger-verify), MD5
    `5a4de2291ed73df2ea131bc10b423c8c`) so the post-window restore sets
    `idle-delay 0` and `lock-enabled false` instead of `300` and `true`
    (also recorded in `report.txt`: `kiosk_session: idle-delay=0 lock-enabled=false preserved at end of window (not reverted to 300/true)`).
  - Updated `/home/debian/.config/dconf/user` (`debian:debian`, `1510` B) in the
    rootfs via `dbus-run-session` to the exact kiosk state (`uint32 0`,
    `false`); `/etc/shadow` and `/etc/passwd` were not modified.

### Chroot verification evidence (no reboot)

- **Syntax and byte-identity:** `chroot /var/lib/machines/debian-s10 sh -n /usr/local/libexec/omnipha-ui-session`
  and `bash -n /usr/local/sbin/debian-s10-finger-verify` passed; `cmp -s`
  confirmed both staged rootfs files are byte-identical to
  `devices/samsung-beyond2lte/kiosk-session/`.
- **GSettings BEFORE / AFTER (chroot `debian` user, scratch copy and live rootfs `dconf`):**
  - **BEFORE:** `org.gnome.desktop.session idle-delay` = `uint32 300`,
    `org.gnome.desktop.screensaver lock-enabled` = `true`.
  - **AFTER (`omnipha-ui-session` commands via `dbus-run-session`):**
    `org.gnome.desktop.session idle-delay` = `uint32 0`,
    `org.gnome.desktop.screensaver lock-enabled` = `false` (idempotent on repeat;
    broken `DBUS_SESSION_BUS_ADDRESS` check under `set -eu` exited `0`;
    existing `mobi.phosh.shell` and `screen-keyboard-enabled` keys preserved).
- **`debian-s10-finger-verify` dry-run (chroot, scratch `/tmp` dir, stubbed `systemctl reboot`):**
  - Zero executable occurrences of `idle-delay 300` or `lock-enabled true` in
    `/usr/local/sbin/debian-s10-finger-verify`.
  - Dry-run on a scratch copy of the `300`/`true` `dconf` DB (both full script
    flow and isolated post-window block after resetting to `300`/`true`) ended
    with `idle-delay = uint32 0` and `lock-enabled = false`, while leaving live
    `/var/lib/machines/debian-s10/var/log/debian-s10-finger-check/` empty.
- **Unverified without reboot:** live Phosh idle behavior (`> 300` s on the real
  panel) and `greetd` session startup on hardware can only be verified on the
  next Debian boot.

### Ride-along diagnosis: boot #3 `System clock synchronized: no`

Read-only inspection of the Debian rootfs and persistent journal
(`/var/lib/machines/debian-s10/var/log/journal/`) showed:

- **Unit and config state:** `systemd-timesyncd` (`257.13-1~deb13u1`) is
  `enabled` (`sysinit.target.wants/systemd-timesyncd.service`),
  `/etc/systemd/timesyncd.conf` (`1076` B) is present with Debian defaults
  (`FallbackNTP=0.debian.pool.ntp.org 1.debian.pool.ntp.org 2.debian.pool.ntp.org 3.debian.pool.ntp.org`),
  `/usr/lib/systemd/ntp-units.d/80-systemd-timesync.list` is present
  (`NTP service: active`), and `systemd-time-wait-sync` is `disabled` (Debian
  default).
- **Journal timing evidence:**
  - In boot #3 (`2026-12-08`): `wlp1s0` activated at `21:36:46` UTC, DHCPv6
    lease completed at `21:36:50` UTC, and the T0 `timedatectl` snapshot ran at
    `21:36:58` UTC (reporting `System clock synchronized: no`). After three
    initial NTP reply timeouts (`21:37:20..40`), `systemd-timesyncd` contacted
    `2.debian.pool.ntp.org` and logged
    `Initial clock synchronization to Tue 2026-12-08 21:37:41.369339 UTC` —
    `43` s after the T0 snapshot.
  - In the `2026-12-09` boot: `systemd-timesyncd` likewise logged
    `Initial clock synchronization to Wed 2026-12-09 00:56:27.024661 UTC` via
    `2.debian.pool.ntp.org` (`~41` s after unit start).
- **Result:** No config file is missing and WLAN NTP synchronization already
  succeeds; the boot #3 report line was a T0 sampling-timing artifact before
  initial sync finished. No `systemd-timesyncd` changes were staged.

## 11. Completion pipeline kiosk evidence capture (#13)

> [!IMPORTANT]
> **Measured-only status:**
> - **No reboot was performed** — `/boot/ubootefi.var` remains armed (`7aeb485e79de437098365ab235a9b722`,
>   `1336` B, `LoaderEntryOneShot=debian-s10.conf`), `/boot/ubootefi.var.orig`
>   (`3d85559fa46e64a5a2c44edee7cbbab5`, `1232` B), `/boot/loader/loader.conf`,
>   and all 4 entries (including `safemode.conf`) are unchanged.
> - **The completion pipeline remains at `STAGE=WAIT`** and physical finger
>   touch + live `DEBBOOT`/`RESTORE` kiosk evidence remain pending until the
>   next real Debian boot.

### Committed script & additive kiosk evidence in `measure_debian_stability()`

The staged completion pipeline script
`/var/lib/machines/debian-s10/usr/local/sbin/debian-s10-complete-after-tap` is
now committed byte-identically as
[debian-s10-complete-after-tap](../../../tools/s10-debian/completion-pipeline/debian-s10-complete-after-tap)
(live and repo MD5 `59449638342b256acd5c555ab835ddd9`). State-machine semantics
(`WAIT -> ARMED -> DEFAULT -> DEBBOOT -> ROLLBACK -> RESTORE -> COMPLETE`, guard
conditions, `restore_nura_and_fail` paths, and `STABILITY_MIN_SEC=600`) are
unchanged.

Every Debian-side stability measurement (`measure_debian_stability()`, used by
`STAGE 4: DEBBOOT` and `STAGE 6: RESTORE`) now calls `collect_kiosk_evidence()`
and appends the following supervisor-readable fields to `report.txt`:

- **`kiosk_gsettings_idle_delay=<value|unavailable>`** — readback of
  `org.gnome.desktop.session idle-delay` as user `debian` on
  `DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus` (expected on live
  Debian: `uint32 0`).
- **`kiosk_gsettings_lock_enabled=<value|unavailable>`** — readback of
  `org.gnome.desktop.screensaver lock-enabled` as user `debian` on
  `DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus` (expected on live
  Debian: `false`).
- **`timedatectl_clock_sync=<line|unavailable>`** — exact
  `System clock synchronized: ...` line from `timedatectl` (expected on live
  Debian at `T >= 600` s with WLAN: `System clock synchronized: yes`).
- **`timedatectl_ntp_service=<line|unavailable>`** — exact `NTP service: ...`
  line from `timedatectl` (expected: `NTP service: active`).
- **`kiosk_screenshot=<path (bytes)|unavailable>`** — captures
  `screen-kiosk-unlocked.png` in the pipeline log directory
  (`/var/log/debian-s10-complete/screen-kiosk-unlocked.png` live on Debian,
  `<dry-run-dir>/complete/screen-kiosk-unlocked.png` in `--dry-run`) via
  `grim` as user `debian` with `XDG_RUNTIME_DIR=/run/user/1000` and
  `WAYLAND_DISPLAY=wayland-0` (after `>= 600` s uptime, past the `300` s idle
  threshold).
- **Failure-tolerance indicator:** if any of `gsettings`, `timedatectl`, or
  `grim` / session bus / Wayland socket is unavailable, the script logs
  `kiosk evidence: unavailable` without failing `measure_debian_stability()` or
  changing any stage transition (otherwise it logs `kiosk_evidence=ok`).

### Next-reboot checklist continuity

The existing next-reboot checklist stays valid without modification:

1. **Physical finger tap (`s6sy761`):** the next `mb007` reboot consumes
   `LoaderEntryOneShot=debian-s10.conf` and starts the `1800` s tap window; a
   human taps `>= 1` target ring on the physical panel so
   `/var/log/debian-s10-finger-check/STATUS` records `STATUS=done` and
   `report.txt` records `real_tap_ok=1` (`idle-delay 0` / `lock-enabled false`
   preserved at the end of the window).
2. **`DEBBOOT` & `RESTORE` pipeline evidence:** once the completion pipeline
   advances through `ARMED -> DEFAULT -> DEBBOOT -> ROLLBACK -> RESTORE -> COMPLETE`,
   inspect `/var/lib/machines/debian-s10/var/log/debian-s10-complete/report.txt`
   for `kiosk_gsettings_idle_delay=uint32 0`,
   `kiosk_gsettings_lock_enabled=false`,
   `timedatectl_clock_sync=System clock synchronized: yes`,
   `timedatectl_ntp_service=NTP service: active`, `kiosk_evidence=ok`, and the
   captured
   `/var/lib/machines/debian-s10/var/log/debian-s10-complete/screen-kiosk-unlocked.png`
   (showing the unlocked `deck` session past `300` s idle).

### Verification evidence (no reboot, temp copies only)

- **Syntax & byte-identity:** `bash -n` and `sh -n` passed on both Nura and
  inside `chroot /var/lib/machines/debian-s10`; `cmp -s` confirmed the live
  rootfs script and committed repo copy are byte-identical (MD5
  `59449638342b256acd5c555ab835ddd9`).
- **No-evidence guard & repeat idempotency (`--sim-finger-ok 0` on temp `.orig` copy):**
  stopped at `STAGE=WAIT`, wrote no `STATUS` file, left temp `ubootefi.var` at
  `3d85559fa46e64a5a2c44edee7cbbab5`, and a repeat run recorded `STAGE_RECORDED=WAIT`
  only once.
- **Full `--dry-run` walk on temp copy of `/boot/ubootefi.var.orig`:**
  walked `WAIT -> ARMED -> DEFAULT -> DEBBOOT -> ROLLBACK -> RESTORE -> COMPLETE`
  with `STATUS=complete` (`EFFECTIVE_DEFAULT=debian-s10.conf`,
  `UBOOTEFI_MD5=c9e9d904eae5f593dbe5621390ccee12`), each stage recorded once in
  `report.txt`. Both `STAGE 4: DEBBOOT STABILITY MEASUREMENT` and
  `STAGE 6: RESTORE STABILITY MEASUREMENT` logged:
  - `kiosk_gsettings_idle_delay=unavailable`
  - `kiosk_gsettings_lock_enabled=unavailable`
  - `timedatectl_clock_sync=System clock synchronized: yes`
  - `timedatectl_ntp_service=NTP service: active`
  - `kiosk_screenshot=unavailable`
  - `kiosk evidence: unavailable`
  - `stability_result=PASS`
  proving failure tolerance when no `debian` user/session bus/Wayland socket is
  present on Nura. Mid-flight (`2412 -> 2412` B) and post-`COMPLETE`
  (`8211 -> 8211` B, `STATUS` MD5 `13868340b7e5c6f1150e1b201ee04f4a` unchanged)
  repeat dry runs were idempotent with no duplicate stages, var mutation, or
  reboot request.
- **Isolated chroot live-bus `gsettings` check (`unshare -m`):** with a
  throwaway `dbus-daemon` listening on `/run/user/1000/bus` inside the Debian
  chroot, `runuser -u debian -- env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus gsettings get`
  returned `uint32 0` (`idle-delay`) and `false` (`lock-enabled`) while leaving
  `/var/lib/machines/debian-s10/run/user/`, `debian-s10-complete/`, and
  `debian-s10-finger-check/` untouched.
- **Live `/boot/*` files BEFORE and AFTER all tests (byte-identical, mtimes unchanged):**
  - `/boot/ubootefi.var`: `7aeb485e79de437098365ab235a9b722` (`1336` B, `2026-12-09 02:44:38 +0000`)
  - `/boot/ubootefi.var.orig`: `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B, `2026-12-08 20:35:16 +0000`)
  - `/boot/ubootefi.var.bak-20261209T024439Z`: `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B, `2026-12-09 02:44:38 +0000`)
  - `/boot/loader/loader.conf`: `81d64989ce41b16d6b9bcf80d8256b7c` (`65` B, `2026-12-07 02:58:24 +0000`)
  - `/boot/loader/entries/debian-s10.conf`: `8b9766dd8d5faa832fec81784051efd2` (`555` B, `2026-12-08 21:30:34 +0000`)
  - `/boot/loader/entries/pmos-mb007.conf`: `5f16f791f4bd5ebae114b14592def533` (`571` B, `2026-12-07 08:53:08 +0000`)
  - `/boot/loader/entries/pmos-s10-prod-c08cce262.conf`: `2a916458013012642660872258d48794` (`533` B, `2026-12-07 02:58:24 +0000`)
  - `/boot/loader/entries/safemode.conf`: `51fb0408a791aa6c96e8a050e6105fbd` (`422` B, `2026-11-13 15:02:00 +0000`)

## 12. Completion pipeline systemd wiring & Nura resume timer (#13)

> [!IMPORTANT]
> **Measured-only status:**
> - **No reboot was performed and no `/boot` write occurred** — `/boot/ubootefi.var`
>   remains armed (`7aeb485e79de437098365ab235a9b722`, `1336` B,
>   `LoaderEntryOneShot=debian-s10.conf`), `/boot/ubootefi.var.orig`
>   (`3d85559fa46e64a5a2c44edee7cbbab5`, `1232` B), `/boot/loader/loader.conf`
>   (`81d64989ce41b16d6b9bcf80d8256b7c`, `65` B), and all 4 entries (including
>   `safemode.conf` `51fb0408a791aa6c96e8a050e6105fbd`, mtime `2026-11-13`)
>   are unchanged.
> - **Still pending the next real boot:** physical human finger touch on
>   `s6sy761`, live pipeline transitions (`ARMED -> DEFAULT -> DEBBOOT -> ROLLBACK -> RESTORE -> COMPLETE`),
>   and live `DEBBOOT`/`RESTORE` kiosk evidence capture.

### Committed reproducibility files (byte-identical copies)

The following staged configuration, systemd unit/timer, and overlay source files
from `/var/lib/machines/debian-s10` are committed byte-identically (verified
with `cmp -s`):

- **[debian-s10-finger-overlay.c](../../../tools/s10-debian/kiosk-session/debian-s10-finger-overlay.c)**
  (`<- /usr/local/src/debian-s10-finger-overlay.c`, `16884` B, MD5
  `08c29b785c899166b0712462884ac6eb`):
  - **Compiled ELF stays staged-only (not committed):**
    `/var/lib/machines/debian-s10/usr/local/libexec/debian-s10-finger-overlay`
    (`72864` B, MD5 `35db9462eb0362966d08ff5a3de7fbc6`), built against GTK3 /
    GDK Wayland and Cairo (`libgtk-3.so.0`, `libgdk-3.so.0`, `libcairo.so.2`,
    `libwayland-client.so.0`).
  - **Source contract:** accepts `$OUT` (log directory), `target_taps` (`5`),
    and `timeout_sec` (`1800`); writes `overlay_ready`, `tap_count`,
    `tap_completed`, `taps_done`, and `taps_timeout` into `$OUT`; logs GDK
    events (`OVERLAY_START`, `GDK_TOUCH_BEGIN`, `GDK_TOUCH_UPDATE`,
    `GDK_TOUCH_END`, `GDK_TOUCH_CANCEL`, `GDK_BUTTON_PRESS`, `OVERLAY_EXIT`) to
    `$OUT/gdk-events.log`; displays `"Taps: %d (min %d OK) COMPLETE - Rebooting to Nura..."`
    on completion and `"TIMEOUT (0 taps) - Rebooting to Nura..."` on timeout.
- **[debian-s10-finger-verify.service](../../../tools/s10-debian/systemd/debian-s10-finger-verify.service)**
  (`<- /etc/systemd/system/debian-s10-finger-verify.service`, `288` B, MD5
  `ff3a3eaf6d3fa00d1a786899e95de134`).
- **[debian-s10-complete.service](../../../tools/s10-debian/systemd/debian-s10-complete.service)**
  (`<- /etc/systemd/system/debian-s10-complete.service`, `308` B, MD5
  `26d477428df3645b06468782d722835b`).
- **[debian-s10-complete.timer](../../../tools/s10-debian/systemd/debian-s10-complete.timer)**
  (`<- /etc/systemd/system/debian-s10-complete.timer`, `224` B, MD5
  `74681342f30233a30a0b685884ff695c`).
- **[greetd-config.toml](../../../tools/s10-debian/kiosk-session/greetd-config.toml)**
  (`<- /etc/greetd/config.toml`, `188` B, MD5
  `b290ddb04b8c7f12121cb1b42410cf08`), documenting `keel` (`greetd`) wiring
  (`vt = 7`, `initial_session` and `default_session` running
  `/usr/local/libexec/omnipha-ui-session` as user `debian`).

### Systemd wiring & Nura resume timer

- **Debian boots:**
  - `debian-s10-finger-verify.service` (enabled in `graphical.target.wants/`,
    `After=graphical.target network-online.target ssh.service greetd.service`,
    `ExecStart=/usr/local/sbin/debian-s10-finger-verify`).
  - `debian-s10-complete.service` (enabled in `graphical.target.wants/`,
    `Type=oneshot`, `TimeoutStartSec=120`,
    `ExecStart=/usr/local/sbin/debian-s10-complete-after-tap`) and
    `debian-s10-complete.timer` (enabled in `timers.target.wants/`,
    `OnBootSec=60s`, `OnUnitActiveSec=60s`, `AccuracySec=5s`).
- **Nura (`mb007`) resume timer:**
  - `debian-s10-complete-nura.timer` (active on Nura since
    `2026-12-09 01:28:48 UTC`, verified `active (waiting)` this turn with next
    trigger `2026-12-09 04:39:31 UTC`) runs every `60s` (`OnBootSec=25s`,
    `OnUnitActiveSec=60s`, `AccuracySec=5s`) to trigger
    `debian-s10-complete-nura.service` (`TimeoutStartSec=120`,
    `ExecStart=/var/lib/machines/debian-s10/usr/local/sbin/debian-s10-complete-after-tap --root /var/lib/machines/debian-s10`).
  - Both `debian-s10-complete-nura.timer` and
    `debian-s10-complete-nura.service` enforce
    `ConditionPathExists=/var/lib/machines/debian-s10/var/log/debian-s10-finger-check/STATUS`
    and
    `ConditionPathExists=!/var/lib/machines/debian-s10/var/log/debian-s10-complete/STATUS`.
- **State and evidence directories:**
  - Completion state lives in `/var/lib/machines/debian-s10/var/log/debian-s10-complete/`
    (`STAGE` currently `WAIT`, `report.txt` recording
    `STAGE_RECORDED=WAIT at 2026-12-09T00:55:48+00:00`).
  - Finger evidence lives in `/var/lib/machines/debian-s10/var/log/debian-s10-finger-check/`
    (currently empty, `0755 root:root`).

### Committed pipeline and boot helpers (byte-identical copies)

The four staged helpers below from `/var/lib/machines/debian-s10` are now
committed byte-identically to this repository (every copy verified with
`sudo cmp -s` and matching MD5):

| Helper | Repo path | Staged path inside `/var/lib/machines/debian-s10` | Size (B) | MD5 |
| --- | --- | --- | --- | --- |
| `debian_s10_ubootefi.py` | [lib/debian_s10_ubootefi.py](../../../tools/s10-debian/lib/debian_s10_ubootefi.py) | `/usr/local/lib/debian_s10_ubootefi.py` | `9425` | `997212bc59d278cb760615f8cf507229` |
| `debian-s10-make-default` | [completion-pipeline/debian-s10-make-default](../../../tools/s10-debian/completion-pipeline/debian-s10-make-default) | `/usr/local/sbin/debian-s10-make-default` | `6083` | `da748b19d76f106dcaae93dea03f90d2` |
| `debian-s10-rollback-nura` | [completion-pipeline/debian-s10-rollback-nura](../../../tools/s10-debian/completion-pipeline/debian-s10-rollback-nura) | `/usr/local/sbin/debian-s10-rollback-nura` | `6099` | `6f8d1bbeb739838960d4ee901365370a` |
| `debian-s10-verify` | [boot-verify/debian-s10-verify](../../../tools/s10-debian/boot-verify/debian-s10-verify) | `/usr/local/sbin/debian-s10-verify` | `6009` | `0e73e99efa01991402b3c818962945af` |

### After-reboot checklist addition (pending the next real boot)

- **Expected `STAGE` transitions:** once physical tap evidence is captured
  (`STATUS=done` and `real_tap_ok=1`), `/var/lib/machines/debian-s10/var/log/debian-s10-complete/STAGE`
  is expected to advance through
  `WAIT -> ARMED -> DEFAULT -> DEBBOOT -> ROLLBACK -> RESTORE -> COMPLETE`,
  ending with `STATUS=complete` in
  `/var/lib/machines/debian-s10/var/log/debian-s10-complete/STATUS`.
- **Expected `report.txt` kiosk evidence fields:** during `STAGE 4: DEBBOOT`
  and `STAGE 6: RESTORE` stability checks (`T >= 600` s),
  `/var/lib/machines/debian-s10/var/log/debian-s10-complete/report.txt` records
  `kiosk_gsettings_idle_delay`, `kiosk_gsettings_lock_enabled`,
  `timedatectl_clock_sync`, `timedatectl_ntp_service`, `kiosk_screenshot`
  (`screen-kiosk-unlocked.png`), and `kiosk_evidence=ok`.
- **Timeout path:** if the human misses the `1800` s tap window,
  `debian-s10-finger-verify` writes `STATUS=timeout` into
  `/var/log/debian-s10-finger-check/STATUS` and reboots back to Nura; the
  completion pipeline stays at `STAGE=WAIT` without mutating boot entries;
  re-arm the one-shot with [debian-s10-arm-oneshot](../../../tools/s10-debian/arm-oneshot/debian-s10-arm-oneshot)
  before the next attempt.

## 13. Pre-tap readiness verification & timeout contract (#13)

Read-only verification pass executed on `mb007` at `2026-12-09 04:52 UTC` (no
reboot, no writes to `/boot`, no modifications inside
`/var/lib/machines/debian-s10`):

### Live `/boot` state (measured as root)

- `/boot/ubootefi.var`: `1336` B, MD5 `7aeb485e79de437098365ab235a9b722`, mtime
  `2026-12-09 02:44:38 +0000`; parsed valid with `LoaderEntryOneShot='debian-s10.conf'`
  present, `LoaderEntryDefault` absent, and `effective_default='pmos-s10-prod-c08cce262.conf'`.
- `/boot/ubootefi.var.orig`: `1232` B, MD5 `3d85559fa46e64a5a2c44edee7cbbab5`,
  mtime `2026-12-08 20:35:16 +0000`.
- `/boot/ubootefi.var.bak-20261209T024439Z`: `1232` B, MD5
  `3d85559fa46e64a5a2c44edee7cbbab5`, mtime `2026-12-09 02:44:38 +0000`.
- `/boot/loader/loader.conf`: `65` B, MD5 `81d64989ce41b16d6b9bcf80d8256b7c`,
  mtime `2026-12-07 02:58:24 +0000` (`default pmos-s10-prod-c08cce262.conf`,
  `timeout 30`, `console-mode max`).
- `/boot/loader/entries/debian-s10.conf`: `555` B, MD5 `8b9766dd8d5faa832fec81784051efd2`,
  mtime `2026-12-08 21:30:34 +0000`.
- `/boot/loader/entries/pmos-mb007.conf`: `571` B, MD5 `5f16f791f4bd5ebae114b14592def533`,
  mtime `2026-12-07 08:53:08 +0000`.
- `/boot/loader/entries/pmos-s10-prod-c08cce262.conf`: `533` B, MD5 `2a916458013012642660872258d48794`,
  mtime `2026-12-07 02:58:24 +0000`.
- `/boot/loader/entries/safemode.conf`: `422` B, MD5 `51fb0408a791aa6c96e8a050e6105fbd`,
  mtime `2026-11-13 15:02:00 +0000` (untouched).

### Pipeline, Nura host & Debian rootfs readiness

- **Pipeline state:** `/var/lib/machines/debian-s10/var/log/debian-s10-complete/STAGE`
  is `WAIT` (`STATUS` absent; `report.txt` `178` B recording
  `STAGE_RECORDED=WAIT at 2026-12-09T00:55:48+00:00`).
  `/var/lib/machines/debian-s10/var/log/debian-s10-finger-check/` is an empty
  directory (`0755`, `root:root`).
- **Nura health & resume timer:** kernel `7.2.0-rc2-gc08cce262d6c`,
  `systemctl is-system-running` = `running`, `0` failed units (`0 loaded units listed`),
  uptime `3:23` (`04:52:05 UTC`), `/sys/fs/pstore/` empty.
  `debian-s10-complete-nura.timer` is `enabled` and `active (waiting)` since
  `2026-12-09 01:28:48 UTC` (`OnBootSec=25s`, `OnUnitActiveSec=60s`,
  `AccuracySec=5s`, guarded by `ConditionPathExists` on
  `debian-s10-finger-check/STATUS` and `!debian-s10-complete/STATUS`).
- **Debian rootfs units, overlay & kiosk dconf:**
  - `graphical.target.wants/` links present for both
    `debian-s10-finger-verify.service` and `debian-s10-complete.service`;
    `timers.target.wants/debian-s10-complete.timer` present.
  - Overlay binary `/var/lib/machines/debian-s10/usr/local/libexec/debian-s10-finger-overlay`:
    `72864` B, mode `0755`, MD5 `35db9462eb0362966d08ff5a3de7fbc6`, mtime
    `2026-12-09 00:16:38 +0000`.
  - Read-only `gsettings get` in an isolated `unshare -m` chroot copy of
    `/home/debian/.config/dconf/user` (`1510` B, `0664`, `1000:1000`, MD5
    `c3e2323c5f435cc55161a17a969dbdc5`) returned `org.gnome.desktop.session idle-delay`
    = `uint32 0` and `org.gnome.desktop.screensaver lock-enabled` = `false` (live
    `dconf/user` MD5 and mtime `2026-12-09 03:53:24 +0000` unchanged).

### Measured timeout & `STATUS` trigger contract

Measured directly from [debian-s10-finger-verify](../../../tools/s10-debian/kiosk-session/debian-s10-finger-verify)
(MD5 `5a4de2291ed73df2ea131bc10b423c8c`) and
[debian-s10-complete-after-tap](../../../tools/s10-debian/completion-pipeline/debian-s10-complete-after-tap)
(MD5 `59449638342b256acd5c555ab835ddd9`):

- **Window persistence & archiving:** `debian-s10-finger-verify` (`WINDOW_SEC=1800`,
  `MIN_TAPS=1`, `TARGET_TAPS=5`) remains enabled in `graphical.target.wants/` and
  re-runs on every Debian boot unless `/var/log/debian-s10-finger-check/STATUS`
  already matches `^STATUS=done([[:space:]]|$)`. Any non-empty leftover capture
  directory is moved to `${OUT}.prev-<YYYYMMDDTHHMMSSZ>` before starting a new
  capture.
- **Tap success (`REAL_TAP_OK=1`):** requires `FINAL_TAPS >= 1`,
  `GDK_TOUCH_BEGIN >= 1` and `GDK_TOUCH_END >= 1` in `gdk-events.log`, and
  either `ABS_MT_POSITION_X >= 1` in `evtest-s6sy761.log` or `TOUCH_DOWN >= 1` in
  `libinput-s6sy761.log`. Writes `STATUS=done` and
  `DONE_TAPS <FINAL_TAPS> <ISO-timestamp>` to
  `/var/log/debian-s10-finger-check/STATUS`, preserves `idle-delay 0` /
  `lock-enabled false`, syncs, and executes `systemctl reboot` back to Nura.
- **Timeout (`REAL_TAP_OK=0`):** writes `STATUS=timeout` and
  `TIMEOUT_TAPS <FINAL_TAPS> <ISO-timestamp>` to
  `/var/log/debian-s10-finger-check/STATUS`, captures `screen-3-timeout.png`
  when `$OUT/taps_timeout` exists, preserves `idle-delay 0` /
  `lock-enabled false`, syncs, and executes `systemctl reboot` back to Nura
  default (so a blind reboot self-heals).
- **Only trigger for `complete-after-tap`:** `has_finger_evidence()` requires
  **both** `^STATUS=done([[:space:]]|$)` in `debian-s10-finger-check/STATUS` and
  `^real_tap_ok=1([[:space:]]|$)` in `debian-s10-finger-check/report.txt`.
  `STATUS=done` (paired with `real_tap_ok=1`) is the only trigger that advances
  `STAGE=WAIT` to `STAGE=ARMED -> DEFAULT -> ...`; `STATUS=timeout` fails
  `has_finger_evidence()` and leaves `complete-after-tap` inert at `STAGE=WAIT`
  without mutating `/boot/ubootefi.var` or any loader entry.
- **Re-arming after timeout:** booting Debian via `LoaderEntryOneShot=debian-s10.conf`
  consumes the one-shot variable, returning subsequent boots to Nura default
  (`pmos-s10-prod-c08cce262.conf`); re-arming the next tap window requires
  explicitly running [debian-s10-arm-oneshot](../../../tools/s10-debian/arm-oneshot/debian-s10-arm-oneshot)
  on Nura (no automatic re-arm timer or loop exists).

## 14. Self-healing Nura one-shot re-arm gate (#25, Refs #13)

> [!IMPORTANT]
> **No-boot / no-default-change scope:** This section adds automatic one-shot
> re-arming on Nura while issue `#13` is unfinished. No reboot was performed,
> `/var/lib/machines/debian-s10` was not modified, Nura
> (`pmos-s10-prod-c08cce262.conf`) stays the default boot entry, and
> `safemode.conf` (`51fb0408a791aa6c96e8a050e6105fbd`, mtime `2026-11-13`) is
> untouched.

### Installed Nura files (byte-identical to repo via `sudo cmp -s`)

| Artifact | Repo path | Installed Nura path | Mode | Size (B) | MD5 |
| --- | --- | --- | --- | --- | --- |
| `debian-s10-rearm-nura` | [arm-oneshot/debian-s10-rearm-nura](../../../tools/s10-debian/arm-oneshot/debian-s10-rearm-nura) | `/usr/local/sbin/debian-s10-rearm-nura` | `0755` | `15422` | `93e15d45983913699b663840ec96f076` |
| `debian-s10-rearm-nura.service` | [systemd/debian-s10-rearm-nura.service](../../../tools/s10-debian/systemd/debian-s10-rearm-nura.service) | `/etc/systemd/system/debian-s10-rearm-nura.service` | `0644` | `413` | `87f41faf8ae3930f1cadd54a9f9e9d11` |
| `debian-s10-rearm-nura.timer` | [systemd/debian-s10-rearm-nura.timer](../../../tools/s10-debian/systemd/debian-s10-rearm-nura.timer) | `/etc/systemd/system/debian-s10-rearm-nura.timer` | `0644` | `304` | `c3a7ea5cdf05a363179083459494074a` |

### Gate logic (fail-closed)

`debian-s10-rearm-nura` runs at Nura boot (`multi-user.target`,
`After=local-fs.target boot.mount`, `RequiresMountsFor=/boot`) and on a
`5min` monotonic timer (`OnBootSec=20s`, `OnUnitActiveSec=5min`,
`AccuracySec=5s`), serialized via `flock` on `/run/debian-s10-rearm-nura/.lock`.
Both systemd units carry
`ConditionPathExists=!/var/lib/machines/debian-s10/var/log/debian-s10-complete/STATUS`.
Before touching `/boot/ubootefi.var`, `evaluate_gate()` requires **all** of the
following preconditions (any failure blocks with `action=blocked` and exits `0`
without writing):

1. `/var/lib/machines/debian-s10/var/log/debian-s10-complete/STATUS` is absent.
2. `/var/lib/machines/debian-s10/var/log/debian-s10-complete/STAGE` is absent or
   `WAIT` (`COMPLETE` or any post-`WAIT` stage `ARMED..RESTORE` blocks).
3. `/var/lib/machines/debian-s10/var/log/debian-s10-finger-check/STATUS` is
   absent or `STATUS=timeout` (`STATUS=done` or any other token blocks); and
   `finger-check/report.txt` does not contain `real_tap_ok=1`.
4. `debian-s10-finger-verify.service` is present, unmasked, and enabled in
   `/var/lib/machines/debian-s10/etc/systemd/system/graphical.target.wants/`.
5. `LoaderEntryDefault` is absent from `/boot/ubootefi.var`,
   `effective_default` is `pmos-s10-prod-c08cce262.conf`, and all three required
   entries (`debian-s10.conf`, `pmos-s10-prod-c08cce262.conf`, `safemode.conf`)
   are present.

### Arm state machine & idempotency

```text
  [timer / boot trigger]
           |
           v
  ConditionPathExists=!.../debian-s10-complete/STATUS
           |
           v
     evaluate_gate() ──(any finished/disabled/default-set guard fails)──> action=blocked (no write)
           |
        (allowed)
           v
  debian-s10-arm-oneshot --dry-run  ──(current_md5 == predicted_md5 && oneshot==debian-s10.conf)──> action=noop_already_armed (skip write, no backup)
           |
     (one-shot consumed / md5 differs)
           v
  debian-s10-arm-oneshot (live)
    -> dated backup first -> atomic write LoaderEntryOneShot=debian-s10.conf
    -> re-parse CRC32 + roundtrip + LoaderEntryDefault-absent check
    -> action=armed (no reboot, no reboot scheduled)
```

- **No log spam:** With `--quiet` (used by `debian-s10-rearm-nura.service`),
  the last signature (`<action>|<reason>|<md5>`) is cached in
  `/run/debian-s10-rearm-nura/last_state`. Repeated ticks with unchanged
  `noop_already_armed` or `blocked` state emit zero stdout/stderr lines.
- **No reboot:** `debian-s10-rearm-nura` never calls or schedules `reboot` /
  `systemctl reboot`; it only ensures the next reboot boots `debian-s10.conf`.

### How to disable

- **Disable the Nura re-arm units immediately:**
  ```sh
  sudo systemctl disable --now debian-s10-rearm-nura.timer debian-s10-rearm-nura.service
  ```
- **Gate-level stop (automatic once `#13` completes):** Any of
  `finger-check/STATUS` = `STATUS=done`, `complete/STAGE` = `COMPLETE`,
  `complete/STATUS` present, or disabling `debian-s10-finger-verify.service` in
  the Debian rootfs stops re-arming without changing the Nura systemd units.
  Note that disabling stops *future* re-arming; an already-armed one-shot
  remains armed until booted or restored from backup.

### Measured evidence (2026-12-09 05:13 UTC)

- **Live Nura unit & timer state:**
  - `systemctl is-enabled debian-s10-rearm-nura.service debian-s10-rearm-nura.timer`: `enabled`, `enabled`.
  - `systemctl is-active debian-s10-rearm-nura.timer`: `active` (`active (waiting)` since `2026-12-09 05:13:25 UTC`).
  - `systemctl list-timers debian-s10-rearm-nura.timer`: `LAST` `2026-12-09 05:13:25 UTC`, `NEXT` `2026-12-09 05:18:43 UTC`.
  - First service run (`05:13:25 UTC`): `action=noop_already_armed reason=unfinished(stage=WAIT,finger_status=absent,finger_verify=enabled) md5=7aeb485e79de437098365ab235a9b722 oneshot=present(debian-s10.conf)`.
  - Second service run (`05:13:43 UTC`): `0` script log lines (`--quiet` cache match in `/run/debian-s10-rearm-nura/last_state`).
- **Live `/boot/*` unchanged before and after enablement & service runs:**
  - `/boot/ubootefi.var`: `1336` B, MD5 `7aeb485e79de437098365ab235a9b722`, mtime `2026-12-09 02:44:38 +0000` (no new `.bak-*` created; only `.bak-20261209T024439Z` `3d85559fa46e64a5a2c44edee7cbbab5` exists).
  - `/boot/ubootefi.var.orig`: `1232` B, MD5 `3d85559fa46e64a5a2c44edee7cbbab5`, mtime `2026-12-08 20:35:16 +0000`.
  - `/boot/loader/loader.conf`: `65` B, MD5 `81d64989ce41b16d6b9bcf80d8256b7c`, mtime `2026-12-07 02:58:24 +0000`.
  - All 4 entries unchanged, including `safemode.conf` (`422` B, MD5 `51fb0408a791aa6c96e8a050e6105fbd`, mtime `2026-11-13 15:02:00 +0000`).
- **Temp-copy gate & arming verification (against copies of `/boot/ubootefi.var.orig`, `3d85559fa46e64a5a2c44edee7cbbab5`, `1232` B):**
  - Unfinished (`STAGE=WAIT`, `finger_status=absent`, `finger_verify=enabled`): `gate_allowed=True`, `action=armed`, `3d85559fa46e64a5a2c44edee7cbbab5` -> `7aeb485e79de437098365ab235a9b722`, temp backup created (`ubootefi.var.bak-20261209T051357Z`), `oneshot=present(debian-s10.conf)`, `effective_default=pmos-s10-prod-c08cce262.conf`.
  - Repeat on already-armed temp copy: `action=noop_already_armed`, `backups_count=1` (no new backup), `--quiet` repeat stdout length `0`.
  - Unfinished (`STAGE=WAIT`, `finger_status=timeout`, `finger_verify=enabled`): `gate_allowed=True`, `action=armed`, `3d85559fa46e64a5a2c44edee7cbbab5` -> `7aeb485e79de437098365ab235a9b722`.
  - Finished (`finger-check/STATUS=done`): `gate_allowed=False`, `gate_reason=finger_status=done`, `action=blocked`, temp `ubootefi.var` stayed `3d85559fa46e64a5a2c44edee7cbbab5`.
  - Finished (`complete/STAGE=COMPLETE`, finger `STATUS` absent): `gate_allowed=False`, `gate_reason=complete_stage=COMPLETE`, `action=blocked`, temp `ubootefi.var` stayed `3d85559fa46e64a5a2c44edee7cbbab5`.
  - Finished (`complete/STATUS=complete`): `gate_allowed=False`, `gate_reason=complete_status=complete`, `action=blocked`, temp `ubootefi.var` stayed `3d85559fa46e64a5a2c44edee7cbbab5`.
  - Disabled `debian-s10-finger-verify.service`: `gate_allowed=False`, `gate_reason=finger_verify=not_enabled_in_graphical_target`, `action=blocked`, temp `ubootefi.var` stayed `3d85559fa46e64a5a2c44edee7cbbab5`.
  - `LoaderEntryDefault=debian-s10.conf` set: `gate_allowed=False`, `gate_reason=loader_entry_default_set=debian-s10.conf`, `action=blocked`, temp `ubootefi.var` stayed `c9e9d904eae5f593dbe5621390ccee12`.

## 15. Headless GLES2/Panfrost readiness probe (#27, Refs #13)

> [!IMPORTANT]
> **Additive chroot verification only (no reboot, no `/boot` writes):** This
> standalone GPU probe does not modify `debian-s10-finger-verify`,
> `debian-s10-complete-after-tap`, `omnipha-ui-session`, or any boot file.
> `/boot/ubootefi.var` remains armed (`7aeb485e79de437098365ab235a9b722`, `1336` B,
> `LoaderEntryOneShot=debian-s10.conf`), and `#13` remains open pending a
> physical human finger tap.

### Staged binary & committed source

- **Committed source (byte-identical via `cmp -s`):**
  [debian-s10-gpu-probe.c](../../../tools/s10-debian/gpu/debian-s10-gpu-probe.c)
  (`<- /var/lib/machines/debian-s10/usr/local/src/debian-s10-gpu-probe.c`,
  `12506` B, `0644`, MD5 `3617d49ff79cb4f1c5c1a8875025423c`).
- **Compiled binary (stays staged-only, not committed):**
  `/var/lib/machines/debian-s10/usr/local/bin/debian-s10-gpu-probe` (`73336` B,
  `0755`, MD5 `a8bdfd82372fb98c36951f040c0a7885`), built inside
  `chroot /var/lib/machines/debian-s10` with
  `gcc -Wall -Wextra -Werror -O2 /usr/local/src/debian-s10-gpu-probe.c -o /usr/local/bin/debian-s10-gpu-probe -lEGL -lGLESv2`
  (`ldd`: `libEGL.so.1`, `libGLESv2.so.2`, `libc.so.6`, `libGLdispatch.so.0`).

### Measured chroot output (`EGL_PLATFORM=surfaceless`)

Executed inside `unshare -m` with private bind mounts of `/dev`, `/sys`, and
`/proc` into `/var/lib/machines/debian-s10` (`chroot ... env -i PATH=/usr/local/bin:/usr/bin:/bin EGL_PLATFORM=surfaceless /usr/local/bin/debian-s10-gpu-probe`, exit `0`):

```text
EGL_PLATFORM_ENV=surfaceless
EGL_CLIENT_VERSION=1.5 libglvnd
EGL_CLIENT_EXTENSIONS=EGL_EXT_device_base EGL_EXT_device_enumeration EGL_EXT_device_query EGL_EXT_platform_base EGL_KHR_client_get_all_proc_addresses EGL_EXT_client_extensions EGL_KHR_debug EGL_EXT_platform_device EGL_EXT_explicit_device EGL_EXT_platform_wayland EGL_KHR_platform_wayland EGL_EXT_platform_x11 EGL_KHR_platform_x11 EGL_EXT_platform_xcb EGL_MESA_platform_gbm EGL_KHR_platform_gbm EGL_MESA_platform_surfaceless
EGL_INIT_VERSION=1.5
EGL_VENDOR=Mesa Project
EGL_VERSION=1.5
EGL_CLIENT_APIS=OpenGL OpenGL_ES
EGL_EXT_SURFACES=EGL_KHR_surfaceless_context
EGL_CONFIG=id=17 rgba=8,8,8,8 depth=0 stencil=0 surface_type=0x1 renderable_type=0x4d
SURFACE_MODE=pbuffer(64x64)
GL_VENDOR=Mesa
GL_RENDERER=Mali-G76 (Panfrost)
GL_VERSION=OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1
GL_SHADING_LANGUAGE_VERSION=OpenGL ES GLSL ES 3.10
READBACK_CORNER_RGBA=26,51,76,255
READBACK_CENTER_RGBA=0,255,0,255
FRAME_TIME_MS=7.947
STATUS=PASS renderer="Mali-G76 (Panfrost)" surface=pbuffer
```

- **Fail-closed check (no DRI nodes):** running in a plain `chroot` without
  `/dev/dri` mounted fell back to `GL_RENDERER=llvmpipe (LLVM 19.1.7, 128 bits)`
  (`FRAME_TIME_MS=11.025`) and exited `1` with
  `STATUS=FAIL reason=unexpected_non_panfrost_renderer`.

### What this proves & what remains unverified until a real Debian boot

- **Proved without a UI session:** Debian 13 (`trixie`) `arm64` userspace inside
  `/var/lib/machines/debian-s10` (`libglvnd` `1.5` + Mesa `25.0.7-2+deb13u1`
  `panfrost_dri.so`) initializes `Mali-G76 (Panfrost)` headless via
  `EGL_PLATFORM=surfaceless` on `18500000.gpu` (`/dev/dri/renderD128`), selects an
  `RGBA8888` `pbuffer(64x64)` config, compiles and links a GLES2 shader program,
  clears (`26,51,76,255`), draws a centered quad (`0,255,0,255`), and reads back
  pixels in `7.947` ms.
- **Unverified until a real Debian boot:** running `debian-s10-gpu-probe`
  inside a booted Debian userspace (outside the Nura-hosted `unshare -m` chroot)
  and live Wayland/DRM KMS scanout on `DSI-1` (`exynos9820-decon`,
  `1440x3040@60`) with `keel`/`deck`/`rudder` after `#13` physical finger-tap
  completion.

## 16. Debian boot health gate as long safety net (#29, Refs #13, #11)

> [!IMPORTANT]
> **Additive chroot staging only (no reboot, no `/boot` writes):** This
> Debian-side boot health gate does not modify `debian-s10-finger-verify`,
> `debian-s10-complete-after-tap`, `debian-s10-rearm-nura`,
> `debian-s10-make-default`, `debian-s10-rollback-nura`, `omnipha-ui-session`,
> or any boot file. `/boot/ubootefi.var` remains armed
> (`7aeb485e79de437098365ab235a9b722`, `1336` B, `LoaderEntryOneShot=debian-s10.conf`),
> and `#13` remains open pending a physical human finger tap.

### Design & policy

- **Goal:** Provide a long-term Debian-side safety net when `debian-s10.conf` is
  the effective default loader entry (`LoaderEntryDefault=debian-s10.conf`).
  - **Healthy boot:** Within the bounded check window (`DEFAULT_WINDOW_SEC=120`,
    polling every `DEFAULT_POLL_INTERVAL_SEC=5`), once all three criteria pass,
    the gate resets `consecutive_unhealthy=0`, records `STATUS=healthy`, and
    **does nothing** (no boot count limit, no reset of `LoaderEntryDefault`, no
    `/boot` write, no reboot).
  - **Repeated unhealthy boots as default entry:** Only if a boot with
    `effective_default=debian-s10.conf` fails to satisfy all criteria within the
    bounded window does `consecutive_unhealthy` increment (`+1`, persisted
    atomically with `fsync` to `/var/lib/debian-s10-boot-health-gate/state.json`).
    Once `consecutive_unhealthy` reaches the generous threshold
    (`DEFAULT_THRESHOLD=5` consecutive unhealthy boots), the gate invokes
    `/usr/local/sbin/debian-s10-rollback-nura` (restoring Nura default via
    `/boot/ubootefi.var`), verifies `resulting_default=pmos-s10-prod-c08cce262.conf`,
    resets `consecutive_unhealthy=0`, and executes `systemctl reboot` once back
    into Nura.
- **Health criteria evaluated on Debian:**
  1. **Session process up (`keel` / `deck` / `rudder`):** `systemctl is-active greetd`
     is `active`, `phoc` (`-x`), `phosh` (`-x`), and `phosh-osk-stevia` (`-f`)
     have running PIDs for UID `1000`, and `/run/user/1000/wayland-0` is a socket.
  2. **DRM/DSI output present:** At least one `/sys/class/drm/card*-DSI-*`
     connector reports `status=connected`, `enabled=enabled`, and non-empty
     `modes`.
  3. **Systemd unit health:** `systemctl is-system-running` reports `running`
     and `systemctl --failed --no-pager --plain --no-legend` reports `0` failed
     units.
- **Scoping & non-interference guarantees:**
  - Installed **only** inside `/var/lib/machines/debian-s10` (absent on Nura:
    `Unit debian-s10-boot-health-gate.service could not be found.`).
  - Unit conditions: `ConditionPathExists=/usr/local/sbin/debian-s10-boot-health-gate`,
    `ConditionPathExists=/usr/local/sbin/debian-s10-rollback-nura`,
    `ConditionPathExists=/etc/os-release`, and
    `ConditionPathExists=!/var/lib/machines/debian-s10` (absent inside Debian,
    present on Nura host).
  - Runtime OS guard: refuses to act if `/etc/os-release` `ID != debian`
    (`action=noop_non_debian`).
  - Runtime default-entry guard: refuses to increment counters or trigger
    rollback if `effective_default != debian-s10.conf` (`action=noop_not_default`),
    so one-shot boots (including the `#13` finger-tap window) are never affected.
  - Per-boot idempotency: keys on `/proc/sys/kernel/random/boot_id` so re-runs
    within the same boot return `action=noop_already_checked_this_boot`.

### Committed & staged files (byte-identical via `cmp -s`)

| Artifact | Committed path | Staged Debian rootfs path | Size | Mode | MD5 |
| --- | --- | --- | ---: | --- | --- |
| Health gate script | [debian-s10-boot-health-gate](../../../tools/s10-debian/boot-verify/debian-s10-boot-health-gate) | `/usr/local/sbin/debian-s10-boot-health-gate` | `28631` B | `0755` (`root:root`) | `ecf3c475fc91822c210b5d975a79cdf3` |
| Systemd service | [debian-s10-boot-health-gate.service](../../../tools/s10-debian/boot-verify/debian-s10-boot-health-gate.service) | `/etc/systemd/system/debian-s10-boot-health-gate.service` | `590` B | `0644` (`root:root`) | `0a9c25488398f4d881b922f2c21cd0d5` |

- Enabled inside Debian chroot (`chroot /var/lib/machines/debian-s10 systemctl enable debian-s10-boot-health-gate.service`): symlink `/etc/systemd/system/graphical.target.wants/debian-s10-boot-health-gate.service -> /etc/systemd/system/debian-s10-boot-health-gate.service` (`enabled`).
- `python3 -m py_compile /usr/local/sbin/debian-s10-boot-health-gate` (`py_compile=OK`) and `systemd-analyze verify /etc/systemd/system/debian-s10-boot-health-gate.service` (exit `0`) passed in `unshare -m` chroot.
- Live gate state/log directories `/var/lib/debian-s10-boot-health-gate` and `/var/log/debian-s10-boot-health-gate` remain empty (`0755 root:root`).

### Measured chroot fixture & guard output (no reboot, no `/boot` writes)

```text
=== HOST GUARD CHECK (Nura host) ===
rc=0 stdout=SUMMARY: os_id=nura action=noop_non_debian consecutive_unhealthy=0/5

=== CHROOT FIXTURE SUITE ===
--- 1. Not-default guard (armed one-shot copy) ---
SUMMARY: os_id=debian boot_id=boot-notdef effective_default=pmos-s10-prod-c08cce262.conf action=noop_not_default consecutive_unhealthy=0/5
--- 2. Stage Debian default on fixture var via make-default ---
before_md5:       3d85559fa46e64a5a2c44edee7cbbab5 (1232 bytes)
after_md5:        c9e9d904eae5f593dbe5621390ccee12 (1336 bytes)
resulting_default:debian-s10.conf
fixture_var_md5_before=c9e9d904eae5f593dbe5621390ccee12
--- 3. Healthy case (2 boots + repeat same-boot idempotency) ---
SUMMARY: os_id=debian boot_id=healthy-1 effective_default=debian-s10.conf result=healthy action=healthy_noop consecutive_unhealthy=0/5 polls=1 elapsed_sec=0.022
SUMMARY: os_id=debian boot_id=healthy-2 effective_default=debian-s10.conf result=healthy action=healthy_noop consecutive_unhealthy=0/5 polls=1 elapsed_sec=0.019
SUMMARY: os_id=debian boot_id=healthy-2 effective_default=debian-s10.conf action=noop_already_checked_this_boot last_result=healthy consecutive_unhealthy=0/5
fixture_var_md5_after_healthy=c9e9d904eae5f593dbe5621390ccee12
--- 4. Unhealthy case (1..4 increments, then healthy reset to 0) ---
SUMMARY: os_id=debian boot_id=unhealthy-1 effective_default=debian-s10.conf result=unhealthy action=recorded_unhealthy_below_threshold consecutive_unhealthy=1/5 reason=session_not_up,drm_dsi_not_active,systemd_unhealthy polls=1 elapsed_sec=0.021
SUMMARY: os_id=debian boot_id=unhealthy-2 effective_default=debian-s10.conf result=unhealthy action=recorded_unhealthy_below_threshold consecutive_unhealthy=2/5 reason=session_not_up,drm_dsi_not_active,systemd_unhealthy polls=1 elapsed_sec=0.016
SUMMARY: os_id=debian boot_id=unhealthy-3 effective_default=debian-s10.conf result=unhealthy action=recorded_unhealthy_below_threshold consecutive_unhealthy=3/5 reason=session_not_up,drm_dsi_not_active,systemd_unhealthy polls=1 elapsed_sec=0.019
SUMMARY: os_id=debian boot_id=unhealthy-4 effective_default=debian-s10.conf result=unhealthy action=recorded_unhealthy_below_threshold consecutive_unhealthy=4/5 reason=session_not_up,drm_dsi_not_active,systemd_unhealthy polls=1 elapsed_sec=0.017
SUMMARY: os_id=debian boot_id=healthy-recover effective_default=debian-s10.conf result=healthy action=healthy_noop consecutive_unhealthy=0/5 polls=1 elapsed_sec=0.021
--- 5. Threshold reached: 5 consecutive unhealthy boots + --dry-run ---
SUMMARY: os_id=debian boot_id=fail-seq-1 effective_default=debian-s10.conf result=unhealthy action=recorded_unhealthy_below_threshold consecutive_unhealthy=1/5 reason=session_not_up,drm_dsi_not_active,systemd_unhealthy polls=1 elapsed_sec=0.017
SUMMARY: os_id=debian boot_id=fail-seq-2 effective_default=debian-s10.conf result=unhealthy action=recorded_unhealthy_below_threshold consecutive_unhealthy=2/5 reason=session_not_up,drm_dsi_not_active,systemd_unhealthy polls=1 elapsed_sec=0.019
SUMMARY: os_id=debian boot_id=fail-seq-3 effective_default=debian-s10.conf result=unhealthy action=recorded_unhealthy_below_threshold consecutive_unhealthy=3/5 reason=session_not_up,drm_dsi_not_active,systemd_unhealthy polls=1 elapsed_sec=0.022
SUMMARY: os_id=debian boot_id=fail-seq-4 effective_default=debian-s10.conf result=unhealthy action=recorded_unhealthy_below_threshold consecutive_unhealthy=4/5 reason=session_not_up,drm_dsi_not_active,systemd_unhealthy polls=1 elapsed_sec=0.022
[DRY-RUN] would invoke: /usr/local/sbin/debian-s10-rollback-nura --var /tmp/gate-fix-26595/boot/ubootefi.var --loader-conf /tmp/gate-fix-26595/boot/loader/loader.conf --entries-dir /tmp/gate-fix-26595/boot/loader/entries
[DRY-RUN] would execute: systemctl reboot
SUMMARY: os_id=debian boot_id=fail-seq-5-dryrun effective_default=debian-s10.conf result=unhealthy action=dry_run_would_rollback consecutive_unhealthy=5/5 reason=session_not_up,drm_dsi_not_active,systemd_unhealthy
fixture_var_md5_after_dryrun=c9e9d904eae5f593dbe5621390ccee12
--- 6. Threshold reached: end-to-end rollback on temp fixture var (--no-reboot) ---
before_md5:       c9e9d904eae5f593dbe5621390ccee12 (1336 bytes)
after_md5:        3d85559fa46e64a5a2c44edee7cbbab5 (1232 bytes)
matches_backup:   True
before_default:   debian-s10.conf
resulting_default:pmos-s10-prod-c08cce262.conf
[NO-REBOOT] rollback complete (resulting_default=pmos-s10-prod-c08cce262.conf); skipping systemctl reboot
SUMMARY: os_id=debian boot_id=fail-seq-5-exec before_default=debian-s10.conf resulting_default=pmos-s10-prod-c08cce262.conf action=rollback_to_nura_no_reboot triggered_at=6/5 reason=session_not_up,drm_dsi_not_active,systemd_unhealthy
--- 7. Safety guard: --no-reboot refuses live /boot/ubootefi.var ---
ERROR: --no-reboot without --dry-run refuses live /boot/ubootefi.var
live_var_guard_rc=2
```

Individual single-criterion failure checks in `unshare -m` chroot:

```text
SUMMARY: os_id=debian boot_id=crit-drm effective_default=debian-s10.conf result=unhealthy action=recorded_unhealthy_below_threshold consecutive_unhealthy=1/5 reason=drm_dsi_not_active polls=1 elapsed_sec=0.017
SUMMARY: os_id=debian boot_id=crit-sess effective_default=debian-s10.conf result=unhealthy action=recorded_unhealthy_below_threshold consecutive_unhealthy=2/5 reason=session_not_up polls=1 elapsed_sec=0.023
SUMMARY: os_id=debian boot_id=crit-sys effective_default=debian-s10.conf result=unhealthy action=recorded_unhealthy_below_threshold consecutive_unhealthy=3/5 reason=systemd_unhealthy polls=1 elapsed_sec=0.018
```

### What this proves & what remains unverified until a real Debian default boot

- **Proved in chroot & on Nura host:**
  - Nura host isolation (`action=noop_non_debian`; unit absent on Nura systemd).
  - Default-entry scope guard (`action=noop_not_default` against armed one-shot `ubootefi.var` `7aeb485e79de437098365ab235a9b722`).
  - Healthy case (`action=healthy_noop`, `consecutive_unhealthy=0/5`, no `/boot` write, same-boot idempotency).
  - Unhealthy counter progression (`1/5 -> 4/5`, reset to `0/5` on healthy recovery), individual failure detection for each of the three criteria (`drm_dsi_not_active`, `session_not_up`, `systemd_unhealthy`), `--dry-run` rollback command emission at `5/5`, and end-to-end `debian-s10-rollback-nura` invocation on a temporary `ubootefi.var` copy restoring `pmos-s10-prod-c08cce262.conf` (`3d85559fa46e64a5a2c44edee7cbbab5`).
- **Unverified until a real Debian default boot:**
  - Live systemd service execution after `graphical.target` on booted Debian hardware (including real `greetd`/`phoc`/`phosh`/`phosh-osk-stevia`, `/sys/class/drm/card1-DSI-1/enabled`, and `systemctl is-system-running` timing inside the `120` s window).
  - Live threshold-triggered `debian-s10-rollback-nura` + `systemctl reboot` cycle back into Nura on hardware (and note: early kernel/initramfs/PID-1 hangs before `graphical.target` remain covered by hardware `S3C2410 Watchdog` `RuntimeWatchdogSec=60s`, not this userspace unit).

## 17. Completion pipeline GLES2/Panfrost probe evidence (#31, Refs #13, #27)

> [!IMPORTANT]
> **Measured-only status (no reboot, no `/boot` writes):**
> - **Additive pipeline extension only:** `/var/lib/machines/debian-s10/usr/local/sbin/debian-s10-complete-after-tap`
>   was extended inside `collect_kiosk_evidence()` without altering `WAIT -> ARMED -> DEFAULT -> DEBBOOT -> ROLLBACK -> RESTORE -> COMPLETE`
>   transitions, guard conditions, `restore_nura_and_fail()` paths, `STABILITY_MIN_SEC=600`,
>   `debian-s10-finger-verify`, `debian-s10-boot-health-gate`, `debian-s10-gpu-probe` (`73336` B, `0755`, MD5 `a8bdfd82372fb98c36951f040c0a7885`),
>   or `safemode.conf`.
> - **`/boot/ubootefi.var` remains armed** (`7aeb485e79de437098365ab235a9b722`, `1336` B,
>   `LoaderEntryOneShot=debian-s10.conf`), `/var/lib/machines/debian-s10/var/log/debian-s10-complete/STAGE`
>   remains `WAIT` (no `STATUS`), and `#13` remains open pending a physical human finger tap.

### Probe wiring & expected evidence

- **Updated pipeline script (byte-identical via `cmp -s`):**
  [debian-s10-complete-after-tap](../../../tools/s10-debian/completion-pipeline/debian-s10-complete-after-tap)
  (`<- /var/lib/machines/debian-s10/usr/local/sbin/debian-s10-complete-after-tap`,
  `32952` B, `0755`, MD5 `62e93b847df2e5e22a97a2c31aacd430`).
- **Execution point:** `measure_debian_stability()` (`STAGE 4: DEBBOOT` and
  `STAGE 6: RESTORE`) passes the stage label to `collect_kiosk_evidence()`,
  which calls `collect_gpu_probe_evidence()` once per stability measurement.
- **Invocation & failure tolerance:**
  - Invokes `/usr/local/bin/debian-s10-gpu-probe` with `EGL_PLATFORM=surfaceless`
    (bounded with `timeout 15` when available).
  - Always returns `0` (`|| true`); missing binary, `EGL`/`GLES2` failure,
    non-zero exit, or timeout **never** fails `measure_debian_stability()`,
    **never** alters stage transitions, and **never** touches rollback paths.
- **Expected evidence artifacts in `$STATE_DIR` (`/var/log/debian-s10-complete` on live Debian):**
  - **Per-stage probe capture files:** `gpu-probe-debboot.txt` (`STAGE 4: DEBBOOT`)
    and `gpu-probe-restore.txt` (`STAGE 6: RESTORE`), written atomically (`0644`),
    containing `STAGE`, `TIMESTAMP`, `BINARY`, `EGL_PLATFORM=surfaceless`,
    `EXIT_CODE`, `SUMMARY`, `--- STDOUT ---` (full probe output), and
    `--- STDERR ---` when stderr is non-empty.
  - **One-line `report.txt` summary per stability measurement:**
    - **PASS (expected on live Debian with Panfrost DRI):**
      `gpu_probe=PASS stage=<debboot|restore> rc=0 renderer="Mali-G76 (Panfrost)" surface=pbuffer frame_ms=<ms> file=<state-dir>/gpu-probe-<stage>.txt`
    - **FAIL (e.g. non-Panfrost renderer or EGL/GLES failure):**
      `gpu_probe=FAIL stage=<debboot|restore> rc=<rc> <reason/detail> file=<state-dir>/gpu-probe-<stage>.txt`
    - **UNAVAILABLE (e.g. binary absent on Nura host):**
      `gpu_probe=UNAVAILABLE stage=<debboot|restore> reason=binary_missing path=/usr/local/bin/debian-s10-gpu-probe file=<state-dir>/gpu-probe-<stage>.txt`

### Verification evidence (no reboot, temp copies & isolated chroot only)

- **Syntax & `py_compile` baseline (Nura host and `chroot /var/lib/machines/debian-s10`):**
  - `bash -n` and `sh -n` on `/var/lib/machines/debian-s10/usr/local/sbin/debian-s10-complete-after-tap`:
    passed on Nura and inside Debian chroot.
  - `py_compile` on `debian_s10_ubootefi.py`, `debian-s10-make-default`, and
    `debian-s10-rollback-nura`: passed on Nura and inside Debian chroot.
- **Nura host `--dry-run` (temp copy of `/boot/ubootefi.var.orig`, `3d85559fa46e64a5a2c44edee7cbbab5`):**
  - **No-evidence guard (`--sim-finger-ok 0`):** stopped at `STAGE=WAIT`, wrote no
    `STATUS` file, left temp `ubootefi.var` at `3d85559fa46e64a5a2c44edee7cbbab5`,
    and a repeat run recorded `STAGE_RECORDED=WAIT` once.
  - **Full walk (`WAIT -> ARMED -> DEFAULT -> DEBBOOT -> ROLLBACK -> RESTORE -> COMPLETE`):**
    completed with `STATUS=complete` (`EFFECTIVE_DEFAULT=debian-s10.conf`,
    `UBOOTEFI_MD5=c9e9d904eae5f593dbe5621390ccee12`). Both `STAGE 4` and
    `STAGE 6` logged `gpu_probe=UNAVAILABLE stage=<debboot|restore> reason=binary_missing path=/usr/local/bin/debian-s10-gpu-probe`
    in `report.txt`, wrote `gpu-probe-debboot.txt` and `gpu-probe-restore.txt`
    (`EXIT_CODE=unavailable`), and recorded `stability_result=PASS` (failure
    tolerance on Nura proven). Mid-flight (`4827 -> 4827` B) and post-`COMPLETE`
    (`8402 -> 8402` B, `STATUS` MD5 `f501af839bc87825f0fdc85bc6f9f989` unchanged)
    repeat runs were idempotent.
- **Chroot `--dry-run` with real Panfrost GPU (`unshare -m` with `/dev`, `/sys`, `/proc`, and temp `/boot` copy):**
  - Full walk `WAIT -> ARMED -> DEFAULT -> DEBBOOT -> ROLLBACK -> RESTORE -> COMPLETE`
    executed `/usr/local/bin/debian-s10-gpu-probe` (`73336` B, `0755`) with
    `EGL_PLATFORM=surfaceless` at both stages:
    - `gpu_probe=PASS stage=debboot rc=0 renderer="Mali-G76 (Panfrost)" surface=pbuffer frame_ms=8.160 file=/mnt/complete/gpu-probe-debboot.txt`
    - `gpu_probe=PASS stage=restore rc=0 renderer="Mali-G76 (Panfrost)" surface=pbuffer frame_ms=7.587 file=/mnt/complete/gpu-probe-restore.txt`
    - `gpu-probe-debboot.txt` and `gpu-probe-restore.txt` recorded `EXIT_CODE=0`,
      `GL_RENDERER=Mali-G76 (Panfrost)`, `READBACK_CORNER_RGBA=26,51,76,255`,
      `READBACK_CENTER_RGBA=0,255,0,255`, and `STATUS=PASS renderer="Mali-G76 (Panfrost)" surface=pbuffer`;
      `STATUS=complete`.
- **Chroot no-DRI failure-tolerance check (`unshare -m` without `/dev/dri`):**
  - Real `debian-s10-gpu-probe` fell back to `GL_RENDERER=llvmpipe (LLVM 19.1.7, 128 bits)`
    and exited `1` (`STATUS=FAIL reason=unexpected_non_panfrost_renderer`),
    logged `gpu_probe=FAIL stage=debboot rc=1 reason=unexpected_non_panfrost_renderer frame_ms=157.006`
    and `gpu_probe=FAIL stage=restore rc=1 reason=unexpected_non_panfrost_renderer frame_ms=11.483`,
    kept `stability_result=PASS`, and completed `STATUS=complete`.
- **Isolated `unshare -m` chroot test with stubbed binaries (`gsettings`, `timedatectl`, `grim`, `debian-s10-gpu-probe`, throwaway `/run/user/1000/{bus,wayland-0}`):**
  - Stubbed PASS run: logged `kiosk_evidence=ok`,
    `gpu_probe=PASS stage=debboot rc=0 renderer="Mali-G76 (Panfrost)" surface=pbuffer frame_ms=1.234`,
    `gpu_probe=PASS stage=restore rc=0 renderer="Mali-G76 (Panfrost)" surface=pbuffer frame_ms=1.234`,
    `stability_result=PASS`, and `STATUS=complete`.
  - Stubbed FAIL run (exit `1`, `STATUS=FAIL reason=eglInitialize_failed err=0x3001`,
    stderr `stub_egl_diag: eglInitialize failed`): recorded `EXIT_CODE=1`,
    both `--- STDOUT ---` and `--- STDERR ---` in `gpu-probe-debboot.txt`,
    logged `gpu_probe=FAIL ...` in `report.txt`, kept `stability_result=PASS`,
    and completed `STATUS=complete`.
- **Live `/boot/*` files BEFORE and AFTER all checks (byte-identical, mtimes unchanged):**
  - `/boot/ubootefi.var`: `7aeb485e79de437098365ab235a9b722` (`1336` B, `2026-12-09 02:44:38 +0000`)
  - `/boot/ubootefi.var.orig`: `3d85559fa46e64a5a2c44edee7cbbab5` (`1232` B, `2026-12-08 20:35:16 +0000`)
  - `/boot/loader/loader.conf`: `81d64989ce41b16d6b9bcf80d8256b7c` (`65` B, `2026-12-07 02:58:24 +0000`)
  - `/boot/loader/entries/debian-s10.conf`: `8b9766dd8d5faa832fec81784051efd2` (`555` B, `2026-12-08 21:30:34 +0000`)
  - `/boot/loader/entries/pmos-mb007.conf`: `5f16f791f4bd5ebae114b14592def533` (`571` B, `2026-12-07 08:53:08 +0000`)
  - `/boot/loader/entries/pmos-s10-prod-c08cce262.conf`: `2a916458013012642660872258d48794` (`533` B, `2026-12-07 02:58:24 +0000`)
  - `/boot/loader/entries/safemode.conf`: `51fb0408a791aa6c96e8a050e6105fbd` (`422` B, `2026-11-13 15:02:00 +0000`)

### What remains unverified until a live Debian boot

- Live execution of `debian-s10-complete.service` -> `collect_kiosk_evidence()`
  -> `/usr/local/bin/debian-s10-gpu-probe` (`EGL_PLATFORM=surfaceless`) on
  booted Debian hardware during `STAGE 4: DEBBOOT` and `STAGE 6: RESTORE`
  (including real `gpu-probe-debboot.txt` and `gpu-probe-restore.txt` capture
  after `#13` physical human finger-tap completion).

## 18. Touchscreen and SAR udev rules (Refs #13)

Both device udev rules are installed live in
`/var/lib/machines/debian-s10/etc/udev/rules.d/` (`0644`, `root:root`; active
since boots #2 and #3, with `0644` permissions fixed prior to boot #3 as noted in
Section 6) and are now committed as byte-identical (`cmp -s`) copies under
`devices/samsung-beyond2lte/udev/`:

- [90-beyond2lte-touchscreen.rules](../../../tools/s10-phosh/90-beyond2lte-touchscreen.rules)
  (`<- /var/lib/machines/debian-s10/etc/udev/rules.d/90-beyond2lte-touchscreen.rules`,
  `1795` B, `0644`, MD5 `8acff5f4661a40da0cab6db1da853950`): matches
  `SUBSYSTEM=="input"`, `KERNEL=="event[0-9]*"`, `ATTRS{name}=="s6sy761"`, and
  `ENV{ID_PATH}=="platform-104b0000.i2c"` when
  `/sys/firmware/devicetree/base/compatible` contains `samsung,beyond2lte`, and
  sets `ID_INPUT="1"`, `ID_INPUT_TOUCHSCREEN="1"`, `ID_INTEGRATION="internal"`,
  and `LIBINPUT_CALIBRATION_MATRIX="1 0 0 0 1 0"` (identity matrix matching the
  native portrait axes so wlroots/`phoc` does not double-rotate touch input).
- [81-beyond2lte-sx9330.rules](../../../tools/s10-phosh/81-beyond2lte-sx9330.rules)
  (`<- /var/lib/machines/debian-s10/etc/udev/rules.d/81-beyond2lte-sx9330.rules`,
  `969` B, `0644`, MD5 `444c40f525ea25e2787d804d27e99aa8`): matches
  `SUBSYSTEM=="iio"`, `ATTR{name}=="sx9330"`, and
  `ENV{OF_COMPATIBLE_0}=="semtech,sx9330"` on `samsung,beyond2lte`, and clears
  `IIO_SENSOR_PROXY_TYPE=""` (overriding `80-iio-sensor-proxy.rules`) because
  `sx9330` is a capacitive SAR/grip sensor on the antenna frame rather than a
  front-facing ear proximity sensor with `PROXIMITY_NEAR_LEVEL`.

**Measured runtime properties & verification status:**

- In boots #2 and #3 (`/var/log/debian-s10-boot-check-boot2/report.txt` and
  `/var/log/debian-s10-boot-check/report.txt`), `udevadm` reported on
  `/dev/input/event1` (`s6sy761`, `platform-104b0000.i2c`):
  `ID_INPUT=1`, `ID_INPUT_TOUCHSCREEN=1`, `ID_INTEGRATION=internal`, and
  `LIBINPUT_CALIBRATION_MATRIX=1 0 0 0 1 0` (alongside `WL_OUTPUT=DSI-1`).
- Physical human finger touch on the real display remains **UNVERIFIED** until a
  human taps during the armed `#13` window (`debian-s10-finger-check/STATUS`
  absent; `/boot/ubootefi.var` remains armed at
  `7aeb485e79de437098365ab235a9b722`, `1336` B).

## 19. Live Debian-default boot & physical touch confirmation (Refs #13)

Measured on the booted Debian `trixie` (`13.8`) default system on `2026-12-09`
(kernel `7.2.0-rc2-gc08cce262d6c`):

- **Default boot entry verified active:**
  - `/boot/ubootefi.var`: `1336` B, MD5 `c9e9d904eae5f593dbe5621390ccee12`,
    `LoaderEntryDefault='debian-s10.conf'`, `effective_default='debian-s10.conf'`.
  - `/boot/ubootefi.var.orig` (`3d85559fa46e64a5a2c44edee7cbbab5`),
    `/boot/loader/loader.conf` (`81d64989ce41b16d6b9bcf80d8256b7c`), and
    `/boot/loader/entries/safemode.conf` (`51fb0408a791aa6c96e8a050e6105fbd`,
    mtime `2026-11-13 15:02:00 +0000`) remain untouched; Nura
    (`pmos-s10-prod-c08cce262.conf`) remains selectable as fallback.
- **Physical human finger touch confirmed:** Gregor confirmed on `2026-12-09`
  (`07:48 UTC`) that Debian `trixie` with `phoc` (`keel`), `phosh` (`deck`), and
  `phosh-osk-stevia` (`rudder`) runs on the real display and finger touch
  works. `debian-s10-complete.timer` and `debian-s10-complete.service` were
  disabled after confirmation while `debian-s10-boot-health-gate.service`
  remains enabled (`STATUS=healthy`, `consecutive_unhealthy=0/5`).
- **System stability & logs (live boot):**
  - `systemctl is-system-running`: `running`, `0` failed systemd units.
  - `journalctl -b -p err --no-pager`: `-- No entries --`.
  - `timedatectl`: `System clock synchronized: yes`, `NTP service: active`.
- **GPU (`Panfrost` vs `simpledrm`):**
  - `simpledrm` (`simple-framebuffer ca000000.framebuffer`) bound only early
    boot `fb0` (`0.191454` s) and handed off cleanly to `exynos9820-decon`
    (`card1`, `exynosdrmfb`, `0.298172` s).
  - `/dev/dri/card0` + `renderD128` (`panfrost`, `18500000.gpu`, `simple_ondemand`
    `156..702 MHz`) and `/dev/dri/card1` (`exynos9820-decon`, `DSI-1`
    `1440x3040@60Hz`, scale `3.0`) are active.
  - Compositor (`phoc` `0.59.0`) uses `Mali-G76 (Panfrost)`
    (`OpenGL ES 3.1 Mesa 25.0.7-2+deb13u1`), and
    `EGL_PLATFORM=surfaceless /usr/local/bin/debian-s10-gpu-probe` passed
    (`STATUS=PASS renderer="Mali-G76 (Panfrost)" surface=pbuffer`,
    `FRAME_TIME_MS=17.382`).
- **Network, SSH, battery & backlight:**
  - `wlp1s0` Wi-Fi connected (`NetworkManager`), `ssh.service` active on `:22`
    (`PubkeyAuthentication yes`, `PasswordAuthentication no`,
    `PermitRootLogin no`).
  - `upower`: `max170xx_battery` (`97%`, `4.336 V`, `29.5 C`, `586` cycles),
    `max77705-usbc` (`9 V` online), `max77705-charger` (online).
  - Backlight `/sys/class/backlight/s10-panel/` (`0..255`, current `128`):
    `org.gnome.Shell.Brightness` reports `HasBrightnessControl=true` and
    `systemd-logind` `SetBrightness` succeeds on the active Wayland session.
- **Screenshot:** [bare-metal-debian-default.png](bare-metal-debian-default.png)
  captured via `grim` on live `DSI-1`.

## 20. Remaining out-of-scope gaps

Not implemented or verified in this issue:

- Audio
- Camera
- Modem / cellular
- Sensors
- Suspend / resume
