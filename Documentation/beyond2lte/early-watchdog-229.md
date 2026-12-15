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
- **`tools/s10-debian/initramfs-watchdog/` & `tools/s10-camera/s10-pack-initramfs`**:
  - `hooks/00-s10-watchdog.sh`: locates the `S3C2410 Watchdog` sysfs entry
    (`/sys/class/watchdog/watchdog*/identity`, fallback `/dev/watchdog0`), arms
    BusyBox `watchdog -T 60 -t 10` (`60 s` timeout, `10 s` kick interval)
    during `init_2nd.sh`, writes its PID to `/run/s10-initramfs-watchdog.pid`,
    and logs to `/dev/kmsg`.
  - `hooks-cleanup/99-s10-watchdog.sh`: sends `SIGTERM` to the initramfs
    `watchdog` daemon right before `switch_root` so BusyBox `watchdog` closes
    `/dev/watchdog0` cleanly and `systemd[1]` opens `/dev/watchdog0` with
    `RuntimeWatchdogSec=60s` without a `KERN_CRIT` warning.
  - `tools/s10-camera/s10-pack-initramfs` automatically stages `hooks/` and
    `hooks-cleanup/` into every generated `initramfs-*-fw` image, and
    `make -C tools/s10-debian/initramfs-watchdog test` (`2/2` tests) covers
    arm/idempotency/clean release and missing-device handling.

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

## 5. 20-Boot Earlycon/Initramfs-Watchdog Soak & Clean Default Verification (`7.3.8-g91626bb030c0`, `measured`)

Verified across `20/20` consecutive one-shot test boots (`debian-s10-test.conf`
with `earlycon` + `initcall_debug` + `initramfs-7.3.8-g91626bb030c0-test-fw`)
on `2026-12-15 16:14..20:52 UTC`, followed by promoting the initramfs watchdog
hook into `/boot/initramfs-7.3.8-g91626bb030c0-fw` and verifying a clean
default boot (`debian-s10.conf`, no `OneShot`, no `earlycon`/`initcall_debug`):

### Clean default boot (`debian-s10.conf`, `2026-12-15 20:52 UTC`)

- `boot_id=41f92c9e-d65a-42b9-a513-6c426a881477`, `uname -r = 7.3.8-g91626bb030c0`,
  `LoaderEntryDefault = debian-s10.conf`, `LoaderEntrySelected = debian-s10.conf`,
  `LoaderEntryOneShot` absent, `earlycon` and `initcall_debug` absent from
  `/proc/cmdline`.
- Early sequence (`sudo dmesg`):
  - `[    0.078161] printk: legacy console [ramoops-1] enabled`
  - `[    0.137358] s3c2410-wdt 10050000.watchdog: starting watchdog timer` (`watchdog active, reset enabled, irq disabled` at `0.137558 s`)
  - `[    0.194852] [drm] Initialized simpledrm 1.0.0 for ca000000.framebuffer on minor 0` -> `[    0.211345] Console: switching to colour frame buffer device 90x95` -> `[    0.223539] fb0: simpledrmdrmfb`
  - `[    0.224029] exynos9820-decon 19030000.display-controller` -> `[    0.303609] fb0: exynosdrmfb`
  - `[    3.265417] [pmOS-rd]: S3C2410 watchdog armed from initramfs (/dev/watchdog0, timeout=60s, interval=10s, pid=3560)`
  - `[    4.885942] [pmOS-rd]: S3C2410 watchdog released before switch_root (pid=3560)` -> `[    4.895398] [pmOS-rd]: Switching root`
  - `[    5.619216] systemd[1]: Using hardware watchdog 'S3C2410 Watchdog', version 0, device /dev/watchdog0`
