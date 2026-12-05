# Exynos 9820 C2 Idle Reboot Fix and `ank-perf` Dekker Barrier (`beyond2lte`, Issue #232)

Fixes for the 118 s `exynos-acpm-protocol` timeout storm on reboot (`SYS_RESTART`)
and the `ank-perf` (`exynos9820_cpufreq_*` vs `exynos9820_cpu_pmu_offline()`) C2
memory-ordering race on
[#232](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/232)
(`beyond2lte`, unit `mb007`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause (`measured` + `in-tree`)

1. **`drivers/soc/samsung/exynos-pmu.c`**:
   - `exynos_cpupm_reboot_notifier()` set `pmu_context->sys_inreboot = true`
     without waking CPUs already idle in C2 (`kick_all_cpus_sync()`), allowing
     idle cores (e.g. `cpu4`/`cpu5`) to remain in C2 across `cpufreq` and
     `device_shutdown()` teardown.
   - `exynos_cpu_pmu_online()` returned early when `pmu_context->sys_inreboot`
     was `true` before checking `test_and_clear_bit(cpu, pmu_context->cpuidle_prepared)`,
     skipping `cpu_pmu_online()` PMU register and `exynos9820_c2_group_owner`
     restoration for CPUs exiting C2 during `SYS_RESTART`.
2. **`drivers/soc/samsung/exynos9820-pmu.c`**:
   - `exynos9820_cpufreq_trans_cb()` used `smp_wmb()` instead of `smp_mb()`
     between writing `exynos9820_cl0_safe_freq` / `exynos9820_cl1_req_freq` and
     setting `exynos9820_cl0_ready` / `exynos9820_cl1_ready`.
   - `exynos9820_cpu_pmu_offline()` checked `exynos9820_cl1_c2_allowed()` before
     publishing `exynos9820_c2_group_owner[regs.group]`, missing the full Dekker
     store-before-load barrier against `exynos9820_cl1_in_c2()`.
   - `exynos9820_cpufreq_policy_cb()` cleared `cl0_ready` / `cl1_ready` on
     `CPUFREQ_REMOVE_POLICY` without waking CL1 CPUs already in C2.

---

## 2. Implementation Summary (`in-tree`)

- **`drivers/soc/samsung/exynos-pmu.c`**:
  - Removed the `sys_inreboot` early-return from `exynos_cpu_pmu_online()` so
    any `cpuidle_prepared` CPU restores PMU state on C2 exit even during reboot.
  - Added `kick_all_cpus_sync()` to `exynos_cpupm_reboot_notifier()` after
    setting `pmu_context->sys_inreboot = true`.
- **`drivers/soc/samsung/exynos9820-pmu.c`**:
  - Added `smp_mb()` + `if (exynos9820_cl1_in_c2()) kick_all_cpus_sync();` in
    `exynos9820_cpufreq_policy_cb()` (`CPUFREQ_REMOVE_POLICY`).
  - Upgraded `smp_wmb()` to `smp_mb()` in `exynos9820_cpufreq_trans_cb()`.
  - Updated `exynos9820_cpu_pmu_offline()` to publish
    `exynos9820_c2_group_owner[regs.group]` via `WRITE_ONCE()` followed by
    `smp_mb()` before checking `exynos9820_cl1_c2_allowed()` (rolling back to
    `-1` if disallowed), and switched `exynos9820_c2_group_owner` accesses to
    `READ_ONCE()`/`WRITE_ONCE()`.

---

## 3. Verification on `mb007` (`7.2.0-rc2-ga3a7753f0e80`) (`measured`)

Measured on `mb007` running `7.2.0-rc2-ga3a7753f0e80` (branch
`issue-232-c2-reboot-fix`, commit `a3a7753f0`):

1. **Before vs. After Clean `systemctl reboot` Timing & `console-ramoops-0`**:
   - **Pre-fix (`7.2.0-rc2-gd09916c37481`, boot `-2 -> -1`)**: `console-ramoops-0`
     hit the 118 s `exynos-acpm-protocol` timeout storm starting at
     `[ 1263.035305]` after `systemd-shutdown[1]: Rebooting.`; `journalctl --list-boots`
     reboot gap `10:38:26 -> 10:40:55` (`149 s`).
   - **Fixed (`7.2.0-rc2-ga3a7753f0e80`, boot `-1 -> 0`)**: `sudo systemctl reboot`
     from `7.2.0-rc2-ga3a7753f0e80` (with C2 active on all 8 CPUs) back into
     `7.2.0-rc2-ga3a7753f0e80`:
     - `journalctl --list-boots`: `10:44:06 -> 10:44:47` (`41 s` total reboot gap).
     - `/var/lib/systemd/pstore/console-ramoops-0`: `[  211.337137] systemd-shutdown[1]: Rebooting.`
       -> `[  211.642788] reboot: Restarting system` (`0.306 s`), **zero**
       `exynos-acpm-protocol: Timeout!`, `RX front`, or `_set_opp_voltage -110` lines.
     - `dumpe2fs -h /dev/sda32`: `Filesystem state: clean`.
2. **Subsystems on `7.2.0-rc2-ga3a7753f0e80` (Phase 1 & Phase 2)**:
   - Zero `Internal error` / `Oops` / `BUG:` in `dmesg`.
   - C2 idle active (`disable=0`) on all 8 CPUs (`cpu0..3` `cpu-ananke-slee`,
     `cpu4..5` `cpu-prometheus-`, `cpu6..7` `cpu-cheetah-sle`).
   - `cpufreq` (`schedutil`) active across all 3 clusters (`cpu0` `442000..1950000`,
     `cpu4` `507000..2314000`, `cpu6` `520000..2530000`).
   - All 12 thermal zones reporting, `watchdog0` (`S3C2410 Watchdog`, `timeout=20`),
     `wlan0` UP (IPv4/IPv6).
   - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `68.4 fps` (Phase 1) /
     `68.6 fps` (Phase 2).
