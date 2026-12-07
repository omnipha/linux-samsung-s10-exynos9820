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