- System state: `kernel.watchdog = 1`, `/sys/class/watchdog/watchdog0/`: `state=active`, `timeout=60`, `bootstatus=0`, `nowayout=0`; `systemd-analyze`: `16.586s + 5.429s + 5.061s + 4.629s = 31.707s` (`graphical.target @4.620s`); `systemctl is-system-running = running`, `0` failed units (`system`, `debian@1000`, `user@10000`), `dmesg -l err,crit,alert,emerg` & `journalctl -b -p err..emerg` empty, `/sys/fs/pstore/` empty, `boot-health-gate` `healthy`, `DSI-1` `connected`, `120/120` consecutive `result=healthy` boots in `/var/log/debian-s10-boot-health-gate/history.log` (`2026-12-09T07:38:10Z`..`2026-12-15T20:52:32Z`).

### 20-boot test soak (`debian-s10-test.conf`, `earlycon` + `initcall_debug`)

All `20/20` boots passed the `simpledrm` -> `Console: switching` -> `exynosdrmfb`
window cleanly (`2.202–2.237 s` under `earlycon` + `initcall_debug`), armed the
initramfs watchdog at `5.587–6.136 s`, released it cleanly at `7.139–7.725 s`
before `switch_root`, handed off to `systemd[1]` at `7.762–8.455 s`, reached
`graphical.target` (`userspace = 4.640–5.400 s`, total `34.179–35.191 s`), and
reported `running`, `0` failed units, empty `dmesg -l err,crit,alert,emerg`,
empty `journalctl -b -p err..emerg`, empty `/sys/fs/pstore/`, and `healthy` in
`boot-health-gate` (`Boot 1/20` logged one transient `madera spi2.0: Polling BOOT_DONE_STS timed out` under `initcall_debug` + `earlycon` UART output with clean `S10`/`S10Mic`/`madera-extcon` probe).

