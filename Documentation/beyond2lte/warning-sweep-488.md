# `beyond2lte`: Per-Boot Warning Sweep (Issue #488)

Removal of four groups of spurious per-boot warnings on Galaxy S10+
(`beyond2lte`, unit `mb007`) for
[omnipha/linux-samsung-s10-exynos9820#488](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/488).

Every statement below is either **measured** (directly observed on `mb007`) or
**in-tree** (verified in repository source).

---

## 1. Baseline (`measured`)

On baseline `7.3.8-gf5f4122be0a6` (`boot_id=aa4e604a-f6f3-4b18-90e2-da00500a2272`,
booted `2026-12-16 05:02:37Z`, default `debian-s10.conf`), a clean boot
emitted four spurious warning groups:

1. **WirePlumber vs `bluetoothd` race (1 line/boot):**
   - `user@1000` started `wireplumber.service` at `05:02:37.534Z`, while
     `beyond2lte-bt-setup.service` finished at `05:02:38.022Z` and
     `bluetooth.service` started at `05:02:38.033Z` (registered `org.bluez`
     at `05:02:38.148Z`), causing
     `wireplumber[6303]: spa.bluez5: BlueZ system service is not available` at
     `05:02:38.104Z`.
2. **GeoClue modem sources (1 line/boot):**
   - `tools/s10-debian/systemd/90-beyond2lte-geoclue-nmea.conf` disabled
     `[modem-gps]`, `[wifi]`, and `[static-source]` but left `[3g]` and
     `[cdma]` enabled, so `geoclue` still created its modem source and logged
     `Failed to set GPS refresh rate: GDBus.Error:org.freedesktop.ModemManager1.Error.Core.Unsupported: Unsupported: Cannot set GPS refresh rate: GPS not supported`.
3. **Bubblewrap legacy sysctl (1 line/boot):**
   - `/usr/lib/sysctl.d/50-bubblewrap.conf` (package `bubblewrap`) attempts to
     write `kernel.unprivileged_userns_clone=1`, which does not exist in
     mainline Linux `7.3` (only `kernel.unprivileged_userns_apparmor_policy` is
     present; unprivileged user namespaces work unconditionally with
     `sudo -u debian unshare -Ur true` returning `0`), causing
     `systemd-sysctl[3720]: Couldn't write '1' to 'kernel/unprivileged_userns_clone', ignoring: No such file or directory`.
4. **`exynos9820-g3d-pd` success telemetry at `dev_warn` (3 lines/boot):**
   - [`drivers/soc/samsung/exynos9820-g3d.c`](../../drivers/soc/samsung/exynos9820-g3d.c)
     called `dev_warn()` unconditionally inside
     `exynos9820_g3d_pmu_log_telemetry()`, logging normal `ret=0` transitions
     (`pmu_off entry-ok`, `pmu_on first-wake`, `pmu_off post-wake-entry-ok`) at
     `warning` level.

---

## 2. Implementation (`in-tree`)

1. **WirePlumber BlueZ wait ([`tools/s10-debian/systemd/10-beyond2lte-wireplumber-dbus.conf`](../../tools/s10-debian/systemd/10-beyond2lte-wireplumber-dbus.conf)):**
   - Kept the existing `[Unit]` D-Bus/PipeWire teardown ordering and added a
     bounded `ExecStartPre` check (`10 s` max) when `bluetooth.service` is
     enabled and not failed, waiting until `org.bluez` has a system bus owner
     (and exiting cleanly after `0.5 s` if `beyond2lte-bt-setup.service` is
     already active while `bluetooth.service` stays `inactive`).
   - Installed to `/etc/systemd/user/wireplumber.service.d/10-beyond2lte-session.conf`.
2. **GeoClue drop-in ([`tools/s10-debian/systemd/90-beyond2lte-geoclue-nmea.conf`](../../tools/s10-debian/systemd/90-beyond2lte-geoclue-nmea.conf)):**
   - Added `[3g]\nenable=false` and `[cdma]\nenable=false` while preserving
     `[network-nmea]\nenable=true\nnmea-socket=/run/gps-share.sock`.
   - Installed to `/etc/geoclue/conf.d/90-beyond2lte-geoclue-nmea.conf`.
3. **Sysctl override ([`tools/s10-debian/systemd/50-bubblewrap.conf`](../../tools/s10-debian/systemd/50-bubblewrap.conf)):**
   - Added a comment-only override file installed at
     `/etc/sysctl.d/50-bubblewrap.conf` so `systemd-sysctl` masks
     `/usr/lib/sysctl.d/50-bubblewrap.conf` across `bubblewrap` package
     upgrades.
4. **G3D PMU success telemetry level ([`drivers/soc/samsung/exynos9820-g3d.c`](../../drivers/soc/samsung/exynos9820-g3d.c)):**
   - Parameterized `exynos9820_g3d_pmu_log_telemetry()` with `bool warn` via
     `dev_printk(warn ? KERN_WARNING : KERN_INFO, ...)`: success snapshots
     (`entry-ok`, `post-wake-entry-ok`, `first-wake`) now log the exact same
     telemetry text at `KERN_INFO`, while `err_telemetry` failure dumps
     (`post-wake-entry`, `fail-emb`, `fail-outer`) remain `KERN_WARNING`.
5. **Offline validation ([`tools/s10-debian/systemd/test-systemd-configs.py`](../../tools/s10-debian/systemd/test-systemd-configs.py)):**
   - `make -C tools/s10-debian/systemd test` (`3/3` OK).

---

## 3. Verification on `mb007` (`measured`)

### 3.1 Live userspace pre-reboot checks (`7.3.8-gf5f4122be0a6`)

- `make -C tools/s10-debian/systemd test`: `3/3` OK.
- `sudo /usr/lib/systemd/systemd-sysctl --cat-config` shows
  `/etc/sysctl.d/50-bubblewrap.conf` masking `/usr/lib/sysctl.d/50-bubblewrap.conf`;
  `sudo /usr/lib/systemd/systemd-sysctl` exits `0` with no warnings;
  `sudo -u debian unshare -Ur true` exits `0`.
- `sudo systemctl restart geoclue.service`: `0` `Failed to set GPS refresh rate`
  warnings; `Geoclue.Simple.new(..., ACCURACY_EXACT)` connects cleanly to
  `s10-gnss-geoclue.service` (`/run/gps-share.sock` active,
  `Client connected (active=1)` -> `GNSS session started for GeoClue clients` ->
  `Client disconnected (active=0)`).
- `systemd-analyze --user verify wireplumber.service` clean;
  `systemctl --user restart wireplumber.service` starts cleanly with `0`
  `BlueZ system service is not available` warnings, `bluez_midi.server`
  (`api.bluez5.role: server`, `device.api: bluez5`) present in `pw-dump`.
- `EGL_PLATFORM=surfaceless /usr/local/bin/debian-s10-gpu-probe` (`11.055 ms`)
  and `WAYLAND_DISPLAY=wayland-0 /usr/local/bin/debian-s10-gpu-probe`
  (`8.574 ms`) both report `STATUS=PASS renderer="Mali-G76 (Panfrost)"`.

### 3.2 One-shot boot verification (`debian-s10-test.conf`, `7.3.8-g8a47a7cc39f2`)

- `boot_id=9522d1f2-902e-43a1-97ce-63330a48846b` (booted `2026-12-16 08:13:14Z`,
  kernel `7.3.8-g8a47a7cc39f2`, one-shot entry `debian-s10-test.conf`,
  `LoaderEntryOneShot` consumed cleanly and `LoaderEntryDefault=debian-s10.conf`
  preserved):
  - `journalctl -b -2 -p warning | grep -c -E "BlueZ system service is not available|Failed to set GPS refresh rate|unprivileged_userns_clone|G3D pmu_(on|off)"`
    == `0` (down from `6` lines/boot at baseline).
  - `journalctl -b -2 -k -g "G3D pmu_" -o json` shows all `3` transitions
    (`pmu_off entry-ok` `683us`, `pmu_on first-wake` `0us`,
    `pmu_off post-wake-entry-ok` `300us`) at `PRIORITY=6` (`info`) and `0` at
    `warn..emerg`.
  - WirePlumber (`bluez_midi.server`, `api.bluez5.role: server`, `19` A2DP
    `MediaEndpoint`s registered on `bluetoothd`), GeoClue (`geoclue` +
    `s10-gnss-geoclue` + `/run/gps-share.sock`, live `Geoclue.Simple.new()`
    trigger), `debian-s10-gpu-probe` (`wayland-0` `12.166 ms`, default
    `11.864 ms`, `STATUS=PASS renderer="Mali-G76 (Panfrost)"`),
    `systemd-analyze` `31.689s`, `systemctl is-system-running == running`, `0`
    failed units, `journalctl -b -2 -p err..emerg --until "08:45:00"` empty,
    `s10-bt-health` `healthy`, `mmcli -L` `SM-G975F`, `bbd_control`
    `esw_ready=1`, and `@DEFAULT_AUDIO_SINK@` `Volume: 0.59 [MUTED]`.

### 3.3 Fresh default boot verification (`debian-s10.conf`, `7.3.8-g8a47a7cc39f2`)

- Promoted `7.3.8-g8a47a7cc39f2` to `/boot/loader/entries/debian-s10.conf`,
  removed `debian-s10-test.conf` and superseded `7.3.8-gf5f4122be0a6` files,
  and rebooted into the fresh default entry:
  - `boot_id=2b985dfe-b7ea-4236-987a-7ba59b80df79` (booted
    `2026-12-16 08:49:54Z`), `uname -r == 7.3.8-g8a47a7cc39f2`,
    `LoaderEntryDefault=debian-s10.conf`, `LoaderEntrySelected=debian-s10.conf`,
    `LoaderEntryOneShot` absent (`/boot/ubootefi.var` md5
    `c9e9d904eae5f593dbe5621390ccee12`), and exact `3` entries in
    `/boot/loader/entries/` (`debian-s10.conf`, `pmos-s10-prod-c08cce262.conf`,
    `safemode.conf` md5 `51fb0408a791aa6c96e8a050e6105fbd`).
  - `sudo journalctl -b -p warning | grep -c -E "BlueZ system service is not available|Failed to set GPS refresh rate|unprivileged_userns_clone|G3D pmu_(on|off)"`
    == `0` (down from `6` lines/boot at baseline: `1` WirePlumber BlueZ + `1`
    GeoClue refresh rate + `1` bubblewrap sysctl + `3` G3D PMU).
  - `sudo journalctl -k -b -g "G3D pmu_" -o json` shows `3` entries at
    `PRIORITY=6` (`info`: `entry-ok` `275us`, `first-wake` `0us`,
    `post-wake-entry-ok` `287us`) and `0` at `warn..emerg`.
  - BlueZ & WirePlumber: `bluetoothd` `Powered: yes`, `s10-bt-health --json`
    `healthy` (`exit_code=0`), `19` A2DP `MediaEndpoint`s registered on
    `bluetoothd`, `pw-dump` (`XDG_RUNTIME_DIR=/run/user/1000`) shows
    `bluez_midi.server` (`api.bluez5.role: server`, `factory.name: api.bluez5.midi.node`),
    and `0` BlueZ warnings in `wireplumber`.
  - GeoClue & GNSS: `geoclue`, `s10-gnss-geoclue`, `s10-sensorhub`, and
    `s10-gnss-gpsd` all `active`, `/run/gps-share.sock` present, `bbd_control`
    `esw_ready=1`, and live `Geoclue.Simple.new("sm.puri.Phosh", EXACT)`
    returned `/org/freedesktop/GeoClue2/Client/3` (`active=True`,
    `Client connected -> GNSS session started -> Client disconnected -> Stopped GNSS session`,
    `0` GeoClue warnings or errors).
  - GPU & display: `EGL_PLATFORM=gbm /usr/local/bin/debian-s10-gpu-probe`
    (`11.534 ms`), `WAYLAND_DISPLAY=wayland-0` (`8.903 ms`), and default
    (`10.211 ms`) all report `STATUS=PASS renderer="Mali-G76 (Panfrost)"`;
    `card1-DSI-1` `connected` (`1440x3040 px, 60.000000 Hz`).
  - System health: `systemd-analyze` `33.141s`, `systemctl is-system-running == running`,
    `0` failed units (`system`, `user@1000`, `user@10000`),
    `debian-s10-boot-health-gate --dry-run --no-reboot` reports
    `last_result=healthy` (`consecutive_unhealthy=0/5`),
    `dmesg -l err,crit,alert,emerg` empty, `journalctl -b -p err..emerg --until "09:15:00"`
    empty, `/sys/fs/pstore/` empty, `mmcli -L` `SM-G975F`, and
    `@DEFAULT_AUDIO_SINK@` `Volume: 0.59 [MUTED]`.
