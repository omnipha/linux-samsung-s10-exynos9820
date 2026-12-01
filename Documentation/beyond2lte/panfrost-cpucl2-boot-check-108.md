# Issue #108 Boot-Check: Panfrost `mali-supply` & `cpucl2` `big-hotplug` Bind (`7.2.0-rc2-ge97e23f1b232`)

Measured on 2026-12-01 (`05:52–06:05 UTC`) on one Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`) running mainline kernel `7.2.0-rc2-ge97e23f1b232` (`#25 SMP PREEMPT Tue Dec 1 04:15:59 UTC 2026`, `origin/main` `e97e23f1b`, [PR #109](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/109) / [Issue #108](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/108), DT-only fix on top of `8f9b0d436`).

All checks were strictly read-only with respect to kernel, DT, defconfig, `/boot`, kernel command line, sysfs tunables, audio, and the native `taskset -c 0-5` agent wrapper. GPU OPPs > 433 MHz remained disabled. Raw 10 s CSV telemetry stayed in `/tmp/issue108-check/` (not committed). Everything not directly measured is explicitly marked **not-measured**.

## Summary

- **Checks 1–4 (boot probe, `devfreq`, thermal bindings): ALL PASS.**
  1. **`panfrost 18500000.gpu` probes cleanly (`rc = 0`):** zero `opp_parse_microvolt: opp-microvolt missing`, zero `devfreq init failed -22`, zero `probe with driver panfrost failed with error -22`. Only the expected harmless `dev_err_probe` line (`error -ENODEV: _opp_set_regulators: no regulator (mali) found`) appears before Mali-G76 (`id 0x7211`, `shader_present=0x770077`) initializes `[drm] Initialized panfrost 1.6.0 for 18500000.gpu on minor 1` and exposes `/dev/dri/renderD128` + `/dev/dri/card1`.
  2. **`thermal_zone1` (`cpucl2-thermal`) binds cleanly:** zero `binding cdev cpufreq-cpu6 to trip 2 failed: -22` in `dmesg`; both `cdev0` (`trip 1`, `83 °C`) and `cdev1` (`trip 2`, `96 °C`) bind to `cooling_device2` (`cpufreq-cpu6`, `max_state = 11`).
  3. **GPU `devfreq` active:** `/sys/class/devfreq/18500000.gpu/` exposes `available_frequencies = 156 / 200 / 260 / 325 / 377 / 433 MHz`, `governor = simple_ondemand`, `polling_interval = 50 ms`, scaling cleanly between `156 MHz` (idle) and `433 MHz` (load).
  4. **`g3d-thermal` (`thermal_zone4`) cooling bound:** `cdev0 -> cooling_device3` (`type = devfreq-18500000.gpu`, `max_state = 5`) bound to `trip 0` (`88 °C` passive).