| Boot | `boot_id` | `s3c2410-wdt` (s) | `simpledrm` -> `Console: switching` -> `exynosdrmfb` (s) | `[pmOS-rd]` armed / released (s) | `systemd[1]` wdt (s) | `systemd-analyze` total / `graphical.target` (s) |
|---|---|---|---|---|---|---|
| 1/20 | `a04830f2-a282-45bc-b5c2-3ac7c659d9ec` | `0.185937` | `2.205768` -> `2.229053` -> `2.343471` | `5.851137` / `7.476115` (`pid=3528`) | `8.067106` | `34.420` / `4.805` |
| 2/20 | `7b4d42a5-3c28-4ff0-93bf-df72a713230b` | `0.181891` | `2.201677` -> `2.224776` -> `2.340317` | `5.756907` / `7.353633` (`pid=3541`) | `7.903738` | `34.668` / `5.179` |
| 3/20 | `708d7d32-87ba-43ae-b089-1c3fb5206621` | `0.185942` | `2.205737` -> `2.228230` -> `2.343265` | `6.136227` / `7.725134` (`pid=3569`) | `8.455340` | `35.191` / `5.323` |
| 4/20 | `b98d518c-b9df-41fb-987c-713fc5a76a29` | `0.185936` | `2.205914` -> `2.228229` -> `2.340875` | `5.910920` / `7.458086` (`pid=3574`) | `8.198140` | `35.020` / `5.340` |
| 5/20 | `9f74b4fd-4125-4a63-8ad5-493915b1ef11` | `0.185737` | `2.205716` -> `2.228275` -> `2.345712` | `5.677237` / `7.274683` (`pid=3552`) | `7.802211` | `34.487` / `5.064` |
| 6/20 | `ee605691-2502-4299-b785-eb47539c4cd4` | `0.185892` | `2.205593` -> `2.228752` -> `2.339904` | `5.924002` / `7.517648` (`pid=3528`) | `8.229761` | `34.909` / `5.204` |
| 7/20 | `b016ce64-2fee-4bf6-bd99-7eb51c3ed9ad` | `0.185947` | `2.205653` -> `2.227941` -> `2.346978` | `5.586737` / `7.139340` (`pid=3551`) | `7.762179` | `34.496` / `5.214` |
| 8/20 | `6999de8a-4462-4d07-83f5-0e981519ddfd` | `0.185801` | `2.207806` -> `2.231601` -> `2.341701` | `5.766250` / `7.397212` (`pid=3573`) | `8.111910` | `34.768` / `5.206` |
| 9/20 | `73772265-63aa-4863-9cba-62c2a15e47e5` | `0.186048` | `2.205450` -> `2.229049` -> `2.343125` | `5.789069` / `7.370733` (`pid=3559`) | `8.094999` | `34.775` / `5.278` |
| 10/20 | `35c5d044-0a12-4401-956d-206832c0a262` | `0.185701` | `2.205806` -> `2.228882` -> `2.333874` | `5.915827` / `7.439498` (`pid=3538`) | `8.014646` | `34.687` / `5.075` |
| 11/20 | `bc4b9cf5-babd-462c-9c2b-c10f6884bfe2` | `0.185930` | `2.205008` -> `2.228106` -> `2.336290` | `5.800535` / `7.348296` (`pid=3553`) | `7.910724` | `34.179` / `4.663` |
| 12/20 | `11bfb9ba-98da-4e16-a0a4-73b5921ddffa` | `0.185763` | `2.205221` -> `2.227865` -> `2.341145` | `5.999736` / `7.587556` (`pid=3559`) | `8.236876` | `34.937` / `5.192` |
| 13/20 | `c3ac8ac0-95cd-44b2-a435-512b68781e58` | `0.185918` | `2.205906` -> `2.234179` -> `2.348404` | `6.011876` / `7.616851` (`pid=3548`) | `8.168939` | `34.968` / `5.192` |
| 14/20 | `be307a3f-7629-4830-af85-182ef8268134` | `0.185977` | `2.205717` -> `2.228163` -> `2.331038` | `5.794374` / `7.416072` (`pid=3559`) | `8.114719` | `34.318` / `4.709` |
| 15/20 | `3666ddf5-0856-4d06-b939-b7ec55199fb3` | `0.185678` | `2.209885` -> `2.233669` -> `2.349577` | `5.749351` / `7.312655` (`pid=3554`) | `7.981446` | `34.317` / `4.818` |
| 16/20 | `78240c33-1c97-4ead-be7f-22a60c54bc6f` | `0.185955` | `2.204911` -> `2.228088` -> `2.336604` | `5.929249` / `7.537307` (`pid=3575`) | `8.215497` | `34.895` / `5.188` |
| 17/20 | `58c5c720-e16f-469a-9e40-a46a51133b50` | `0.185681` | `2.209287` -> `2.235072` -> `2.354392` | `5.865715` / `7.447441` (`pid=3560`) | `8.183035` | `34.862` / `5.237` |
| 18/20 | `a92958a8-5ab7-4c3b-8281-abce00f4c0a6` | `0.185970` | `2.205876` -> `2.228340` -> `2.331699` | `5.910334` / `7.450145` (`pid=3523`) | `7.962820` | `34.325` / `4.705` |
| 19/20 | `6df6e069-cc1a-4372-ae0d-51ae0aa7d682` | `0.185909` | `2.205462` -> `2.230889` -> `2.349012` | `5.943870` / `7.520663` (`pid=3546`) | `8.023044` | `34.698` / `5.013` |
| 20/20 | `5b9d3892-475c-45b3-bf79-c1a63d597291` | `0.185709` | `2.214475` -> `2.236858` -> `2.343727` | `6.027717` / `7.577216` (`pid=3453`) | `8.226259` | `34.363` / `4.632` |

---

## 6. What Was Not Measured (`not measured`)

- Watchdog `open_timeout=180` expiry reset on `7.3.8` (`systemd[1]` opens `/dev/watchdog0` at `5.3–8.5 s`; the expiry reset itself was measured on `7.2.0-rc2-g940ecd7b417f` with `open_timeout=90`).
- Forced hang inside `init_2nd.sh` after `00-s10-watchdog.sh` arms `/dev/watchdog0` (clean arming, `10 s` kick interval, and `SIGTERM` release before `switch_root` were measured across `20/20` `debian-s10-test.conf` boots and `1` clean `debian-s10.conf` boot).
- Behaviour on `beyond1lte` (`SM-G973F`, `mb013`) or hardware units other than `mb007`.
