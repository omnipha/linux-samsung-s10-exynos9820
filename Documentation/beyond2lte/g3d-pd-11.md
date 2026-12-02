# Issue #11 — Exynos 9820 G3D Power Domain (`samsung,exynos9820-g3d-pd`)

Status: **hardened after 2026-12-02 one-shot failure on `7.2.0-rc2-g22a55868e6db` (§8) — `GENPD_FLAG_ALWAYS_ON` safe default (`allow_power_off=N`) + full error-path restoration (`CMU_G3D`/QCH/PMU/DTZPC) + unconditional `power_on` gate/mux restoration; compile/checkpatch-verified (`LLVM=1 W=1`), re-measurement pending Coordinator one-shot boot (§9)**.

## 8. One-Shot Verdict 2026-12-02 (Measured on `7.2.0-rc2-g22a55868e6db`)

Coordinator measurement, one-shot `g22a55868e6db` (origin/main `8e21a9fd6`), booted `14:58:18 UTC`, `/usr/local/sbin/s10-g3d-pd-measure.sh` (10 idle→render→idle cycles, `/root/g3d-pd-11/g3d-pd-11.log`):

1. **Probe OK:** `exynos9820-g3d-pd 18400000.power-domain: registered G3D power domain (boot state=on, outer=0x1 embedded=0x1)`, panfrost probes Mali-G76 MC12, renderer starts (`Mali-G76 MC12 (Panfrost)`, rc=0).
2. **First `power_off` at `late_initcall_sync` (~11.8 s) FAILS:** `failed to power off G3D domain: -110` — the PMU `0x2104`/`0x2384` status bits never clear after the gates are closed; repeated at every runtime suspend (18x by 15:15 UTC). The QCH/gate close itself did not fault (no SError), but the domain does not lose power.
3. **GPU dead after the first failed power-off:** every wake -> `power_on` runs, panfrost re-resumes, then each submitted job times out (`gpu sched timeout ... Soft-stop failed`, `gpu soft reset timed out`, `gpu hard reset timed out`, `error powering up gpu L2/shader/tiler`). `panfrost` job IRQ count stays **0 across all 10 cycles** (`irq_delta=0`), so **no job has completed since boot**; render rc=0 comes from the renderer surviving without job completions. genpd reports `G3D on / 18500000.gpu active` (state lies; the PMU handshake silently failed).
4. **Devfreq still switches OPPs** (`156 -> 377/200 MHz` seen), no ACPM IPC errors, 0 dtzpc SMC failures logged, `0 oops/BUG/panic/external abort`, `boot_id` unchanged — the failure is contained to the G3D domain handshake + Mali job execution.
5. **Done-when of issue #11 NOT met** (domain must read off at PMU `0x2104`/`0x2384`, the GPU must run again after wake, 10 clean cycles). Next step: fix the power-off/power-on sequence (candidate causes: missing/wrong CMU save order before gate close — the vendor pmucal does a SAVE of `CMU_G3D` before OFF, and/or `G3D_SWITCH` mux must be parked to `OSCCLK`/dividers gated before `0x2100` clear; then re-measure on the next one-shot).

## 1. Context & Provenance

On `origin/main` (`3969846cd`), `arch/arm64/boot/dts/exynos/exynos9820.dtsi` left `pd_embedded_g3d` (`0x15862100`, `samsung,exynos9820-pd`) `status = "disabled"` because the generic Exynos PM-domain driver (`drivers/pmdomain/samsung/exynos-pm-domains.c`) only toggles the single PMU bit (`0x2100`) and omits Samsung's outer/embedded G3D power sequence, EL3 DTZPC unlock SMC, and `CMU_G3D` clock restoration. Keeping the bootloader state allowed Panfrost (`Mali-G76 MC12`, `devfreq` `156–433 MHz`) to run with 0 faults (see [panfrost-cpucl2-boot-check-108.md](panfrost-cpucl2-boot-check-108.md)), but prevented GPU runtime power gating.

