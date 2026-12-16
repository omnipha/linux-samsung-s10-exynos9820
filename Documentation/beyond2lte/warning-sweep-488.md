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

### 3.2 One-shot and default boot verification

_Pending kernel build (`task-102`), one-shot boot, and clean default boot._
