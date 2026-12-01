# Thermal, cpufreq, and Load Protocol on `beyond2lte` (`7.2.0-rc2-g8f9b0d4369ad`, Issues #21 / #44)

Measured on 2026-12-01 (03:13–03:49 UTC) on one Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`) running mainline kernel `7.2.0-rc2-g8f9b0d4369ad` (`#24 SMP PREEMPT Tue Dec 1 02:00:25 UTC 2026`, `origin/main` `0f7dd9505`, kernel commit `8f9b0d436` with [PR #48](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/48) S2MPS19 CPU-cluster supplies and [PR #106](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/106) merged).

All measurements were strictly read-only with respect to kernel, DT, defconfig, `/boot`, and sysfs tunables (only the synthetic load processes and `kmscube` were run; raw 10 s CSV telemetry remained in `/tmp` and is not committed). Every statement below distinguishes **measured** data, **driver/DT source inspection**, and **stock reference**.

## Summary

- **DT vs. sysfs thermal trips (#21):** All 18 trip points across the 5 Exynos 9820 TMU thermal zones (`cpucl0/1/2-thermal`, `g3d-thermal`, `isp-thermal`) are **100 % identical** between `arch/arm64/boot/dts/exynos/exynos9820-tmu.dtsi` (included by `exynos9820.dtsi`, no overrides in `exynos9820-beyond2lte.dts`) and live `/sys/class/thermal/thermal_zone*/`. `max170xx_battery` is registered by the fuel-gauge driver with 0 trips. Linux `acpm-tmu.c` runs in polling mode and does **not** overwrite sysfs trips from ECT (`ect@95000000` is `no-map` reserved memory).
- **Two boot-time cooling-map binding defects found in `dmesg` (#21):**
  1. `thermal_zone1` (`cpucl2-thermal`) fails to bind `map1` (`trip 2`, `big-hotplug`, 96 °C) to `cpufreq-cpu6` with `-22` (`-EINVAL`) because `exynos9820-tmu.dtsi` requests cooling state `18..18` while `cpucl2_opp_table` disables OPPs > 1664 MHz (`max_state = 11`).
  2. `thermal_zone4` (`g3d-thermal`) has **no bound cooling device** and `/sys/class/devfreq/` is **empty** because `panfrost 18500000.gpu` fails probe at boot with `-22` (`opp_parse_microvolt: opp-microvolt missing although OPP managing regulators`, caused by `mali-supply = <&reg_dummy>` in `exynos9820-beyond2lte.dts` combined with voltage-less `gpu_opp_table` entries in `exynos9820.dtsi`).
- **30-minute all-8-core CPU + RAM load run (#21 + #44 partial protocol):** With active caps (`1300 / 1508 / 1664 MHz`), thermal steady state settled at `77–78 °C` (`cpucl2`), `71 °C` (`cpucl1`/`cpucl0`), `63 °C` (`isp`), and `61 °C` (`g3d`). Only `cpucl2-thermal` crossed `trip_point_0` (`big-switch-on`, 75 °C passive polling switch-on, no cooling device bound); **no cooling trip was reached** (`cur_state = 0` on all cooling devices for `179/179` samples) and **no sustained thermal throttling** occurred. **0-signal / 0-kernel-error criterion passed (`0 / 0`)** across `7310` `gcc -O1` compile cycles + `30781` × 96 MiB RAM cycles on ext4 root (`/dev/sda32`), with `/sys/fs/pstore` empty and `boot_id` unchanged.
- **GPU phase & > 433 MHz recommendation (#21):** Hardware GPU load is **blocked on this kernel** by the `panfrost` `-22` probe failure (`kmscube -D /dev/dri/card0 -c 600` fell back to Mesa `llvmpipe` and exited `243` / `Permission denied` because `phoc` holds DRM master on `simpledrm`). **Data-only recommendation: keep GPU rates > 433 MHz disabled** until `panfrost` probes cleanly and a real Mali-G76 thermal/devfreq cooling curve is measured.

---

## 1. Reference Baseline (Pre-Load, Measured)

Boot `376ca990`, all 8 CPUs online (`0–7`), `print-fatal-signals = 1`, `mb007-cpu-cap.service` active, USB power attached (`max170xx_battery` 99 %, `4.34 V`), Phosh desktop active (`phoc` on `simpledrm` `/dev/dri/card0`).

### 1.1 Thermal Zones: Repo DT (`exynos9820-tmu.dtsi`) vs. Live Sysfs

Source inspection: `arch/arm64/boot/dts/exynos/exynos9820.dtsi` includes `exynos9820-tmu.dtsi`; `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts` contains no thermal-zone or trip overrides. Live `/proc/device-tree/thermal-zones/` matches `exynos9820-tmu.dtsi` identically.

| Sysfs Zone | Type | Pre-Load Temp (`03:17:41Z`) | Trip Index & DT Label | DT Trip (Temp / Hyst / Type) | Sysfs Trip (Temp / Hyst / Type) | Identical? | Cooling Binding (Live Sysfs / `dmesg`) |
| --- | --- | ---: | --- | --- | --- | :---: | --- |
| `thermal_zone0` | `max170xx_battery` | 29.5 °C | — | none (driver-registered, not in DT `thermal-zones`) | none | Yes (0/0) | none |
| `thermal_zone1` | `cpucl2-thermal` | 35.0 °C | `trip_point_0` (`big-switch-on`) | 75.0 °C / 2.0 °C / `passive` | 75.0 °C / 2.0 °C / `passive` | Yes | none (polling switch-on `1000 → 25 ms`) |
| `thermal_zone1` | `cpucl2-thermal` | 35.0 °C | `trip_point_1` (`big-mitigate`) | 83.0 °C / 5.0 °C / `passive` | 83.0 °C / 5.0 °C / `passive` | Yes | `cdev0 → cooling_device2` (`cpufreq-cpu6`) |
| `thermal_zone1` | `cpucl2-thermal` | 35.0 °C | `trip_point_2` (`big-hotplug`) | 96.0 °C / 5.0 °C / `passive` | 96.0 °C / 5.0 °C / `passive` | Yes | **FAILED `-22`** (`map1` asks `18..18`, `max_state=11`) |
| `thermal_zone1` | `cpucl2-thermal` | 35.0 °C | `trip_point_3` (`big-hot`) | 105.0 °C / 5.0 °C / `hot` | 105.0 °C / 5.0 °C / `hot` | Yes | none |
| `thermal_zone1` | `cpucl2-thermal` | 35.0 °C | `trip_point_4` (`big-critical`) | 110.0 °C / 2.0 °C / `critical` | 110.0 °C / 2.0 °C / `critical` | Yes | thermal core shutdown |
| `thermal_zone2` | `cpucl1-thermal` | 33.0 °C | `trip_point_0` (`mid-switch-on`) | 75.0 °C / 2.0 °C / `passive` | 75.0 °C / 2.0 °C / `passive` | Yes | none (polling switch-on `1000 → 50 ms`) |
| `thermal_zone2` | `cpucl1-thermal` | 33.0 °C | `trip_point_1` (`mid-mitigate`) | 83.0 °C / 5.0 °C / `passive` | 83.0 °C / 5.0 °C / `passive` | Yes | `cdev0 → cooling_device1` (`cpufreq-cpu4`, min 2) |
| `thermal_zone2` | `cpucl1-thermal` | 33.0 °C | `trip_point_2` (`mid-hot`) | 105.0 °C / 5.0 °C / `hot` | 105.0 °C / 5.0 °C / `hot` | Yes | none |
| `thermal_zone2` | `cpucl1-thermal` | 33.0 °C | `trip_point_3` (`mid-critical`) | 110.0 °C / 2.0 °C / `critical` | 110.0 °C / 2.0 °C / `critical` | Yes | thermal core shutdown |
| `thermal_zone3` | `cpucl0-thermal` | 33.0 °C | `trip_point_0` (`little-switch-on`) | 75.0 °C / 2.0 °C / `passive` | 75.0 °C / 2.0 °C / `passive` | Yes | none (polling switch-on `1000 → 50 ms`) |
| `thermal_zone3` | `cpucl0-thermal` | 33.0 °C | `trip_point_1` (`little-mitigate`) | 80.0 °C / 5.0 °C / `passive` | 80.0 °C / 5.0 °C / `passive` | Yes | `cdev0 → cooling_device0` (`cpufreq-cpu0`, min 2) |
| `thermal_zone3` | `cpucl0-thermal` | 33.0 °C | `trip_point_2` (`little-hot`) | 105.0 °C / 5.0 °C / `hot` | 105.0 °C / 5.0 °C / `hot` | Yes | none |
| `thermal_zone3` | `cpucl0-thermal` | 33.0 °C | `trip_point_3` (`little-critical`) | 110.0 °C / 2.0 °C / `critical` | 110.0 °C / 2.0 °C / `critical` | Yes | thermal core shutdown |
| `thermal_zone4` | `g3d-thermal` | 34.0 °C | `trip_point_0` (`g3d-passive`) | 88.0 °C / 5.0 °C / `passive` | 88.0 °C / 5.0 °C / `passive` | Yes | **UNBOUND** (`panfrost` probe failed `-22`) |
| `thermal_zone4` | `g3d-thermal` | 34.0 °C | `trip_point_1` (`g3d-hot`) | 100.0 °C / 5.0 °C / `hot` | 100.0 °C / 5.0 °C / `hot` | Yes | none |
| `thermal_zone4` | `g3d-thermal` | 34.0 °C | `trip_point_2` (`g3d-critical`) | 110.0 °C / 2.0 °C / `critical` | 110.0 °C / 2.0 °C / `critical` | Yes | thermal core shutdown |
| `thermal_zone5` | `isp-thermal` | 34.0 °C | `trip_point_0` (`isp-hot`) | 100.0 °C / 5.0 °C / `hot` | 100.0 °C / 5.0 °C / `hot` | Yes | none |
| `thermal_zone5` | `isp-thermal` | 34.0 °C | `trip_point_1` (`isp-critical`) | 110.0 °C / 2.0 °C / `critical` | 110.0 °C / 2.0 °C / `critical` | Yes | thermal core shutdown |

All 6 zones use governor `step_wise` (`mode = enabled`).

**ECT override check (driver inspection + live sysfs):**
- In stock Android 4.14 (reference only: NeoKernel-Beyond), the vendor TMU driver parsed ECT tables and could overwrite DT trips.
- On mainline `7.2.0-rc2-g8f9b0d4369ad`, `drivers/thermal/samsung/acpm-tmu.c` (`samsung,exynos9820-tmu-top`) sets `.reg_fields = NULL` → `priv->polling_mode = true`, registers `acpm_tmu_sensor_polling_ops` (`.get_temp` only, no `.set_trips`), and populates trips exclusively from DT via `devm_thermal_of_zone_register()`. The kernel reserves `ect@95000000` (`232 KiB`, `nomap`) and never reads ECT into Linux thermal zones. Therefore **no ECT overwrite of sysfs trips occurs**. (Firmware-internal ACPM/PMIC hardware protection thresholds remain opaque to Linux and were not triggered.)

### 1.2 `cpufreq` Policies, Cooling Devices, and S2MPS19 Rails

| Policy | CPUs (Core) | Driver / Governor | `cpuinfo_min..max` | Active `scaling_max_freq` | Enabled OPPs (`max_state`) | S2MPS19 Rail (Idle → Load) |
| --- | --- | --- | --- | --- | --- | --- |
| `policy0` | 0–3 (Cortex-A55) | `cpufreq-dt` / `schedutil` | 442–1950 MHz | **1300 MHz** (`mb007-cpu-cap.service`) | 13 (`cooling_device0` `max=12`) | `buck4m` (`m_vdd_buck4`): 750 → 793 mV (req 818 mV) |
| `policy4` | 4–5 (Cortex-A75) | `cpufreq-dt` / `schedutil` | 507–1508 MHz | **1508 MHz** (DT disables 1586–2314 MHz) | 9 (`cooling_device1` `max=8`) | `buck3m` (`m_vdd_buck3`): 612 → 756 mV (req 781 mV) |
| `policy6` | 6–7 (Mongoose M4) | `cpufreq-dt` / `schedutil` | 520–1664 MHz | **1664 MHz** (DT disables 1820–2530 MHz) | 12 (`cooling_device2` `max=11`) | `buck2m` (`m_vdd_buck2`): 587 → 750 mV (req 768 mV) |

### 1.3 GPU `devfreq` Baseline

- **DT (`exynos9820.dtsi` `gpu_opp_table`):** 6 steps — `156 / 200 / 260 / 325 / 377 / 433 MHz` (no `opp-microvolt`; `assigned-clock-rates` sets `156 MHz`).
- **Live sysfs (`/sys/class/devfreq/`):** **empty** (no `18500000.gpu` devfreq device, no governor, no `devfreq-18500000.gpu` cooling device, no `/dev/dri/renderD128`).
- **Measured boot `dmesg` cause:**
  ```text
  panfrost 18500000.gpu: clock rate = 156000000
  panfrost 18500000.gpu: opp_parse_microvolt: opp-microvolt missing although OPP managing regulators
  panfrost 18500000.gpu: _of_add_opp_table_v2: Failed to add OPP, -22
  panfrost 18500000.gpu: devfreq init failed -22
  panfrost 18500000.gpu: probe with driver panfrost failed with error -22
  ```
- **Boot `dmesg` cooling-map defect:**
  ```text
  thermal thermal_zone1: binding cdev cpufreq-cpu6 to trip 2 failed: -22
  ```

---

## 2. 30-Minute CPU + RAM Load Run (Measured)

### 2.1 Methodology

Matching the Nov 25 #44 protocol class on ext4 root:
- **Window:** `2026-12-01 03:17:41Z – 03:47:49Z` (`30 min 08 s`, `n = 179` active 10 s telemetry samples, plus `t = -1` pre-load and `t = 1809 s` post-stop samples).
- **Storage path class:** `/var/tmp/s10-thermo-load` on `/dev/sda32` (`ext4`, `rw,relatime`, 3 % used, verified via `df -Th` and `findmnt`; not `/tmp` `tmpfs`). Telemetry CSV stored in `/tmp/thermo-load-20261201/` (outside repo). Temporary build artifacts removed after run.
- **Workers (explicitly launched with `taskset -c 0-7`, `Cpus_allowed: ff`, so all 8 cores including Mongoose M4 CPU 6–7 were loaded):**
  - 4× compile workers (`gcc 15.2.0 -O1`, compiling & linking a 32-function integer/array C benchmark on ext4): `1820 + 1840 + 1818 + 1832 = 7310` completed cycles, **0 errors**.
  - 2× RAM workers (`node v24.22.3`, allocating `96 MiB` `Buffer.allocUnsafe` per cycle, filling all bytes, and readback-verifying every 4 KiB page): `15344 + 15437 = 30781` cycles (~2.88 TiB written & verified), **0 mismatches / 0 errors**.

### 2.2 Thermal Aggregates (`n = 179`, 10 s Interval)

| Thermal Zone | Pre-Load | Min | Mean | p50 | p95 | Max (at `t`) | Last-10-min Mean | Margin to 1st Trip | Margin to 1st Cooling Trip |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `cpucl2-thermal` | 35.0 °C | 37.0 °C | 73.3 °C | 75.0 °C | 77.0 °C | **78.0 °C** (`1422 s`) | 76.7 °C | **-3.0 °C** (75 °C switch-on) | +5.0 °C (83 °C `big-mitigate`) |
| `cpucl1-thermal` | 33.0 °C | 35.0 °C | 67.4 °C | 69.0 °C | 71.0 °C | **71.0 °C** (`1320 s`) | 70.7 °C | +4.0 °C (75 °C switch-on) | +12.0 °C (83 °C `mid-mitigate`) |
| `cpucl0-thermal` | 33.0 °C | 36.0 °C | 67.2 °C | 69.0 °C | 71.0 °C | **71.0 °C** (`1361 s`) | 70.4 °C | +4.0 °C (75 °C switch-on) | +9.0 °C (80 °C `little-mitigate`) |
| `isp-thermal` | 34.0 °C | 35.0 °C | 59.5 °C | 61.0 °C | 63.0 °C | **63.0 °C** (`1310 s`) | 62.5 °C | +37.0 °C (100 °C hot) | n/a |
| `g3d-thermal` | 34.0 °C | 34.0 °C | 57.8 °C | 59.0 °C | 61.0 °C | **61.0 °C** (`1279 s`) | 60.8 °C | +27.0 °C (88 °C passive) | +27.0 °C (unbound) |
| `max170xx_battery` | 29.5 °C | 29.5 °C | 29.5 °C | 29.5 °C | 29.5 °C | **29.5 °C** (flat) | 29.5 °C | n/a | n/a |

### 2.3 Time-Series Curve (Selected Milestones)

| `t` (s) | UTC | `cpucl2` | `cpucl1` | `cpucl0` | `g3d` | `isp` | `batt` | `pol0` (MHz) | `pol4` (MHz) | `pol6` (MHz) | `cdev0/1/2` | `load1` | `gcc` Cycles | `ram` Cycles |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | :---: | ---: | ---: | ---: |
| -1 | `03:17:41Z` | 35.0 °C | 33.0 °C | 33.0 °C | 34.0 °C | 34.0 °C | 29.5 °C | 1300 | 507 | 520 | `0/0/0` | 0.95 | 0 | 0 |
| 0 | `03:17:41Z` | 37.0 °C | 35.0 °C | 36.0 °C | 34.0 °C | 35.0 °C | 29.5 °C | 1300 | 1404 | 1664 | `0/0/0` | 0.95 | 0 | 0 |
| 30 | `03:18:11Z` | 61.0 °C | 56.0 °C | 56.0 °C | 47.0 °C | 48.0 °C | 29.5 °C | 1300 | 1508 | 1664 | `0/0/0` | 4.13 | 122 | 536 |
| 61 | `03:18:42Z` | 65.0 °C | 59.0 °C | 59.0 °C | 50.0 °C | 51.0 °C | 29.5 °C | 1300 | 1508 | 1664 | `0/0/0` | 5.48 | 244 | 1056 |
| 122 | `03:19:43Z` | 67.0 °C | 61.0 °C | 61.0 °C | 52.0 °C | 54.0 °C | 29.5 °C | 1300 | 1508 | 1664 | `0/0/0` | 6.58 | 492 | 2096 |
| 295 | `03:22:36Z` | 70.0 °C | 64.0 °C | 63.0 °C | 55.0 °C | 57.0 °C | 29.5 °C | 1300 | 1508 | 1664 | `0/0/0` | 7.89 | 1199 | 5088 |
| 599 | `03:27:40Z` | 73.0 °C | 67.0 °C | 67.0 °C | 58.0 °C | 59.0 °C | 29.5 °C | 1300 | 1508 | 1664 | `0/0/0` | 7.47 | 2455 | 10272 |
| 904 | `03:32:45Z` | 75.0 °C | 69.0 °C | 69.0 °C | 59.0 °C | 60.0 °C | 29.5 °C | 1300 | 1508 | 1664 | `0/0/0` | 7.73 | 3671 | 15456 |
| 1198 | `03:37:39Z` | 75.0 °C | 70.0 °C | 70.0 °C | 60.0 °C | 62.0 °C | 29.5 °C | 1300 | 1508 | 1664 | `0/0/0` | 8.86 | 4878 | 20480 |
| 1503 | `03:42:44Z` | 77.0 °C | 71.0 °C | 71.0 °C | 61.0 °C | 63.0 °C | 29.5 °C | 1300 | 1508 | 1664 | `0/0/0` | 9.84 | 6069 | 25592 |
| 1798 | `03:47:39Z` | 77.0 °C | 71.0 °C | 71.0 °C | 61.0 °C | 63.0 °C | 29.5 °C | 1300 | 1508 | 1664 | `0/0/0` | 7.84 | 7263 | 30600 |
| 1809 (post) | `03:47:50Z` | 68.0 °C | 64.0 °C | 64.0 °C | 61.0 °C | 62.0 °C | 29.5 °C | 1300 | 507 | 520 | `0/0/0` | 7.86 | 7310 | 30781 |

### 2.4 Frequencies, Trips, Cooling States, and Throttling Assessment

- **Trips reached:** `cpucl2-thermal` reached `trip_point_0` (`big-switch-on`, 75 °C passive) at `t = 742 s` (`03:30:03Z`) and remained `>= 75 °C` for `99/179` samples (`75 °C`: 38, `76 °C`: 18, `77 °C`: 41, `78 °C`: 2). Because `trip_point_0` has no bound cooling device (it only switches thermal polling delay from 1000 ms to 25 ms), and `cpucl2` stayed `5.0 °C` below `trip_point_1` (`big-mitigate`, 83 °C), **no cooling trip was reached**.
- **Cooling states (`cur_state > 0`?):** **No.** `cooling_device0` (`cpufreq-cpu0`), `cooling_device1` (`cpufreq-cpu4`), and `cooling_device2` (`cpufreq-cpu6`) all stayed at `cur_state = 0` on `179/179` samples.
- **Sustained throttling (`cur_freq < scaling_max_freq` dauerhaft?):** **No.**
  - `policy0`: `1300 MHz` on `179/179` samples (100 %).
  - `policy4`: `1508 MHz` on `178/179` samples (`1404 MHz` only at `t = 0 s` during ramp-up).
  - `policy6`: `1664 MHz` on `178/179` samples (`1144 MHz` on 1 single transient `schedutil` sample at `t = 1412 s` with `cdev2 = 0`, immediately back to `1664 MHz` at `t = 1422 s` even as `cpucl2` hit its 78.0 °C peak).
- **Load & memory:** `load1` mean `8.10` (p50 `8.18`, p95 `9.68`, max `10.28`), `load5` max `9.12`, `load15` max `7.45`; `MemAvailable` min `4354 MiB` (mean `4642 MiB`); battery remained at `99 %` / `4.34 V` (`max170xx_battery` sensor stayed flat at `29.5 °C`).

### 2.5 0-Signal and Kernel Stability Verification (`03:17:40Z – 03:49:17Z`)

| Criterion | Result | Evidence |
| --- | :---: | --- |
| Fatal userspace signals (`SIGSEGV`/`SIGILL`/`SIGTRAP`/`SIGABRT`, coredumps) | **0** | `journalctl --since "2026-12-01 03:17:40"` → 0 matches (note: 5 earlier `agy.real` `SIGILL` lines at `02:12–02:51Z` preceded this test and were from deliberate PR #106 M4 LRCPC probes) |
| Kernel error signatures (`BUG:`, `Oops`, `panic`, `KASAN`, `Call Trace`, `Unable to handle`, `EXT4-fs error`) | **0** | `journalctl -k --since "2026-12-01 03:17:40"` contained only routine modem heartbeat `s10cp: 'irq 0x81' -> 0` |
| `/sys/fs/pstore/` | **empty** | 0 files before and after run |
| `panfrost` GPU faults | **0** | `panfrost` not bound on this boot (`-22` at boot) |
| Worker errors / RAM page mismatches | **0** | All 6 `.err` logs 0 bytes across `7310` compile + `30781` RAM cycles |
| `boot_id` unchanged | **Yes** | `376ca990-...` identical before, during, and after |

**0-signal criterion: PASS (within the 30-minute window).**

---

## 3. GPU Phase (`kmscube -D /dev/dri/card0 -c 600`, CPU Load Off)

Executed at `2026-12-01 03:48:22Z` immediately after CPU load stopped and cooled down (`cpucl2` `50 °C`, `g3d` `47 °C`):

| Metric | Before `kmscube` | After `kmscube` | Delta |
| --- | --- | --- | --- |
| `g3d-thermal` (`thermal_zone4`) | `47.0 °C` | `47.0 °C` | `0.0 °C` |
| `cpucl2/1/0-thermal` | `50 / 48 / 48 °C` | `51 / 49 / 49 °C` | `+1 °C` |
| `/sys/class/devfreq/*` | empty (not present) | empty (not present) | none |
| `cooling_device0/1/2` `cur_state` | `0 / 0 / 0` | `0 / 0 / 0` | `0` |
| `/proc/interrupts` (`panfrost`/`mali`/`gpu`/`g3d`) | `0` lines | `0` lines | `0` |
| `journalctl -k --since "03:48:22"` | — | `-- No entries --` | `0` |

**Measured `kmscube` outcome (exit code `243` / `-EACCES`):**
- EGL 1.5 / OpenGL ES 3.2 Mesa 26.2.6 initialized **`renderer: "llvmpipe (LLVM 23.1.4, 128 bits)"`** (software CPU fallback, not hardware Mali-G76 Panfrost, because `/dev/dri/renderD128` does not exist after the boot-time `panfrost` `-22` probe failure).
- Mode-setting failed with `failed to set mode: Permission denied` because the active Phosh compositor (`phoc`) holds DRM master on `/dev/dri/card0` (`simpledrm`, `ca000000.framebuffer`).

**Stop point for GPU phase:** Hardware Mali-G76 load cannot run on `7.2.0-rc2-g8f9b0d4369ad` until the `panfrost` `-22` OPP/regulator probe error is resolved in a future kernel/DT change.

---

## 4. Data-Only Recommendation: GPU Rates > 433 MHz

**Recommendation: Do NOT enable GPU OPPs > 433 MHz at this time (no DT/code change in this PR).**

Basis from measured data:
1. On `7.2.0-rc2-g8f9b0d4369ad`, `panfrost` fails to probe (`-22`), so GPU `devfreq` (`156–433 MHz`), `panfrost-job` IRQs, and the `g3d-thermal` 88 °C cooling device (`devfreq-18500000.gpu`) are all inactive.
2. Under 30 min of full CPU+RAM load alone (with GPU completely idle), SoC thermal coupling already raised `g3d-thermal` from `34 °C` to `61 °C` (`+27 °C`), leaving only `27 °C` headroom to the `88 °C` passive trip before any GPU self-heating is added.
3. No G3D thermal/cooling model exists yet. Prerequisite before deciding each OPP above 433 MHz: fix the `mali-supply` vs. `opp-microvolt` `-22` conflict, verify `panfrost` probe + `/sys/class/devfreq/18500000.gpu` + `g3d-thermal` cooling binding, and measure a sustained hardware Mali-G76 load curve up to 433 MHz (both standalone and combined with CPU load).

---

## 5. Coverage and Open Items (#21 and #44)

### Issue #21 (CPU frequency, thermal, and GPU rates)
- **Covered by this protocol:**
  - Complete DT vs. sysfs trip comparison table for all 6 thermal zones (`100 %` match; ECT does not overwrite Linux sysfs trips).
  - Active `cpufreq` policies (`1300/1508/1664 MHz`), S2MPS19 dynamic voltage scaling under load, and 30-min all-8-core thermal/frequency/cooling curve.
  - Identification of two boot-time thermal/GPU binding bugs (`cpucl2` `map1` `big-hotplug` state `18 > max_state 11` → `-22`; `panfrost` `mali-supply` without `opp-microvolt` → `-22`, leaving `g3d-thermal` without a cooling device).
  - Data-based deferral of GPU rates > 433 MHz.
- **Still open for #21:**
  - Fix `panfrost` `-22` probe failure and run hardware Mali-G76 `kmscube` thermal/devfreq curve (standalone + combined CPU+GPU) to exercise `g3d-thermal` 88 °C cooling and decide each OPP > 433 MHz.
  - Fix `exynos9820-tmu.dtsi` `big-hotplug` (`map1`) cooling state upper/lower bound mismatch (`18` vs. `max_state=11` with disabled OPPs).
  - Measure thermal behaviour and `cur_state > 0` mitigation if `mb007-cpu-cap` (1300 MHz on `policy0`) or disabled A75/M4 OPPs (> 1508/1664 MHz) are ever lifted.

### Issue #44 (Stability under load)
- **Covered by this protocol (partial protocol only):**
  - 30-min all-8-core `gcc -O1` + Node 96 MiB RAM load on ext4 root (`/dev/sda32`) on `7.2.0-rc2-g8f9b0d4369ad` (with PR #48 S2MPS19 CPU rails active): **0 fatal signals, 0 kernel error signatures, pstore empty, 0 worker/RAM mismatches**.
- **Still open for #44:**
  - **Duration < 3 h:** This run was 30 min (partial protocol), not a full ≥ 3 h stress run, and did not include separate ext4 SHA-256 readback I/O workers.
  - **Practical multi-hour workload:** OpenCode + `openclaw-gateway` workload over several hours on `beyond2lte` (`MB007`).
  - **Second unit:** Galaxy S10 (`beyond1lte`, `MB013`) not yet tested.
  - **Remaining power/OPP items:** UFS supply wiring and Mali `mali-supply` / `opp-microvolt` (`panfrost` `-22`).