This patchset ports `drivers/soc/samsung/exynos9820-g3d.c` and `Documentation/devicetree/bindings/power/samsung,exynos9820-g3d-pd.yaml` from orphan commit `796981b62241` of `EithanAsulin/exynos-9825-mainline-linux` (GPL-2.0-only; sequences derived from Samsung SM-N975F OSS `pmucal`/`cmucal` tables) and adapts them to this Exynos 9820 tree.

### Key Adaptations Over Reference `796981b6`

| Area | Reference `796981b6` | Port in This Tree |
| --- | --- | --- |
| PMU regmap lookup | `syscon_regmap_lookup_by_phandle()` | `exynos_get_pmu_regmap_by_phandle()` — synchronizes with `exynos-pmu` probe (`-EPROBE_DEFER`) and shares the raw-spinlock MMIO regmap (`0x15860000..0x1586ffff`, covering atomic-set alias `0x2120 \| 0xc000 = 0xe120`). |
| `PLL_G3D` mapping | `ioremap()`/`iounmap()` on every `power_on()` | Mapped once at probe via `devm_ioremap(dev, 0x1a240000, SZ_4K)`. |
| Boot state / runtime PM | Set `GENPD_FLAG_ALWAYS_ON` and forced `power_on()` in `probe()` | Reads `PMU_G3D_STATUS` (`0x2384`) and `PMU_EMBEDDED_G3D_STATUS` (`0x2104`) at probe, passes `!is_on` to `pm_genpd_init()`, preserves bootloader state without blind power-cycling, and allows real genpd runtime PM `power_off`/`power_on`. |
| Rollback on embedded PMU or SMC failure | Jumped to `exynos9820_g3d_pd_power_off()`, which immediately read/wrote `CMU_G3D` (`0x1840303c`/`0x18402000..0x205c`) even when DTZPC unlock failed | Split `exynos9820_g3d_pmu_power_off()` (PMU-only) from `exynos9820_g3d_pd_power_off()` (CMU + PMU). Pre-DTZPC failures roll back PMU only and never touch locked/unpowered `CMU_G3D`. |
| `remove()` safety | Unconditionally called `power_off()` (touching `CMU_G3D` even if already off) | Guards `power_off()` with `pd->genpd.status == GENPD_STATE_ON`. |
| Runtime-PM logging & error API | `dev_err_probe()` inside `cmu_setup()` + 4× `pr_info()` per `power_on()` | `dev_err()` in `cmu_setup()`; per-cycle register dumps demoted to `dev_dbg()` so 50 ms Panfrost autosuspend does not flood `dmesg`; single `dev_info()` at probe. |
| `cmu_g3d` DT node (`0x18400000`) | Absent in `exynos9825.dtsi` | Disabled (`status = "disabled"`) in `exynos9820.dtsi`: `clk-exynos9820.c` registers zero clocks under `cmu_g3d` (only `0x0800` auto-gating + a `syscore` suspend hook that would fault if G3D is off). `pd_embedded_g3d` owns `0x18400000` cleanly without unit-address overlap. |

## 2. Boot Path & First `power_off`

1. **Bootloader handoff:** The stock bootloader leaves both outer G3D (`PMU 0x2384 bit 0 = 1`) and embedded G3D (`PMU 0x2104 bit 0 = 1`) powered on, DTZPC unlocked, and `CMU_G3D` running.
2. **Driver probe (`exynos9820-g3d-pd`, built-in `CONFIG_EXYNOS9820_G3D_PD=y`):**
   - Reads `0x2384` and `0x2104`. Because both read `1`, `pm_genpd_init(&pd->genpd, NULL, false)` registers `G3D` in `GENPD_STATE_ON` without touching PMU or `CMU_G3D` registers.
   - Logs one line: `registered G3D power domain (boot state=on, outer=0x..., embedded=0x...)`.
   - The domain stays on while `acpm_ipc` initializes (`assigned-clocks` sets `G3D = 156 MHz`).
