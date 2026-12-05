# Exynos 9820 `s3c2410_wdt` `max_hw_heartbeat_ms`, Sysfs, and Reboot Guard on `beyond2lte` (Issue #225)

Fixes for `10050000.watchdog` (`s3c2410_wdt`) timeout rejection (`-EINVAL`)
during `systemd` / `systemd-shutdown` (`10min` `RebootWatchdogSec`) and armed
watchdog preservation across `SYSTEM_RESTART` on
[#225](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/225)
(`beyond2lte`, unit `mb007`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause (`measured` + `in-tree`)

- `10050000.watchdog` is clocked from 26 MHz `oscclk` with a 16-bit counter
  (`S3C2410_WTCNT_MAXCNT_16`), giving a maximum hardware interval of `82 s`.
- Previously, `s3c2410wdt_probe()` assigned `wdt->wdt_device.max_timeout = 82`,
  while `systemd` / `systemd-shutdown` requests `10min` (`600 s`) by default,
  failing with `-EINVAL` (`Invalid argument`) and disarming `/dev/watchdog0`.
- `s3c2410wdt_shutdown()` also unconditionally stopped and disabled the
  watchdog on all shutdown paths, including `SYSTEM_RESTART`.

---

## 2. Implementation Summary (`in-tree`)

- **`drivers/watchdog/s3c2410_wdt.c`**:
  - Switched `s3c2410wdt_probe()` from `max_timeout` to `max_hw_heartbeat_ms`
    (`82000` ms on Exynos 9820) so `watchdog_dev` accepts userspace timeouts
    above `82 s` (such as `600 s`) and feeds the hardware watchdog inside the
    hardware limit.
  - Updated `s3c2410wdt_set_heartbeat()` to clamp the hardware counter to
    `max_hw_heartbeat_ms / MSEC_PER_SEC`, keep `wdd->timeout` at the requested
    userspace timeout when clamped, and reload `S3C2410_WTCNT` under
    `wdt->lock` when active.
  - Updated `s3c2410wdt_shutdown()` to keep an active watchdog armed (with a
    `s3c2410wdt_keepalive()` kick) when `system_state == SYSTEM_RESTART`.
- **`arch/arm64/configs/beyond2lte_defconfig`**:
  - Enabled `CONFIG_WATCHDOG_SYSFS=y` (`CONFIG_WQ_WATCHDOG=y` and
    `CONFIG_SOFTLOCKUP_DETECTOR=y` were already enabled).

---

## 3. Verification on `mb007` (`7.2.0-rc2-gd09916c37481`) (`measured`)

Measured on `mb007` running `7.2.0-rc2-gd09916c37481` (branch
`issue-225-watchdog-heartbeat`, commit `d09916c37`):

1. **Sysfs & `WDIOC_SETTIMEOUT` ioctls (Phase 1)**:
   - `/sys/class/watchdog/watchdog0/`: `identity="S3C2410 Watchdog"`,
     `min_timeout=1`, `max_timeout=0`, `timeout=20`, `bootstatus=0`,
     `state=inactive`.
   - `WDIOC_SETTIMEOUT` succeeded (`rc=0`) for `20s`, `82s`, `83s`, and `600s`
     with `/sys/class/watchdog/watchdog0/state=active` and clean `'V'` magic
     close returning `state=inactive`.
2. **Real `10050000.watchdog` hardware reset on expiry (Phase 2)**:
   - Arming `/dev/watchdog0` with `timeout=5s` (no ping, no `'V'` close)
     triggered a real SoC hardware reset: `/var/lib/systemd/pstore/console-ramoops-0`
     ended mid-boot at `[  215.851502]` without `systemd-shutdown`, rootfs
     needed journal recovery on next boot, and `mb007` booted cleanly back into
     `7.2.0-rc2-gd09916c37481`.
   - `/sys/class/watchdog/watchdog0/bootstatus` read `0` on the following boot
     (S-Boot/U-Boot clears PMU `RST_STAT` `0x0404` before Linux probes).
3. **Clean `systemctl reboot` with `systemd-shutdown` `10min` watchdog (Phase 3)**:
   - `journalctl -b -1` recorded:
     - `systemd[1]: Using hardware watchdog /dev/watchdog0: 'S3C2410 Watchdog', version 0.`
     - `systemd[1]: Watchdog running with a hardware timeout of 10min.`
     - `systemd-shutdown[1]: Using hardware watchdog /dev/watchdog0: 'S3C2410 Watchdog', version 0.`
     - `systemd-shutdown[1]: Watchdog running with a hardware timeout of 10min.`
     - Zero `-EINVAL` / `Invalid argument` / `WATCHDOG=1` errors.
   - `console-ramoops-0` recorded `watchdog: watchdog0: watchdog did not stop!`
     followed by `systemd-shutdown[1]: Rebooting.` at `[  344.456869]` (with
     pre-existing `exynos-acpm-protocol` shutdown timeouts through `[  462.371617]`
     while the armed watchdog guard remained active) and `dumpe2fs` on
     `/dev/sda32` reported `Filesystem state: clean` on the subsequent boot.
4. **Companion subsystems on `7.2.0-rc2-gd09916c37481`**:
   - CPU C2 idle active on all 8 CPUs (`cpu0..cpu7/cpuidle/state1/disable=0`,
     including CPU3 `cpu-ananke-slee` `usage=5609` on boot 0 and `5158` on Phase 1).
   - All 12 thermal zones reporting (`29.5..50.0 °C`), `wlan0` UP (IPv4/IPv6 assigned).
   - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `69.3 fps` (Phase 1) /
     `67.5 fps` (Phase 3).
   - `s2idle` (`rtcwake -m mem -s 3`): `rc=0`, `suspend_stats/success` `0 -> 1` (Phase 1).

---

## 4. Remaining Scope on Issue #225

- The one-off `BUG: workqueue lockup - pool cpus=3 ... stuck for 1029s` reported
  on an earlier kernel (`~09:30 UTC`, before `d09916c37`) was not reproduced across
  boots on `d09916c37`; `CONFIG_WQ_WATCHDOG=y` and `ramoops` `pstore` console
  logging remain enabled to capture it if it recurs.
- Userspace `RuntimeWatchdogSec` is not configured in `/etc/systemd/system.conf`
  on `mb007` (out of kernel repo scope); `RebootWatchdogSec=10min` is active by
  default in `systemd-shutdown`.
