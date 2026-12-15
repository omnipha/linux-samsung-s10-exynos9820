# Exynos 9820 Early Boot Hardware Watchdog (`fs_initcall` + `tmr_atboot`, Issue #229)

Fixes for unmonitored early-boot hangs (`simpledrm` / `fbcon` takeover at
`~0.15 s` through initramfs and `device_initcall` probes) on
[#229](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/229)
and userspace `RuntimeWatchdogSec=60s` handoff on
[#225](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/225)
(`beyond2lte`, unit `mb007`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause (`measured` + `in-tree`)

- Previously, `s3c2410wdt_driver` registered via `module_platform_driver()`
  (`device_initcall`), probing at `~0.386 s` — **after** `simpledrm`
  (`~0.15 s`) and `exynos9820-decon` (`~0.21 s`).
- `S3C2410_WATCHDOG_ATBOOT` was hardcoded to `0` (`tmr_atboot=0`), so
  `10050000.watchdog` stayed inactive throughout kernel init, initramfs
  unpacking, and early userspace until `systemd` opened `/dev/watchdog0`.
- `s3c2410wdt_probe()` also called `s3c2410wdt_start()` before
  `s3c2410wdt_enable(wdt, true)` (PMU reset-mask enable) and did not stop
  `WTCON` in `s3c2410wdt_wdt_disable_action()`.
- Why the original `2026-12-05` `~0.15 s` hang stopped printing right after
  `[drm] Initialized simpledrm 1.0.0 ...` (`in-tree` + `measured`):
  - In `drivers/gpu/drm/sysfb/simpledrm.c`, `drm_dev_register()` logs that line
    immediately before `drm_client_setup()` -> `drm_fb_helper_initial_config()`
    -> `register_framebuffer()` -> `fbcon_fb_registered()`
    (`drivers/video/fbdev/core/fbcon.c`), which holds `console_lock()` across
    `do_fbcon_takeover()` -> `do_take_over_console()` (`Console: switching to
    colour frame buffer device 90x95`) until `console_unlock()`, suppressing
    subsequent `tty0`/`ramoops` console output while the lock is held.
  - On `7.3.8`, `s10_decon_probe()` in
    `drivers/gpu/drm/tiny/exynos9820-decon.c` keeps `simpledrm` active until
    `drm_vblank_init()`, `drm_mode_config_reset()`, and DECON IRQs are ready
    and only calls `aperture_remove_conflicting_devices()` once nothing else
    can fail. The `exynos-clkout` `-22` and `supply vbus-boost not found`
    messages from the original `2026-12-05` photo do not appear on `7.3.8`.

---

## 2. Implementation Summary (`in-tree`)

- **`drivers/watchdog/s3c2410_wdt.c`**:
  - When built-in (`#ifndef MODULE`), registered `s3c2410wdt_driver` at
    `fs_initcall` (after `watchdog_init` at `subsys_initcall_sync` and before
    `rootfs_initcall` and `device_initcall` probes).
  - Enabled the PMU watchdog path (`s3c2410wdt_enable(wdt, true)`) before
    calling `s3c2410wdt_start()` when `tmr_atboot` is non-zero (clearing
    `WTCON` first when `!tmr_atboot`).
  - Stopped `WTCON` via `s3c2410wdt_stop()` in
    `s3c2410wdt_wdt_disable_action()`.
  - Controlled `S3C2410_WATCHDOG_ATBOOT` via `CONFIG_S3C2410_WATCHDOG_ATBOOT`.
- **`drivers/watchdog/Kconfig`**:
  - Added `CONFIG_S3C2410_WATCHDOG_ATBOOT` (depends on `S3C2410_WATCHDOG=y`).
- **`arch/arm64/configs/beyond2lte_defconfig`**:
  - Enabled `CONFIG_S3C2410_WATCHDOG_ATBOOT=y` (`timeout-sec = 20` in DT) and
    `CONFIG_WATCHDOG_OPEN_TIMEOUT=180` (bumped from `90` after `pmOS-rd` boot
    times reached `~80..89.3 s` before `systemd[1]` opened `/dev/watchdog0`,
    which left `< 1 s` margin and caused `7.2.0-rc2-g19b599268797` to hit the
    90 s open-timeout reset) so the kernel watchdog worker feeds the hardware
    watchdog for at most `180 s` until userspace opens `/dev/watchdog0`.

---

## 3. Verification on `mb007` (`7.2.0-rc2-g940ecd7b417f`) (`measured`)

Measured on `mb007` running `7.2.0-rc2-g940ecd7b417f` (branch
`issue-229-early-watchdog`, commit `940ecd7b4`):

1. **Open-timeout hardware reset when userspace does not open `/dev/watchdog0` (`boot -2`, `11:07:23..11:08:23 UTC`)**:
   - `s3c2410-wdt 10050000.watchdog` armed at `fs_initcall` before
     `Trying to unpack rootfs` and `simpledrm`.
   - Before `/etc/systemd/system.conf.d/90-watchdog.conf` existed,
     `CONFIG_WATCHDOG_OPEN_TIMEOUT=90` expired and `10050000.watchdog`
     performed a real SoC hardware reset (`console-ramoops-0` stopped cleanly
     at `[   82.178274]`, zero panic/oops).
2. **Early `fs_initcall` arming and `systemd[1]` handoff (`boot 0`, `11:19:02 UTC`)**:
   - `dmesg` boot sequence:
     - `[    0.100990] s3c2410-wdt 10050000.watchdog: starting watchdog timer`
     - `[    0.101231] s3c2410-wdt 10050000.watchdog: watchdog active, reset enabled, irq disabled`
     - `[    0.107706] Trying to unpack rootfs image as initramfs...`
     - `[    0.154598] [drm] Initialized simpledrm 1.0.0 for ca000000.framebuffer on minor 0`
     - `[    0.205573] exynos9820-decon 19030000.display-controller: [drm] flip completion at FRAME_DONE`
     - `[   10.277987] systemd[1]: Using hardware watchdog /dev/watchdog0: 'S3C2410 Watchdog', version 0.`
   - With `/etc/systemd/system.conf.d/90-watchdog.conf` (`RuntimeWatchdogSec=60s`):
     - `systemd[1]: Watchdog running with a hardware timeout of 1min.`
     - `systemctl show`: `WatchdogDevice=/dev/watchdog0`,
       `RuntimeWatchdogUSec=1min`, `RebootWatchdogUSec=10min`,
       `WatchdogLastPingTimestampMonotonic=102260628`.
     - `/sys/class/watchdog/watchdog0/`: `identity="S3C2410 Watchdog"`,
       `state=active`, `timeout=60`, `min_timeout=1`, `max_timeout=0`,
       `timeleft=52`, `bootstatus=0`.
     - Uptime passed `118.66 s` (well past `CONFIG_WATCHDOG_OPEN_TIMEOUT=90`)
       with zero reset and zero `Internal error` / `Oops` / `BUG:` /
       workqueue lockup in `dmesg`.
3. **Companion subsystems on `7.2.0-rc2-g940ecd7b417f`**:
   - CPU C2 idle active (`disable=0`) on all 8 CPUs (`cpu0..cpu7`).
   - All 12 thermal zones reporting (`29.5..59.0 °C`).
   - `wlan0` UP (IPv4 + IPv6).
   - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `67.8 fps`
     (`204` frames in `3.01 s`).

---

## 4. Linux `7.3.8` Verification & Boot-History Audit (`measured`)

Verified on `mb007` running `7.3.8-g91626bb030c0` (`boot_id=af1e9782-c989-4b92-804e-c8e1c7379aef`,
`debian-s10.conf` promoted default, `PR #469` + `PR #390` `cpuidle-psci` RCU idle fix):

1. **Early watchdog + `simpledrm` -> `fbcon` -> `exynos9820-decon` handover (`sudo dmesg`)**:
   - `[    0.078257] printk: legacy console [ramoops-1] enabled` (`pstore.kmsg_bytes=131072`, `ramoops.ecc=1`)
   - `[    0.137286] s3c2410-wdt 10050000.watchdog: starting watchdog timer` (`watchdog active, reset enabled, irq disabled` at `0.137486 s`, `57.26 ms` **before** `simpledrm`)
   - `[    0.146245] Trying to unpack rootfs image as initramfs...`
   - `[    0.194548] [drm] Initialized simpledrm 1.0.0 for ca000000.framebuffer on minor 0` -> `[    0.211156] Console: switching to colour frame buffer device 90x95` -> `[    0.223092] fb0: simpledrmdrmfb`
   - `[    0.223593] exynos9820-decon 19030000.display-controller` (`SysMMU DPU0`, `DONE=101 START=102`) -> `[    0.233623] Console: switching to colour dummy device 80x25` -> `[    0.237027] [drm] Initialized exynos 1.0.0 for 19030000.display-controller on minor 1` -> `[    0.262829] Console: switching to colour frame buffer device 90x95` -> `[    0.299057] exynos9820-decon 19030000.display-controller: [drm] fb0: exynosdrmfb`
   - `[    4.613886] [pmOS-rd]: Switching root`
   - `[    5.298319] systemd[1]: Using hardware watchdog 'S3C2410 Watchdog', version 0, device /dev/watchdog0` (`Watchdog running with a hardware timeout of 1min.` at `5.301099 s`, leaving `174.7 s` margin under `open_timeout=180`)
   - `systemd-analyze time`: `16.559s (firmware) + 5.421s (loader) + 4.780s (kernel) + 4.494s (userspace) = 31.256s` (`graphical.target` at `4.460s`).
   - `0` matches in `dmesg` for `exynos-clkout` `-22` or `vbus-boost`; `dmesg -l err,crit,alert,emerg` and `journalctl -b -p err..emerg` both empty.
2. **Sysfs & reboot-guard telemetry**:
   - `/sys/module/watchdog/parameters/open_timeout`: `180`.
   - `/sys/class/watchdog/watchdog0/`: `identity="S3C2410 Watchdog"`, `state=active`, `timeout=60`, `bootstatus=0`, `nowayout=0`.
   - `/var/lib/systemd/pstore/console-ramoops-0` confirms `s3c2410wdt_shutdown()` keeps `watchdog0` armed across `SYSTEM_RESTART` (`[ 6390.638893] watchdog: watchdog0: watchdog did not stop!`).
3. **Consecutive boot-history & pstore check (`2026-12-08`..`2026-12-15`)**:
   - `/var/log/debian-s10-boot-health-gate/history.log`: **`99/99` consecutive `result=healthy` boots** (`2026-12-09T07:38:10Z` through `2026-12-15T15:41:24Z`, `unhealthy_boots_total=0`, `rollback_count=0`).
   - All `107` journal boots (`-106..0` since `2026-12-08`) booted cleanly past `0.15 s` with `0` early `simpledrm`/`fbcon` hangs; all `6` archived `/var/lib/systemd/pstore/dmesg-ramoops-0..5` dumps are late-runtime (`t = 621..7097 s`) events unrelated to early boot.

---

## 5. What Was Not Measured (`not measured`)

- Watchdog `open_timeout=180` expiry reset on `7.3.8` (`systemd[1]` opens `/dev/watchdog0` at `5.3 s`; the expiry reset itself was measured on `7.2.0-rc2-g940ecd7b417f` with `open_timeout=90`).
- Behaviour on `beyond1lte` (`SM-G973F`, `mb013`) or hardware units other than `mb007`.