3. **First `power_off` — `CONFIG_DRM_PANFROST=m` interaction:**
   - Because `panfrost` is a loadable module (`CONFIG_DRM_PANFROST=m` in `beyond2lte_defconfig`), `18500000.gpu` is **not** attached to `pd_embedded_g3d` yet when `genpd_power_off_unused()` runs at `late_initcall_sync`.
   - Unless `pd_ignore_unused` is set on the kernel command line, the **first `power_off`** therefore happens at `late_initcall_sync` (before userspace loads `panfrost.ko`):
     1. Clears `QCH_ENABLE` (`BIT(2)`) in `CMU_QCH_BUSIF_HPMG3D` (`0x1840303c`).
     2. Clears `GATE_MANUAL | GATE_ENABLE` (`BIT(20) | BIT(21)`) across all 23 `CMU_G3D` gates (`0x18402000..0x1840205c`), followed by `wmb()`.
     3. Clears bit 0 of `PMU_EMBEDDED_G3D_CONFIGURATION` (`0x2100`), polls `PMU_EMBEDDED_G3D_STATUS` (`0x2104`) until bit 0 is `0` (10 ms timeout), then sleeps `130–160 µs`.
     4. Clears bit 0 of `PMU_G3D_CONFIGURATION` (`0x2380`), polls `PMU_G3D_STATUS` (`0x2384`) until bit 0 is `0` (10 ms timeout).
   - When userspace subsequently loads `panfrost.ko`, `platform_probe()` calls `dev_pm_domain_attach(_dev, PD_FLAG_ATTACH_POWER_ON | PD_FLAG_DETACH_POWER_OFF)`, which triggers the **first `power_on`** before `panfrost_probe()` runs.
   - After `panfrost_probe()` completes, `18500000.gpu` stays powered on until Panfrost's `50 ms` autosuspend timer expires during idle, triggering runtime-PM `power_off`.

## 3. EL3 DTZPC SMC (`0x82000410`) & Failure Fallback

During `exynos9820_g3d_pd_power_on()`:
1. `PLL_G3D` in `CMU_TOP` (`0x1a240000`): writes `0x30000003` to `PLL_CON2_PLL_G3D` (`0x148`) and sets `BIT(4)` in `PLL_CON0_PLL_G3D` (`0x140`).
2. Outer G3D off check (`0x2380 -> 0`, poll `0x2384 == 0`), atomic set `PMU_EMBEDDED_G3D_OUT` (`0x2120 | 0xc000 = 0xe120 <- BIT(1)`), `250–300 µs` delay, outer G3D on (`0x2380 -> 1`, poll `0x2384 == 1`), `250–300 µs` delay.
3. Embedded G3D on (`0x2100 -> 1`, poll `0x2104 == 1`).
4. EL3 SMC: `arm_smccc_smc(0x82000410, 1, 0x18410204, 2, 0, 0, 0, 0, &res)`.
5. `CMU_G3D` setup (`0x18400000`): opens all 23 leaf gates (`GATE_MANUAL | GATE_ENABLE`), switches `CMU_MUX_G3D_SWITCH_USER` (`0x0140`), `CMU_MUX_CLK_G3D_BUSD` (`0x1000`), and `CMU_MUX_EMBEDDED_G3D_USER` (`0x0100`) with busy-bit polling (`BIT(7)` for user muxes, `BIT(16)` for `BUSD`).

### SMC-Failure Fallback Behavior

- If `res.a0 != 0` (for example `SMCCC_RET_NOT_SUPPORTED` or an EL3 security rejection on SM-G975F BL31), the driver logs `DTZPC unlock SMC failed (0x%lx), rolling back PMU only`, **skips `CMU_G3D` completely** (avoiding an immediate TZPC SError/synchronous external abort on `0x18400000`), runs `exynos9820_g3d_pmu_power_off()` to drop embedded and outer G3D cleanly, and returns `-EIO`.
- `genpd` propagates `-EIO` to `platform_probe()` (preventing `panfrost_probe()` from touching `0x18500000`) or to `pm_runtime_get_sync()` on wake.
- `gpu@18500000` retains `samsung,pmu-syscon = <&pmu_system_controller 0x2104>`, so `panfrost_check_pmu_power()` remains active as an independent verification gate before Mali MMIO access.

