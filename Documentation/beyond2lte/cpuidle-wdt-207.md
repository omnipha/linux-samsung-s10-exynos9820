# Exynos 9820 Hardware Watchdog and CPU C2 Idle on `beyond2lte` (Issue #207)

Hardware watchdog (`10050000.watchdog`) and PSCI C2 (`cpu-ananke-sleep`,
`cpu-prometheus-sleep`, `cpu-cheetah-sleep`) CPU idle enablement for
[#207](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/207) on
Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, unit `mb007`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Implementation Summary (`in-tree`)

- **`drivers/watchdog/s3c2410_wdt.c` + `arch/arm64/boot/dts/exynos/exynos9820.dtsi`**:
  - Adds `drv_data_exynos9820_cl0` (`compatible = "samsung,exynos9820-wdt"`)
    using `EXYNOS850_CLUSTER0_NONCPU_INT_EN` (`mask_bit = 2`,
    `mask_reset_inv = true`), `EXYNOS5_RST_STAT_REG_OFFSET`
    (`EXYNOS850_CLUSTER0_WDTRESET_BIT`), `QUIRK_HAS_WTCLRINT_REG`,
    `QUIRK_HAS_PMU_MASK_RESET`, and `QUIRK_HAS_PMU_RST_STAT`.
  - Adds `watchdog_cl0: watchdog@10050000` (`timeout-sec = <20>`) to
    `exynos9820.dtsi`.
- **`drivers/clocksource/exynos_mct.c` + `exynos9820.dtsi`**:
  - Adds `samsung,prefer-local-timers` support (`mct_local_rating = 500`) on
    `timer@10040000` so always-on MCT local timers remain preferred across CPU
    C2 without `local-timer-stop` on the PSCI idle states, and updates
    `set_state_resume()` (`evt->tick_resume`) to reprogram `TICK_BASE_CNT` in
    `MCT_L_TCNTB_OFFSET`.
- **`drivers/cpuidle/cpuidle-psci.c`**:
  - In `psci_enter_idle_state()`, falls back to WFI (`cpu_do_idle(); return 0;`)
    if `cpu_pm_enter()` returns non-zero (RCU idle is already active in
    `cpuidle_enter_state()`).
- **`drivers/soc/samsung/exynos-pmu.c` + `exynos-pmu.h`**:
  - Splits `exynos_cpu_pm_notifier` into `exynos_cpu_pm_prepare_notifier`
    (`CPU_PM_ENTER`, `priority = INT_MIN`, runs last on entry) and
    `exynos_cpu_pm_restore_notifier` (`CPU_PM_EXIT` / `CPU_PM_ENTER_FAILED`,
    `priority = INT_MAX`, runs first on exit), and tracks `cpuidle_prepared`
    separately from `in_cpuhp`.
- **`drivers/soc/samsung/exynos9820-pmu.c`**:
  - Fixes slot/register mapping across all 8 cores (`slot 0..5` for
    `Aff1=0, Aff0=0..5`; `slot 6..7` for `Aff1=1, Aff0=0..1`), using
    `exynos9820_cpu_int_en[]` (`0x1044..0x15c4`).
  - Enforces single-owner-per-group C2 exclusion (`exynos9820_c2_group[] =
    { 0, 1, 0, 1, 0, 1, 1, 2 }`; vetoing concurrent group mates with `-EBUSY`
    so `cpuidle-psci` falls back to WFI).
  - Enforces the vendor `ank-perf` Cluster 1 (`cpu4`/`cpu5`) -> Cluster 0
    (`cpu0-3`) minimum frequency floor (`exynos9820_ank_perf_table[]`:
    `1066M->650M`, `1404M->806M`, `1690M->949M`, `1898M->1053M`,
    `2106M->1157M`, `2314M->1300M`) via `FREQ_QOS_MIN` on `policy0` applied
    synchronously in `CPUFREQ_PRECHANGE`, and vetoes `cpu4`/`cpu5` C2 (`-EBUSY`)
    if `exynos9820_cl0_safe_freq` is below the required paired minimum (calling
    `kick_all_cpus_sync()` if `cl0` drops below the floor while `cpu4`/`cpu5` is
    in C2).
- **`arch/arm64/configs/beyond2lte_defconfig` + `exynos9820.dtsi`**:
  - Enables `CONFIG_CPU_IDLE=y` and `CONFIG_ARM_PSCI_CPUIDLE=y`.
  - Enables `ananke_cpu_sleep` (`cpu0..3`), `prometheus_cpu_sleep` (`cpu4..5`),
    and `cheetah_cpu_sleep` (`cpu6..7`) by default in `exynos9820.dtsi`.

---

## 2. Verification on `mb007` (`7.2.0-rc2-gf92fcc1ad173`) (`measured`)

Verified after cold-booting `7.2.0-rc2-gf92fcc1ad173` (branch
`issue-207-power-wdt-c2` / `origin/issue-207-power-wdt-c2-v3`, commit
`f92fcc1ad`):

1. **Default boot C2 & hardware watchdog**:
   - `dmesg`:
     - `cpuidle: using governor menu`
     - `s3c2410-wdt 10050000.watchdog: watchdog inactive, reset disabled, irq disabled`
   - `/dev/watchdog0` (`MAJOR=247, MINOR=0`, `10050000.watchdog`) and `/dev/watchdog` present.
   - All 8 CPUs booted with `/sys/devices/system/cpu/cpu{0..7}/cpuidle/state1/disable == 0`
     and active C2 residency (`usage`: `7394`, `4591`, `7454`, `3606`, `8780`,
     `3383`, `3775`, `6510`; `time` in microseconds: `16053266`..`88821319`).
2. **Watchdog-guarded C2 verification suite (`sudo /var/tmp/c2_full_verify`)**:
   - Armed `/dev/watchdog0` (`timeout=15s`) and passed every phase with `bad=0x00`
     before disarming `watchdog0`:
     - `ank-perf` QoS checks: `p4=962000 -> p0_min=442000`, `1066000 -> 650000`,
       `1404000 -> 806000`, `1690000 -> 949000`, `1898000 -> 1053000`.
     - `cl1-schedutil-3s`: `PASS` (`du=[0,0,0,0,3,37,0,0]`, `4173/39610 us`).
     - `cl1-1898M-ank-3s`: `PASS` (`du=[0,0,0,0,2,3,0,0]`, `1866/18639 us`).
     - `cl1-veto-cap-2s` (`p0` capped to `442 MHz`, `p4` up to `1898 MHz`): `PASS`
       with `du=[0,0,0,0,0,0,0,0]` (veto held cleanly).
     - `cl0-3-3s`: `PASS` (`du=[396,268,336,293,0,0,0,0]`).
     - `cl2-67-3s`: `PASS` (`du=[0,0,0,0,0,0,178,205]`).
     - `all8-idle-5s`: `PASS` (`du=[229,142,302,227,606,344,287,753]`).
     - `all8-load-5s`: `PASS` (`du=[832,113,470,329,95,306,43,476]`).
   - Re-enabled `state1/disable = 0` on all 8 CPUs after `c2_full_verify` exited.
3. **`s2idle` suspend/resume & subsystem sanity with all 8 CPUs in C2**:
   - `sudo rtcwake -m mem -s 4`: `rc=0`, `/sys/power/suspend_stats/success` `0 -> 1`,
     `fail: 0` (`PM: suspend entry (s2idle)` -> `PM: suspend exit`, zero
     `Internal error`/`Oops`/`BUG`/`WARNING` from PM/cpuidle/ACPM).
   - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `205 frames`, `3.00s`,
     `68.2 fps`.
   - WLAN (`ping -c 5 1.1.1.1`): `5 packets transmitted, 5 packets received, 0% packet loss`,
     `min/avg/max = 12.130/12.978/14.935 ms`.
   - Cameras: `/dev/video0`, `/dev/video1`, `/dev/video2` registered.
   - Post-test C2 counters continued advancing across all 8 CPUs (`usage`
     `10025`, `5410`, `9669`, `4868`, `10987`, `4956`, `5752`, `8953`).