- **GPU renderer verified as hardware Panfrost (no longer `llvmpipe`):** `kmscube -D /dev/dri/card0 -c 5` reports `OpenGL ES 3.1 Mesa 26.2.6` / **`Mali-G76 MC12 (Panfrost)`** before exiting `243` (`Permission denied`) on modeset because `phoc` holds DRM master on `card0`. Offscreen `EGL_PLATFORM_SURFACELESS_MESA` renders directly on `Mali-G76 MC12 (Panfrost)` without DRM-master conflict (`3 s` smoke test: `151 frames`, `50.3 fps`, `devfreq -> 433 MHz`).
- **10-minute load curve & #21/#44 thermal co-measurement (`05:54:52Z – 06:04:52Z`, `n = 61`, 10 s interval):**
  - Standalone offscreen Mali-G76 load (`120 s` at `433 MHz`): `g3d-thermal` peaked at **`48.0 °C`** (`+14.0 °C` over `34.0 °C` idle, `13.0 °C` below the #21 30-min all-CPU `61.0 °C` baseline).
  - Standalone `cpucl2` load (`60 s`, two `taskset -c 6` / `taskset -c 7` busy-loop shells at `1664 MHz`): `cpucl2-thermal` peaked at **`55.0 °C`**, `0` bind errors, `0` kernel warnings.
  - Combined offscreen Mali-G76 (`433 MHz`) + `cpucl2` (`1664 MHz`) load (`180 s`): `g3d-thermal` peaked at **`65.0 °C`** (`+4.0 °C` above the #21 `61.0 °C` CPU-only baseline, still `23.0 °C` below the `88 °C` passive trip) and `cpucl2-thermal` peaked at **`75.0 °C`** (`8.0 °C` below `83 °C` `big-mitigate`, `21.0 °C` below `96 °C` `big-hotplug`).
  - `panfrost-job` IRQs rose from `3003` to `18925` (`+15,922` during the 10-min run; `2694` at initial boot inspection), `433 MHz` residency rose `+298,960 ms` (`3,432 -> 302,392 ms`), with **0 GPU/MMU faults**, **0 devfreq throttle errors**, and **0 new oops/WARN** in `dmesg`.
- **10-minute stability, touch & WLAN:** `0` new kernel errors/oops/WARN, `0` fatal userspace signals, `boot_id` unchanged (`b04d3932`), `phoc`/`phosh` alive, `s6sy761` touch device present (`event2`, IRQ 130 count `17 -> 18`), `wlan0` (`brcmfmac` FW `18.41.117`) `UP,LOWER_UP` on 5 GHz with active RX/TX counters and `0` errors.

---

## 1. Boot `dmesg`, `/dev/dri`, `devfreq`, and Thermal Sysfs (Checks 1–4)

### 1.1 `panfrost` Boot `dmesg` & `/dev/dri`

Measured `dmesg | grep -iE 'panfrost|18500000|mali|opp_parse_microvolt|devfreq'`:

```text
[    2.636386] panfrost 18500000.gpu: clock rate = 156000000
[    2.639904] panfrost 18500000.gpu: error -ENODEV: _opp_set_regulators: no regulator (mali) found
[    2.665233] panfrost 18500000.gpu: mali-g76 id 0x7211 major 0x0 minor 0x0 status 0x0
[    2.667996] panfrost 18500000.gpu: features: 00000000,00002ff7, issues: 00000000,00000400
[    2.673625] panfrost 18500000.gpu: Features: L2:0x07120206 Shader:0x00000000 Tiler:0x00000809 Mem:0x301 MMU:0x00002830 AS:0xff JS:0x7
[    2.678878] panfrost 18500000.gpu: shader_present=0x770077 l2_present=0x1
[    2.713314] [drm] Initialized panfrost 1.6.0 for 18500000.gpu on minor 1
```

- `opp_parse_microvolt: opp-microvolt missing`: **0 lines**
- `devfreq init failed -22`: **0 lines**
- `probe with driver panfrost failed with error -22`: **0 lines**
- Probe return code: **`0`**
- `/dev/dri/`: `card0` (`226, 0`, `simpledrm`), `card1` (`226, 1`, `panfrost`), `renderD128` (`226, 128`, `crw-rw-rw- root:render`, `panfrost`) all present.

### 1.2 Thermal Boot `dmesg`

Measured `dmesg | grep -iE 'thermal|cooling|cdev|cpucl|tmu'`:

```text
[    0.046117] thermal_sys: Registered thermal governor 'step_wise'
[    0.046121] thermal_sys: Registered thermal governor 'power_allocator'
```

- `thermal_zone1: binding cdev cpufreq-cpu6 to trip 2 failed: -22`: **0 lines**

### 1.3 `/sys/class/devfreq/18500000.gpu/` Snapshot (Pre-Load Idle)

| Sysfs Attribute | Measured Value |
| --- | --- |
| `name` | `18500000.gpu` |
| `available_frequencies` | `156000000 200000000 260000000 325000000 377000000 433000000` |
| `available_governors` | `simple_ondemand` |
| `governor` | `simple_ondemand` |
| `min_freq` / `max_freq` | `156000000` / `433000000` |
| `cur_freq` / `target_freq` (idle baseline) | `156000000` / `156000000` |
| `polling_interval` / `timer` | `50` ms / `delayed` |
| `trans_stat` total transitions (initial read) | `21` (desktop boot activity up to `433 MHz` already exercised by `phoc`) |

### 1.4 Thermal Zones & Cooling Device Bindings (`/sys/class/thermal/`)

| Zone | Type | Mode | Trips | Bound Cooling Devices |
| --- | --- | :---: | --- | --- |
| `thermal_zone0` | `max170xx_battery` | `enabled` | none | none |
| `thermal_zone1` | `cpucl2-thermal` | `enabled` | `0: 75 °C passive (hyst 2 °C)`, `1: 83 °C passive (5 °C)`, `2: 96 °C passive (5 °C)`, `3: 105 °C hot (5 °C)`, `4: 110 °C critical (2 °C)` | `cdev0 -> cooling_device2` (`cpufreq-cpu6`, `cur=0`, `max=11`, `trip=1`), **`cdev1 -> cooling_device2` (`cpufreq-cpu6`, `cur=0`, `max=11`, `trip=2`)** |
| `thermal_zone2` | `cpucl1-thermal` | `enabled` | `0: 75 °C passive`, `1: 83 °C passive`, `2: 105 °C hot`, `3: 110 °C critical` | `cdev0 -> cooling_device1` (`cpufreq-cpu4`, `cur=0`, `max=8`, `trip=1`) |
| `thermal_zone3` | `cpucl0-thermal` | `enabled` | `0: 75 °C passive`, `1: 80 °C passive`, `2: 105 °C hot`, `3: 110 °C critical` | `cdev0 -> cooling_device0` (`cpufreq-cpu0`, `cur=0`, `max=12`, `trip=1`) |
| `thermal_zone4` | `g3d-thermal` | `enabled` | `0: 88 °C passive (hyst 5 °C)`, `1: 100 °C hot (5 °C)`, `2: 110 °C critical (2 °C)` | **`cdev0 -> cooling_device3` (`devfreq-18500000.gpu`, `cur=0`, `max=5`, `trip=0`)** |
| `thermal_zone5` | `isp-thermal` | `enabled` | `0: 100 °C hot`, `1: 110 °C critical` | none |

Active `cpufreq` caps (unchanged from #21): `policy0` `442–1300 MHz` (`mb007-cpu-cap`), `policy4` `507–1508 MHz`, `policy6` `520–1664 MHz` (`schedutil`).

---

## 2. GPU Renderer Proof (`kmscube` & Offscreen EGL)

- **`glmark2-es2`**: **not-measured** (not installed on device).
- **`kmscube -D /dev/dri/card0 -c 5`** (measured):
  ```text
  EGL information:
    version: "1.5"
    vendor: "Mesa Project"
  OpenGL ES 2.x information:
    version: "OpenGL ES 3.1 Mesa 26.2.6"
    shading language version: "OpenGL ES GLSL ES 3.10"
    vendor: "Mesa"
    renderer: "Mali-G76 MC12 (Panfrost)"
  failed to set mode: Permission denied
  rc=243
  ```
  `kmscube` now initializes hardware **`Mali-G76 MC12 (Panfrost)`** (replacing the previous `llvmpipe (LLVM 23.1.4, 128 bits)` fallback), then fails only at KMS modeset because the active Phosh compositor (`phoc`) holds DRM master on `/dev/dri/card0`. `kmscube -D /dev/dri/card1 -c 5` (`Not supported`, `rc=255`) and `kmscube -D /dev/dri/renderD128 -x -c 5` (`drmModeGetResources failed: Permission denied`, `rc=255`) cannot bypass legacy DRM modeset discovery; therefore interactive modeset `kmscube` 60 s frame rendering is **not-measured** while `phoc` is active.
- **Offscreen `EGL_PLATFORM_SURFACELESS_MESA` on `Mali-G76 MC12 (Panfrost)`** (measured):
  - Initialized `EGL 1.5` (`Mesa Project`), `GL_VENDOR = Mesa`, `GL_RENDERER = Mali-G76 MC12 (Panfrost)`, `GL_VERSION = OpenGL ES 3.1 Mesa 26.2.6` with a `1024×1024` `GL_RGBA8` FBO and highp fractal fragment shader (`glFinish()` per frame).
  - Pre-run 3 s smoke test (`05:54:00Z`): `151 frames in 3.00 s (50.3 fps)`, `devfreq` scaled `156 -> 433 MHz`, `panfrost-job` IRQs `2697 -> 3001 (+304)`, `g3d-thermal` `35.0 -> 40.0 °C`.

---

## 3. 10-Minute Load Curve & `cpucl2` Verification (Checks 5–7)

- **Window:** `2026-12-01 05:54:52Z – 06:04:52Z` (`600 s`, `n = 61` samples at 10 s interval, `boot_id = b04d3932`).
- **Tools:** `stress-ng` is not installed (**not-measured**); per protocol, `cpucl2` load used two arithmetic busy-loop shells explicitly pinned with `taskset -c 6` and `taskset -c 7` (`Cpus_allowed_list: 6-7` verified). GPU load used the offscreen `EGL_PLATFORM_SURFACELESS_MESA` Panfrost shader workload (128 fragment loop iterations per pixel on `1024×1024` FBO).
- **Power state:** USB power attached, `max170xx_battery` `99 %` / `Full` / `4.335 V` / `29.5 °C` flat.

### 3.1 Per-Phase Summary

| Phase | Window (`t`, `n`) | Workload | `g3d` Min..Max (Mean) | `cpucl2` Min..Max | `cpucl1` / `cpucl0` / `isp` Max | GPU `cur_freq` (MHz) | `policy6` (MHz) | `cdev0..3` Max | `panfrost-job` IRQs (Start → End / Δ) |
| --- | --- | --- | ---: | ---: | ---: | :---: | :---: | :---: | ---: |
| A: `idle_pre` | `0..20 s` (3) | Idle baseline | `34.0..35.0 °C` (`34.7`) | `35.0..36.0 °C` | `35 / 35 / 35 °C` | `156` | `520` | `0/0/0/0` | `3003 → 3003` (`+0`) |
| B: `gpu_only` | `30..140 s` (12) | Offscreen Mali-G76 (`120 s`) | `34.0..48.0 °C` (`45.6`) | `35.0..46.0 °C` | `46 / 45 / 45 °C` | `156 → 433` | `520` | `0/0/0/0` | `3003 → 9381`¹ (`+6378`) |
| C: `cooldown_1` | `150..200 s` (6) | Idle cooldown (`60 s`) | `36.0..47.0 °C` (`38.7`) | `37.0..46.0 °C` | `45 / 44 / 45 °C` | `433 → 156` | `520` | `0/0/0/0` | `9381 → 9381` (`+0`) |
| D: `cpucl2_only` | `210..260 s` (6) | 2× busy-loop `taskset -c 6,7` (`60 s`) | `35.0..45.0 °C` (`42.3`) | `36.0..55.0 °C` | `50 / 51 / 46 °C` | `156` | `819 → 1664` | `0/0/0/0` | `9381 → 9381` (`+0`) |
| E: `gpu_plus_cpucl2` | `270..440 s` (18) | Offscreen Mali-G76 + 2× `cpu6,7` (`180 s`) | `45.0..65.0 °C` (`60.4`) | `55.0..74.0 °C` | `68 / 67 / 62 °C` | `156 → 433` | `1040 → 1664` | `0/0/0/0` | `9381 → 18925`¹ (`+9544`) |
| F: `cooldown_2` | `450..600 s` (16) | Post-load cooldown (`150 s`) | `37.0..65.0 °C` (`42.1`) | `38.0..75.0 °C` | `69 / 69 / 64 °C` | `260`² | `520` | `0/0/0/0` | `18925 → 18925` (`+0`) |

¹ Final job batch from Phase B (`+533` IRQs) and Phase E (`+525` IRQs) landed right at the `t = 150 s` and `t = 450 s` boundary samples as the workers stopped.
² After Phase E stopped, `devfreq` stepped `433 -> 260 MHz` just before Panfrost entered runtime PM suspend (`power/runtime_status = suspended`), parking `cur_freq` at `260 MHz` with `trans_stat` time frozen (`600 ms` total at `260 MHz`).

### 3.2 Selected Time-Series Milestones (10 s Telemetry)

| `t` (s) | UTC | Phase | `cpucl2` | `cpucl1` | `cpucl0` | `g3d` | `isp` | `gpu_cur` (MHz) | `pol6` (MHz) | `cdev0/1/2/3` | `panfrost-job` IRQ | `load1` |
| ---: | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | :---: | ---: | ---: |
| 0 | `05:54:52Z` | `idle_pre` | 36.0 °C | 35.0 °C | 35.0 °C | 34.0 °C | 35.0 °C | 156 | 520 | `0/0/0/0` | 3003 | 0.20 |
| 30 | `05:55:22Z` | `gpu_only` | 35.0 °C | 34.0 °C | 34.0 °C | 34.0 °C | 35.0 °C | 156 | 520 | `0/0/0/0` | 3003 | 0.26 |
| 40 | `05:55:32Z` | `gpu_only` | 42.0 °C | 44.0 °C | 43.0 °C | 44.0 °C | 41.0 °C | 433 | 520 | `0/0/0/0` | 3530 | 0.22 |
| 90 | `05:56:22Z` | `gpu_only` | 44.0 °C | 44.0 °C | 43.0 °C | 47.0 °C | 45.0 °C | 433 | 520 | `0/0/0/0` | 6162 | 0.23 |
| 140 | `05:57:12Z` | `gpu_only` | 45.0 °C | 45.0 °C | 44.0 °C | **48.0 °C** | 45.0 °C | 433 | 520 | `0/0/0/0` | 8848 | 0.23 |
| 160 | `05:57:32Z` | `cooldown_1` | 41.0 °C | 39.0 °C | 39.0 °C | 39.0 °C | 40.0 °C | 156 | 520 | `0/0/0/0` | 9381 | 0.26 |
| 200 | `05:58:12Z` | `cooldown_1` | 37.0 °C | 35.0 °C | 35.0 °C | 36.0 °C | 36.0 °C | 156 | 520 | `0/0/0/0` | 9381 | 0.23 |
| 230 | `05:58:42Z` | `cpucl2_only` | **55.0 °C** | 50.0 °C | 51.0 °C | 44.0 °C | 45.0 °C | 156 | 1664 | `0/0/0/0` | 9381 | 1.01 |
| 260 | `05:59:12Z` | `cpucl2_only` | 55.0 °C | 48.0 °C | 48.0 °C | 45.0 °C | 46.0 °C | 156 | 1664 | `0/0/0/0` | 9381 | 1.40 |
| 280 | `05:59:32Z` | `gpu_plus_cpucl2` | 61.0 °C | 55.0 °C | 55.0 °C | 55.0 °C | 52.0 °C | 433 | 1664 | `0/0/0/0` | 9856 | 1.53 |
| 330 | `06:00:22Z` | `gpu_plus_cpucl2` | 67.0 °C | 60.0 °C | 59.0 °C | 61.0 °C | 58.0 °C | 433 | 1664 | `0/0/0/0` | 12542 | 2.03 |
| 390 | `06:01:22Z` | `gpu_plus_cpucl2` | 69.0 °C | 62.0 °C | 61.0 °C | 63.0 °C | 60.0 °C | 433 | 1664 | `0/0/0/0` | 15768 | 2.05 |
| 440 | `06:02:12Z` | `gpu_plus_cpucl2` | 74.0 °C | 68.0 °C | 67.0 °C | **65.0 °C** | 62.0 °C | 433 | 1664 | `0/0/0/0` | 18400 | 2.65 |
| 450 | `06:02:22Z` | `cooldown_2` | **75.0 °C** | 69.0 °C | 69.0 °C | **65.0 °C** | 64.0 °C | 260 | 520 | `0/0/0/0` | 18925 | 3.26 |
| 500 | `06:03:12Z` | `cooldown_2` | 44.0 °C | 44.0 °C | 43.0 °C | 42.0 °C | 42.0 °C | 260 | 520 | `0/0/0/0` | 18925 | 1.85 |
| 600 | `06:04:52Z` | `cooldown_2` | 38.0 °C | 37.0 °C | 37.0 °C | 37.0 °C | 38.0 °C | 260 | 520 | `0/0/0/0` | 18925 | 0.70 |

### 3.3 `devfreq` `trans_stat` Delta (`05:54:52Z → 06:04:52Z`)

| OPP (MHz) | Time Before (ms) | Time After (ms) | Delta (ms) |
| ---: | ---: | ---: | ---: |
| 156 | 3372 | 3504 | `+132` |
| 200 | 504 | 504 | `+0` |
| 260 | 560 | 600 | `+40` |
| 325 | 560 | 560 | `+0` |
| 377 | 292 | 292 | `+0` |
| **433** | **3432** | **302392** | **`+298,960`** |
| **Total transitions** | **24** | **28** | **`+4`** |

### 3.4 Issue #21 / #44 Thermal Comparison (`g3d-thermal` vs. `61 °C` Baseline)

- **#21 baseline (`7.2.0-rc2-g8f9b0d4369ad`, 30-min all-8-core CPU+RAM, GPU idle):** `g3d-thermal` max = **`61.0 °C`** (`+27.0 °C` purely from SoC coupling).
- **This run (`7.2.0-rc2-ge97e23f1b232`, `433 MHz` hardware Mali-G76):**
  - Standalone GPU (`120 s`): `g3d-thermal` max = **`48.0 °C`** (`40.0 °C` below the `88 °C` passive trip).
  - Combined GPU (`433 MHz`) + `cpucl2` (`1664 MHz`, `180 s`): `g3d-thermal` max = **`65.0 °C`** (`+4.0 °C` over the #21 `61.0 °C` CPU-only stand, still `23.0 °C` below the `88 °C` passive trip).
- **Cooling-state actuation (`cur_state > 0`):** **not exercised** — all cooling states stayed `0` across all 61 samples (`cdev2` within `0..11`, `cdev3` within `0..5`) because capped OPPs did not push `cpucl2` to `83 / 96 °C` or `g3d` to `88 °C`.
- **GPU OPPs > 433 MHz:** intentionally kept disabled; combined all-8-core CPU + sustained GPU thermal envelope (to reach `88 °C` passive cooling) remains **not-measured**.

---

## 4. 10-Minute Stability, Touch, and WLAN Verification (Check 8)

| Criterion | Result | Evidence |
| --- | :---: | --- |
| New `dmesg` oops / `WARN` / `BUG:` / GPU fault / `devfreq` throttle error | **0** | `dmesg` lines `900 -> 980` during 10-min run (`+80` lines): 100 % routine `s10cp: 'irq 0x81' -> 0` modem heartbeats; full boot `dmesg` has 0 error signatures |
| Fatal userspace signals (`SIGSEGV`/`SIGILL`/`SIGABRT`/`SIGTRAP`) | **0** | `journalctl --since "2026-12-01 05:54:50"` contains only routine `mb007-telemetry` snapshots |
| `boot_id` unchanged / `phoc` + `phosh` alive | **PASS** | `b04d3932-...` unchanged; `phoc` (PID 4705) and `phosh` (PID 4836) running uninterrupted |
| `/sys/fs/pstore/` | **not-measured** | Unprivileged read denied (`Permission denied`) |
| Touch (`s6sy761`) | **OK (driver/IRQ)** | `/dev/input/event2` (`input2`, `s6sy761`) present; IRQ 130 `s6sy761_irq` count `17 -> 18`, 0 I2C/touch errors. Physical finger input during this automated check: **not-measured** |
| WLAN (`wlan0`, `brcmfmac`) | **OK** | BCM4375/5 FW `18.41.117`, `UP,LOWER_UP` on 5620 MHz (`-68 dBm`, RX `3508 -> 7857` pkts, TX `1850 -> 3315` pkts), 0 errors |

---

## 5. Stop Point & Items Explicitly Not Measured

- **Stop point:** All Issue #108 boot-check criteria (1–8) verified read-only on `7.2.0-rc2-ge97e23f1b232`; no kernel build, no reboot, no `/boot` or kernel-parameter changes, no audio test, no GPU OPP > 433 MHz changes, no SSP dock.
- **Explicitly not-measured:**
  - `glmark2-es2` (not installed).
  - Interactive modeset `kmscube` 60 s rendering (`phoc` holds DRM master on `/dev/dri/card0`; renderer string `Mali-G76 MC12 (Panfrost)` was verified by `kmscube` before modeset `EACCES`, and GPU load was measured via offscreen `EGL_PLATFORM_SURFACELESS_MESA`).
  - `stress-ng` (not installed; replaced by two `taskset -c 6,7` busy-loop shells per protocol).
  - Active thermal cooling transitions `cur_state > 0` on `cooling_device2` (`83 / 96 °C`) and `cooling_device3` (`88 °C`) — temperatures stayed below passive cooling trips (`cpucl2` max `75 °C`, `g3d` max `65 °C`).
  - GPU OPPs > 433 MHz and combined all-8-core CPU + GPU long-duration stress.
  - Physical touch interaction during the 10-min run and `/sys/fs/pstore/` (permission denied as unprivileged user).