## 4. Relationship to `panfrost`, `devfreq`, and ACPM DVFS

- On `beyond2lte`, `gpu@18500000` uses `clocks = <&acpm_ipc EXYNOS9820_CLK_ACPM_DVFS_G3D>` (`156/200/260/325/377/433 MHz`, `simple_ondemand`, `50 ms` polling), whereas `796981b6` used a dummy fixed clock.
- **Suspend order:** `panfrost_device_runtime_suspend()` calls `panfrost_devfreq_suspend()`, suspends job/MMU/GPU IRQs, and calls `panfrost_gpu_power_off()` *before* genpd runs `exynos9820_g3d_pd_power_off()`. Thus `devfreq` stops issuing ACPM `FREQ_REQ` messages while G3D is off.
- **Resume order:** genpd runs `exynos9820_g3d_pd_power_on()` *before* `panfrost_device_runtime_resume()`. Because `exynos9820_g3d_cmu_setup()` routes the GPU core clock from `G3D_SWITCH` (`PLL_SHARED2`), Mali registers (`0x18500000`) are clocked immediately when `panfrost_device_reset()` soft-resets the GPU, powers on shader/tiler/L2 cores, resets the MMU, and re-enables interrupts. `panfrost_devfreq_resume()` then restarts devfreq polling.
- **Cached ACPM clock-rate caveat (must be observed during one-shot):** `drivers/clk/samsung/clk-acpm.c` caches `aclk->rate` in software (`exynos9820_clk_recalc_rate()` returns the cached value and CCF skips `set_rate()` when target == cached rate). Immediately after power-on, hardware runs on `G3D_SWITCH` until `devfreq` transitions to a *different* OPP (e.g. `156 -> 433 MHz` under load), which issues a fresh ACPM `FREQ_REQ`. Whether ACPM cleanly switches from `G3D_SWITCH` back to `PLL_G3D` (and reprograms the G3D buck rail) after a full G3D power cycle is **not-measured** until the Coordinator's one-shot run.

## 5. Measured Failure on `7.2.0-rc2-g22a55868e6db` (2026-12-02) & Hardening Design

### 5.1 Observed Failure (`/root/g3d-pd-11/g3d-pd-11.log`)

On one-shot boot `7.2.0-rc2-g22a55868e6db` (`boot_id=6334f62f-2aa1-42f0-a20c-27f2ee651456`):

- `0.125699s`: `exynos9820-g3d-pd` probed (`boot state=on, outer=0x1 embedded=0x1`).
- `1.727730s`: `PM: genpd: Disabling unused power domains` powered G3D off without error before `panfrost.ko` loaded.
- `2.250380s–2.314559s`: `panfrost` probed cleanly (`mali-g76 id 0x7211`, `156 MHz`, `dtzpc_smc_failed: 0`).
- `11.806631s–11.820799s`: on the first runtime suspend after compositor startup, `panfrost_gpu_power_off()` timed out on `shader`/`tiler`/`l2` power transitions (`11.806–11.810s`), followed 10 ms later by `exynos9820-g3d-pd 18400000.power-domain: failed to power off G3D domain: -110` (`-ETIMEDOUT` in `PMU_EMBEDDED_G3D_STATUS`).
- Because `exynos9820_g3d_pd_power_off()` had already cleared `QCH_ENABLE` (`CMU_QCH_BUSIF_HPMG3D`) and closed all 23 `CMU_G3D` leaf gates before polling the PMU, returning `-110` left `genpd` in `GENPD_STATE_ON` while all `CMU_G3D` clocks remained gated off. `genpd` therefore skipped `power_on()` on all subsequent wakes.
- The `-110` error repeated 18 times; every subsequent GPU job timed out (`gpu sched timeout`, `Soft-stop failed`, `gpu soft/hard reset timed out`, `error powering up gpu L2/shader/tiler`), `/usr/local/sbin/s10-g3d-pd-measure.sh` recorded `irq_delta=0` across all 10 cycles, and `s10-g3d-render` collapsed to `0.8–0.9 fps` (vs `50.3 fps` on `7.2.0-rc2-ge97e23f1b232`).

### 5.2 Chosen Order & Hardening in `exynos9820-g3d.c`

1. **Vendor pre-power-off order kept (`CMU_QCH_BUSIF_HPMG3D` + `CMU_G3D` gates before PMU drop), with full error-path recovery:**
   - `CMU_G3D` (`0x18400000`) lives inside the G3D power domain; touching its registers *after* a successful PMU power-off would risk an SError/external abort. Keeping the SM-N975F `pmucal`/`cmucal` pre-power-off order (disable `QCH_ENABLE` and close `CMU_G3D` gates before `exynos9820_g3d_pmu_power_off()`) avoids post-off MMIO to a powered-down block.
   - To guarantee a failed PMU power-off can never leave the GPU without clocks, `exynos9820_g3d_pd_power_off()` saves `CMU_QCH_BUSIF_HPMG3D`, and on any `exynos9820_g3d_pmu_power_off()` error calls `exynos9820_g3d_power_on_hw(pd, false)` and restores `CMU_QCH_BUSIF_HPMG3D` before returning the error to `genpd`. This re-enables `PLL_G3D`, restores `PMU_G3D_CONFIGURATION` and `PMU_EMBEDDED_G3D_CONFIGURATION` without forcing an outer off-cycle, unlocks DTZPC, and re-opens all 23 `CMU_G3D` gates and muxes.
2. **Unconditional `power_on` gate/mux restoration & non-recursive rollback:**
   - `exynos9820_g3d_pmu_power_on()` reads `PMU_G3D_STATUS` and `PMU_EMBEDDED_G3D_STATUS` and only runs the outer off->on pulse when the outer domain is actually off, avoiding a destructive outer off-transition if PMU already reports ON.
   - `exynos9820_g3d_power_on_hw()` unconditionally calls `exynos9820_g3d_cmu_setup(pd)` even when PMU already reports the domain ON, so gates/muxes are always restored. `cmu_setup()` rollback closes gates and calls `exynos9820_g3d_pmu_power_off()` directly rather than recursing into `exynos9820_g3d_pd_power_off()`.
3. **Conservative `GENPD_FLAG_ALWAYS_ON` default (`allow_power_off=N`):**
   - Because hardware `power_off` after active Panfrost + ACPM DVFS work failed on `beyond2lte` and cannot be proven safe without further one-shot isolation, `allow_power_off` (`exynos9820_g3d.allow_power_off`, default `false`) gates runtime domain power-off.
   - By default (`allow_power_off=false`), `probe()` preserves the bootloader's powered-on state without touching PMU/CMU (or powers the domain on first if booted off) and sets `GENPD_FLAG_ALWAYS_ON`. `panfrost` still performs its own internal GPU runtime PM (`shader`/`tiler`/`L2` off/on) cleanly while `pd_embedded_g3d` stays powered and clocked.
   - Setting `exynos9820_g3d.allow_power_off=1` on a one-shot kernel cmdline opts into real `pd_embedded_g3d` runtime power-off with the error-recovery path active.

## 6. Risk Assessment

1. **Default `always-on` mode (LOW):** Preserves bootloader G3D power state (`GENPD_FLAG_ALWAYS_ON`), matching the known-good `4b1096ac3a6a` / `e97e23f1b232` baseline while keeping `pd_embedded_g3d` attached and `cmu_g3d` syscore suspend disabled.
2. **Experimental `exynos9820_g3d.allow_power_off=1` mode (MEDIUM):** Hardware `power_off` from active Panfrost/ACPM DVFS still needs root-cause isolation (`G3D_SWITCH` vs `PLL_G3D` / ACPM state); however, a timed-out `power_off` now restores PMU, DTZPC, `CMU_G3D`, and `QCH` before returning `-ETIMEDOUT` so the GPU stays alive.
3. **System suspend/resume (`s2idle`/sleep) (NOT MEASURED):** Full system sleep/wake with `pd_embedded_g3d` remains untested.

## 7. Compile, DTB, and Style Verification

Verified on branch `issue-11-g3d-poweroff-fix` (compile check only — no full `Image` build, no install, no reboot, no loader change):

- `PATH="/usr/lib/llvm21/bin:$PATH" make O=out ARCH=arm64 LLVM=1 beyond2lte_defconfig` + `PATH="/usr/lib/llvm21/bin:$PATH" make O=out ARCH=arm64 LLVM=1 W=1 drivers/soc/samsung/` → `drivers/soc/samsung/exynos9820-g3d.o` compiled cleanly, **0 errors, 0 warnings**.
- `scripts/checkpatch.pl --no-tree -f drivers/soc/samsung/exynos9820-g3d.c`: **0 errors, 0 warnings** (621 lines checked).

## 9. Coordinator One-Shot Measurement Criteria (Next Boot)

Run `/usr/local/sbin/s10-g3d-pd-measure.sh` on a one-shot boot (keeping all 3 boot entries and `ramoops` untouched):

### 9.1 Default Safe Mode (`always-on`, standard cmdline)

1. **`dmesg` checks:**
   - Confirm probe line: `exynos9820-g3d-pd 18400000.power-domain: registered G3D power domain (boot state=on, mode=always-on, outer=0x1 embedded=0x1)`.
   - Confirm clean `panfrost 18500000.gpu` probe (`mali-g76 id 0x7211`, `[drm] Initialized panfrost 1.6.0`).
   - Confirm **0** occurrences of: `failed to power off G3D domain`, `shader/tiler/l2 power transition timeout`, `gpu sched timeout`, `Soft-stop failed`, `gpu soft reset timed out`, `gpu hard reset timed out`, `error powering up gpu`, `DTZPC unlock SMC failed`, and `Oops:`/`BUG:`/`Kernel panic`/`external abort`.
2. **`runtime_status` transitions (`/sys/devices/platform/soc@0/18500000.gpu/power/runtime_status`):**
   - Expected across all 10 cycles of `s10-g3d-pd-measure.sh`: `idle_status=suspended` (Panfrost's 50 ms autosuspend powers down internal Mali shader/tiler/L2 cores while `pd_embedded_g3d` remains `GENPD_STATE_ON`), `active` while `s10-g3d-render` runs, and `after_status=suspended` after the 3 s post-render idle wait.
   - Confirm `susp_time` and `act_time` advance monotonically across cycles and `irq_delta > 0` on every cycle.
3. **`devfreq` & render FPS baseline:**
   - Confirm `freq_load` scales above `156000000` (up to `433000000` Hz under sustained load).
   - Confirm `s10-g3d-render` (`1024x1024` RGBA8 FBO, 128-iteration fractal shader on `Mali-G76 MC12 (Panfrost)`) achieves the working GPU baseline of **~50 fps** (reference: `50.3 fps` over 3 s on `7.2.0-rc2-ge97e23f1b232`, compared to `0.8–0.9 fps` when clocks were lost).

### 9.2 Optional Experimental Power-Off Test (`exynos9820_g3d.allow_power_off=1`)

If testing real G3D domain power-off in a separate one-shot boot by appending `exynos9820_g3d.allow_power_off=1`:

- Confirm `mode=runtime-pm` at probe.
- Pass if `failed to power off G3D domain` is `0`, `runtime_status` transitions `suspended <-> active <-> suspended`, `irq_delta > 0`, and `s10-g3d-render` stays near **~50 fps**.
- If PMU power-off still times out (`failed to power off G3D domain: -110, restoring clocks`), confirm there is **no** `failed to restore G3D domain after power-off error`, **no** subsequent `gpu soft/hard reset timed out`, `irq_delta > 0`, and `s10-g3d-render` remains near **~50 fps** (proving the GPU stays alive even on PMU timeout).
