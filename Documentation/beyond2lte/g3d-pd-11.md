# Issue #11 — Exynos 9820 G3D Power Domain (`samsung,exynos9820-g3d-pd`)

Status: **FIXED & VERIFIED (Round 12, PR #185 -> `main` `1439f92d0`)**. Boot-time and runtime post-wake `power_off` both reach `outer=0x0 embedded=0x0 out=0x8` cleanly (`272 us` / `316 us`), and 10/10 idle -> render -> idle cycles pass with `0` faults, `0` DTZPC SMC failures, and `G3D` `off-0` (`Usage=33, Rejected=0` in `pm_genpd`) (§9.14). Earlier history: initial measurement FAILED (§8); round 1 fixed power-off but GPU died on wake (§9.4); round 2 fixed wake via saved CMU (§9.5); rounds 3–11 bounded retries, pinned always-on on `-110`, and diagnosed the post-wake stall on `0x2124` bit 6 (§9.6–§9.13).

## 8. One-Shot Verdict 2026-12-02 (Measured on `7.2.0-rc2-g22a55868e6db`)

Coordinator measurement, one-shot `g22a55868e6db` (origin/main `8e21a9fd6`), booted `14:58:18 UTC`, `/usr/local/sbin/s10-g3d-pd-measure.sh` (10 idle→render→idle cycles, `/root/g3d-pd-11/g3d-pd-11.log`):

1. **Probe OK:** `exynos9820-g3d-pd 18400000.power-domain: registered G3D power domain (boot state=on, outer=0x1 embedded=0x1)`, panfrost probes Mali-G76 MC12, renderer starts (`Mali-G76 MC12 (Panfrost)`, rc=0).
2. **First `power_off` at `late_initcall_sync` (~11.8 s) FAILS:** `failed to power off G3D domain: -110` — the PMU `0x2104`/`0x2384` status bits never clear after the gates are closed; repeated at every runtime suspend (18x by 15:15 UTC). The QCH/gate close itself did not fault (no SError), but the domain does not lose power.
3. **GPU dead after the first failed power-off:** every wake -> `power_on` runs, panfrost re-resumes, then each submitted job times out (`gpu sched timeout ... Soft-stop failed`, `gpu soft reset timed out`, `gpu hard reset timed out`, `error powering up gpu L2/shader/tiler`). `panfrost` job IRQ count stays **0 across all 10 cycles** (`irq_delta=0`), so **no job has completed since boot**; render rc=0 comes from the renderer surviving without job completions. genpd reports `G3D on / 18500000.gpu active` (state lies; the PMU handshake silently failed).
4. **Devfreq still switches OPPs** (`156 -> 377/200 MHz` seen), no ACPM IPC errors, 0 dtzpc SMC failures logged, `0 oops/BUG/panic/external abort`, `boot_id` unchanged — the failure is contained to the G3D domain handshake + Mali job execution.
5. **Done-when of issue #11 NOT met** (domain must read off at PMU `0x2104`/`0x2384`, the GPU must run again after wake, 10 clean cycles). Next step: fix the power-off/power-on sequence (candidate causes: missing/wrong CMU save order before gate close — the vendor pmucal does a SAVE of `CMU_G3D` before OFF, and/or `G3D_SWITCH` mux must be parked to `OSCCLK`/dividers gated before `0x2100` clear; then re-measure on the next one-shot).

## 9. Fix (Unverified on Hardware)

> [!WARNING]
> The changes below on branch `issue-11-g3d-fix` are **compile- and checkpatch-verified only**. No kernel `Image` was built or installed, and live `beyond2lte` hardware behavior remains **unverified** until the Coordinator runs the next one-shot measurement.

### 9.1 Root-Cause Analysis of the §8 Failure

Inspection of `drivers/soc/samsung/exynos9820-g3d.c`, `drivers/clk/samsung/clk-exynos9820.c`, `drivers/clk/samsung/clk-exynos-arm64.c`, and `drivers/pmdomain/core.c` explains both halves of the §8 failure:

1. **Why `PMU_EMBEDDED_G3D_STATUS` (`0x2104`) timed out (`-110` / `-ETIMEDOUT`):**
   - **Unparked `CMU_G3D` muxes & missing CMU SAVE/RESTORE:** `exynos9820_g3d_pd_power_off()` never saved `CMU_G3D` state (`0x0800` `CMU_G3D_CONTROLLER_OPTION`, dividers `0x1800`/`0x1804`, `0x303c` QCH, gates) and never parked the 4 `CMU_G3D` clock muxes (`0x0100` `CMU_MUX_EMBEDDED_G3D_USER`, `0x0120` `CMU_MUX_G3D_BUS_USER`, `0x0140` `CMU_MUX_G3D_SWITCH_USER`, `0x1000` `CMU_MUX_CLK_G3D_BUSD`) back onto always-on `OSCCLK` (`0`) before PMU power-off.
   - **Premature closure of infrastructure gates & `QCH_ENABLE`, plus clearing `GATE_MANUAL` (`BIT(20)`):** Before writing `PMU_EMBEDDED_G3D_CONFIGURATION = 0`, `power_off()` cleared `QCH_ENABLE` (`BIT(2)`) on `CMU_QCH_BUSIF_HPMG3D` (`0x303c`) and cleared `GATE_MANUAL | GATE_ENABLE` (`BIT(20) | BIT(21)`) on all 23 `CMU_G3D` gates (`0x2000..0x205c`), including `CMU_GATE_G3D_CMU_G3D_PCLK` (`0x2000`), `CMU_GATE_RSTNSYNC_G3D_OSCCLK` (`0x200c`), `CMU_GATE_LHM_AXI_G3DSFR` (`0x2044`), `CMU_GATE_LHM_AXI_P_G3D` (`0x2048`), `CMU_GATE_LHS_AXI_G3DSFR` (`0x204c`), `CMU_GATE_RSTNSYNC_G3D_BUSP` (`0x2050`), and `CMU_GATE_XIU_P_G3D` (`0x205c`). Per `clk-exynos9820.c` (`g3d_cmu_info.auto_clock_gate = true`, `.option_offset = 0x0800`) and `clk-exynos-arm64.c`, `CMU_G3D` uses `CMU_OPT_GLOBAL_EN_AUTO_GATING` (`OPT_EN_PWR_MANAGEMENT | OPT_EN_AUTO_GATING | ...`) in `0x0800` for HWACG and PMU LPI/CLKSTOP handshaking (with `GATE_MANUAL` acting as the manual override). Killing the AXI LHM/LHS bridges, CMU PCLK, OSCCLK reset sync, and `QCH_ENABLE` before PMU power-off starved the PMU CLKSTOP/LPI handshake so `0x2104` never cleared.
   - **PMU sequence order & timing:** Embedded-then-outer off (`0x2100` -> `0x2380`) is the correct inverse of outer-then-embedded on (`0x2380` -> `0x2100`) and vendor `exynos_pd_tz_restore()` (`SMC_CMD_PREPARE_PD_ONOFF`, `0x82000410`); `POLL_TIMEOUT_US` was raised from `10 ms` to `100 ms` (`100000` µs) and inter-domain delay set to `150–200 µs` (`usleep_range(150, 200)`).
   - **Early `power_off()` timing:** Because `panfrost` is `=m`, `genpd_power_off_unused()` (`late_initcall_sync`) or first Panfrost runtime suspend triggers `power_off()`; the failure was caused by the broken gate/mux teardown order before `0x2100 = 0`, not by `genpd_power_off_unused()` itself.
2. **Why the GPU died permanently after the first failed `power_off()`:**
   - In `drivers/pmdomain/core.c` (`genpd_power_off()`), when `genpd->power_off()` returns `-ETIMEDOUT` (`-110`), `genpd` aborts before setting `genpd->status = GENPD_STATE_OFF` — so `genpd->status` stays `GENPD_STATE_ON`.
   - Consequently, every later wake calls `genpd_power_on()`, sees `genpd_status_on(genpd) == true`, and **returns `0` without ever calling `exynos9820_g3d_pd_power_on()`**. Meanwhile `exynos9820_g3d_pd_power_off()` had left `CMU_QCH_BUSIF_HPMG3D`, all 23 `CMU_G3D` gates (including `CMU_GATE_GPU_CLK`), and `PMU_EMBEDDED_G3D_CONFIGURATION` (`0x2100`) cleared to `0`, leaving Mali completely unclocked while `genpd` reported it active (`irq_delta=0`, soft/hard reset timeouts).

### 9.2 Implemented Changes (`drivers/soc/samsung/exynos9820-g3d.c`)

1. **CMU save, safe `OSCCLK` mux parking, and HWACG handoff on `power_off()`:**
   - `exynos9820_g3d_cmu_save()` saves `CMU_G3D_CONTROLLER_OPTION` (`0x0800`), muxes (`0x0100`, `0x0120`, `0x0140`, `0x1000`), dividers (`0x1800`, `0x1804`), `CMU_QCH_BUSIF_HPMG3D` (`0x303c`), and all 23 gates (`0x2000..0x205c`) before altering any register.
   - `exynos9820_g3d_cmu_park()` keeps gates open while parking `0x0100`, `0x0120`, `0x0140`, and `0x1000` onto `OSCCLK` (`0`, polling `!MUX_USER_BUSY` / `!BUSY`), then enables `CMU_OPT_GLOBAL_EN_AUTO_GATING` (`0x0800`) and hands gates to HWACG (`GATE_MANUAL = 0`, `GATE_ENABLE | GATE_ENABLE_HWACG`) with `QCH_ENABLE` preserved so PMU's CLKSTOP/LPI handshake can complete before `PMU_EMBEDDED_G3D_CONFIGURATION` / `PMU_G3D_CONFIGURATION` are cleared.
2. **Non-fatal PMU timeout rollback (`exynos9820_g3d_power_off_rollback()`):**
   - If `exynos9820_g3d_pmu_power_off()` times out (`-ETIMEDOUT`), the driver reads `0x2384`/`0x2104`, re-asserts `PMU_EMBEDDED_G3D_CONFIGURATION` (and `PMU_G3D_CONFIGURATION` + `dtzpc_unlock()` if embedded had already powered off), restores the saved `CMU_G3D` state (`exynos9820_g3d_cmu_restore_saved()`), logs the exact failing PMU status ratelimited, and returns `-ETIMEDOUT` so `genpd`'s `GENPD_STATE_ON` matches active hardware and the GPU keeps running.
3. **`power_on()` restoration & rollback safety:**
   - `exynos9820_g3d_pd_power_on()` checks `0x2104`/`0x2384` before ensuring the domain starts from off (preventing outer-off from stalling on an already-on embedded domain), restores saved dividers/`0x303c`/`0x0800` and gate modes in `exynos9820_g3d_cmu_setup()` while routing via `G3D_SWITCH` (`0x0120` parked at `0`), and rolls back `cmu_setup()` failures via `exynos9820_g3d_power_off_hw(pd, false)` so `cmu_save` is not overwritten and future wakes can retry cleanly.
4. **Low-noise event logging:**
   - Register dumps and steady-state runtime transitions stay at `dev_dbg()`; `dev_info()` is emitted once on probe, once on first `power_off`, once on first `power_on`, and once on error-to-OK recovery (avoiding `dmesg` flood under 50 ms autosuspend).
5. **Local compile & style checks (post-edit):**
   - `PATH="/usr/lib/llvm21/bin:$PATH" make O=out ARCH=arm64 LLVM=1 W=1 drivers/soc/samsung/` -> **0 errors, 0 warnings** (`drivers/soc/samsung/exynos9820-g3d.o`).
   - `scripts/checkpatch.pl --no-tree -f drivers/soc/samsung/exynos9820-g3d.c` -> **0 errors, 0 warnings**; `git diff --check` clean.

### 9.3 Exact Coordinator One-Shot Measurement Instructions

Build and boot a one-shot test image on `beyond2lte` from this PR/branch (keeping all 3 loader entries intact and `cmu_g3d` disabled):

1. **Verify `power_off` PMU status clears to `0` (`0x2384 == 0`, `0x2104 == 0`) and wake succeeds:**
   ```sh
   dmesg | grep -E "exynos9820-g3d|G3D|panfrost"
   ```
   - Expect `registered G3D power domain (boot state=on, outer=0x1 embedded=0x1)`.
   - Expect **`G3D domain powered off (outer=0x0 embedded=0x0)`** and **`G3D domain powered on via G3D_SWITCH (outer=0x1 embedded=0x1)`** with **0** `failed to power off` / `-110` errors.
   - Optional register trace: `echo "module exynos9820_g3d +p" > /sys/kernel/debug/dynamic_debug/control` before running the cycle test.
2. **Run 10 runtime-PM idle -> render -> idle cycles:**
   ```sh
   /usr/local/sbin/s10-g3d-pd-measure.sh
   ```
   Inspect `/root/g3d-pd-11/g3d-pd-11.log`.
3. **Pass Criteria (Issue #11 Done-When):**
   - `power_off` completes with PMU `outer=0x0 embedded=0x0`; `/sys/devices/platform/soc@0/18500000.gpu/power/runtime_status` toggles `suspended` <-> `active` on all 10 cycles and `runtime_suspended_time` increases.
   - GPU executes work after every wake: **`irq_delta > 0`** (`panfrost` job IRQs) on all **10/10 cycles**, `s10-g3d-render` completes frames (`rc=0`, `Mali-G76 MC12 (Panfrost)`), and `devfreq` scales OPPs cleanly with 0 ACPM IPC errors.
   - **0 faults:** 0 `gpu sched timeout`, 0 `gpu soft/hard reset timed out`, 0 `error powering up gpu`, 0 `DTZPC unlock SMC failed`, 0 `Oops`/`BUG`/`WARN`/SError, and `boot_id` unchanged.

### 9.4 Round-1 Fix One-Shot Verdict 2026-12-02 (Measured on `7.2.0-rc2-gf44edaa5b729`) — FAILED (wake path)

Coordinator measurement, one-shot `gf44edaa5b729` (origin/main `f44edaa5b` = `1b80c7fc7` + docs, containing the §9 fix, PR #162), booted `16:33 UTC`, `/usr/local/sbin/s10-g3d-pd-measure.sh` run manually `16:47:49–16:49:16 UTC` (10 idle→render→idle cycles, `/root/g3d-pd-11/g3d-pd-11.log`):

1. **Probe OK** (`registered G3D power domain (boot state=on, outer=0x1 embedded=0x1)`), and the **first** runtime `power_off` at 2.297 s **succeeded**: `G3D domain powered off (outer=0x0 embedded=0x0)`. The §9 CMU save + OSCCLK parking + HWACG handoff fixed the power-off itself — on the pre-fix kernel `g22a55868e6db` (§8) the first power-off already failed `-110` and never once succeeded.
2. **The first wake at 12.360 s reported success** (`G3D domain powered on via G3D_SWITCH (outer=0x1 embedded=0x1)`) but **the GPU was dead 20 ms later**: panfrost `error powering up gpu shader/tiler`, `shader/tiler/l2 power transition timeout`, then `gpu soft/hard reset timed out`. This wake-path defect existed identically on the pre-fix kernel (§8.3).
3. **Every later runtime `power_off` timed out `-110` with `outer=0x1 emb=0x1`** (17x through end of run). Unlike §8, the §9 rollback worked every time (`failed to power off G3D domain (-110 ...); restored clocks so GPU stays active`): no wedge escalation, 0 dtzpc SMC failures, 0 oops/BUG/panic, `boot_id` unchanged.
4. **Done-when still unmet:** 10/10 cycles `irq_delta=0` (0 completed jobs), 0.8–0.9 fps (baseline 50.3), devfreq pinned at the 156 MHz idle OPP with only brief 200/260 MHz excursions during renders. Suspected root cause: `cmu_setup()` intentionally leaves `CMU_MUX_G3D_BUS_USER` parked on OSCCLK after wake (`until ACPM reprogramms it`), but ACPM/devfreq never reprogrammed it during the run — the GPU core clock likely stays on OSCCLK, so panfrost's internal shader/tiler/L2 power-up polls time out and the GPU wedges, and every later power-off handshake then times out. Round 2 targets the wake path (restore the saved CMU mux/gate/divider end state after OFF→ON).

### 9.5 Round-2 Fix One-Shot Verdict 2026-12-02 (Measured on `7.2.0-rc2-g3b5501756761`) — PARTIAL (wake path fixed, power-off still times out after the first cycle)

Coordinator measurement, one-shot `g3b5501756761` (origin/main `3b5501756`, PR #164 squash-merged, merge SHA `3b5501756761576cdbf6ca3a1296a3987ce390f2` fetch-verified), built on-device from origin/main (clang 21, `make rc=0`), installed (initramfs xz CRC32, DTB `7.2.0-rc2-g3b5501756761.dtb`, 28/28 module vermagic match), injected as a one-shot loader entry and booted `17:20:24 UTC` (prod default `84a2f739` untouched). `s10-g3d-pd-measure.sh` ran manually `17:36:25–17:37:47 UTC` (10 idle→render→idle cycles, `/root/g3d-pd-11/g3d-pd-11.log`, copy `/home/user/g3d-pd-11-round3-3b5501756.log`):

1. **The round-2 wake-path fix works:** probe OK, first `power_off` at 2.360 s succeeds (`G3D domain powered off (outer=0x0 embedded=0x0)`), first wake at 12.362 s (`G3D domain powered on via saved CMU (outer=0x1 embedded=0x1)`), and the GPU **stays alive**: panfrost completes shader/tiler/L2 power-up with **0** `error powering up gpu`, 0 `power transition timeout`, 0 soft/hard reset timeouts across the whole run.
2. **GPU fully functional on every cycle:** 10/10 cycles `irq_delta` 271–281 (job IRQs flowing), renderer 67.2–69.6 fps (baseline 50.3), devfreq scales `156 → 260 → 325 → 433 MHz`, `runtime_status` toggles `active` ↔ `suspended` per cycle, 0 dtzpc SMC failures, 0 oops/BUG/panic, `boot_id` unchanged. Compare §9.4: 0.8–0.9 fps, `irq_delta=0`, devfreq stuck at 156 MHz — the wake path that killed the GPU is fixed.
3. **Remaining defect — power gating still does not close:** exactly **one** `power_off` reached `outer=0x0 embedded=0x0` (the early-boot one at 2.360 s, before userspace). Every later runtime power-off (first at 12.518 s, 20 ms after the wake; 33 total by 17:46 UTC) times out `-110` with `outer=0x1 emb=0x1`, and the rollback keeps the GPU running every time (`restored clocks so GPU stays active` — no wedge, unlike §8). Consequence: after the first OFF→ON cycle the PMU never accepts a second power-off, so the domain stays powered; issue #11's done-when (domain off at `0x2104`/`0x2384` on repeated cycles) is still unmet, but the GPU is no longer the casualty.
4. **Interpretation (hypothesis, not measured):** the first post-wake power-off attempt 20 ms after a successful wake suggests the handshake needs a settle window or that `power_on` leaves PMU/CLKSTOP state such that an immediate `power_off` cannot clear; the 100 ms PMU poll budget alone is insufficient at runtime suspend cadence (50 ms panfrost autosuspend). Round 3 targets the second and later power-offs (retry/deferral after failed PMU handshake, verify PMU `0x2100`/`0x2380` re-acceptance and CLKSTOP state after a completed OFF→ON cycle).
5. **Artifacts:** `pmos-mb007.conf` (one-shot entry) removed after measurement — loader back to exactly 3 entries (prod `84a2f739` default, `4335ac7b` fallback, safemode), `ubootefi.var == /boot/ubootefi.var.orig`, `s10-gnss-return.timer` fires `20:43:56Z` and reboots to the prod default; `s10-g3d-pd-measure.service` disabled so it does not fire on the return kernel. This kernel `g3b5501756` stays one-shot only, never default.

### 9.6 Round-3 Fix One-Shot Verdict 2026-12-02 (Measured on `7.2.0-rc2-ga34bd8862cdd`) — PARTIAL (GPU fully functional, bounded retry defers instead of completing, power gating still open)

Coordinator measurement, one-shot `ga34bd8862cdd` (origin/main `a34bd8862`, PR #166 squash-merged, merge SHA `a34bd8862cddcfc00c99b8f0416d471c46fdbbe7` fetch-verified), booted `18:21:46 UTC` (prod default `84a2f739` untouched). `s10-g3d-pd-measure.sh` ran manually `18:36:05–18:37:27 UTC` (10 idle→render→idle cycles, `/root/g3d-pd-11/g3d-pd-11.log`, copies `/home/user/g3d-pd-11-round4-a34bd8862cdd(.log|-dmesg.log)`):

1. **Boot-time `power_off` succeeds once:** probe OK (`registered G3D power domain (boot state=on, outer=0x1 embedded=0x1)`), first `power_off` at 2.409 s reaches `G3D domain powered off (outer=0x0 embedded=0x0)`, first wake at 11.755 s (`powered on via saved CMU`).
2. **GPU fully functional on every cycle (round-2 wake fix still holds):** 10/10 cycles `rc=0`, `irq_delta` 271–285, renderer 67.9–70.5 fps, devfreq scales `156 → 433 MHz`, `runtime_status` `suspended` → `suspended` around each render, 0 dtzpc SMC failures, 0 GPU/MMU/job faults, 0 oops/BUG/panic, `boot_id` unchanged.
3. **Round-3 bound-retry behaves as coded, but defers instead of completing:** the first post-wake `power_off` attempt at 12.134 s still times out `-110` (`outer=0x1 emb=0x1`) with the rollback restoring clocks (`restored clocks so GPU stays active`); after the bounded retries, at 15.734 s the driver logs once `G3D power-off timed out 2 times; deferring further runtime power-off (-EAGAIN) while keeping GPU active` and thereafter refuses further attempts (0 additional `-110` lines during the 10-cycle run). No `-110` spam per 50 ms autosuspend any more.
4. **Done-when still unmet:** after the single boot-time success no runtime `power_off` ever reaches `outer=0x0 embedded=0x0`, so G3D stays powered whenever the GPU is idle — issue #11's power gating is open, and the deferral means the PMU handshake failure is now silenced rather than solved. The remaining defect is exclusively the post-wake PMU off-handshake (`0x2104`/`0x2384` never clear after a completed OFF→ON cycle); a round-4 fix must target that handshake, not the retry policy.
5. **Artifacts:** `s10-g3d-pd-measure.service` re-run manually on the one-shot kernel; `pmos-mb007.conf` (one-shot entry, created `18:18 UTC`) removed after this measurement — loader back to exactly 3 entries (prod `84a2f739` default, `4335ac7b` fallback, safemode), `ubootefi.var == /boot/ubootefi.var.orig`; `s10-gnss-return.timer` fires `21:21:54Z` and reboots to the prod default. This kernel `ga34bd8862` stays one-shot only, never default.

### 9.7 Round-4 Fix One-Shot Verdict 2026-12-02 (Measured on `7.2.0-rc2-g9a78b743d98e`) — PARTIAL (GPU fully functional, single warn-and-pin, no runtime power-off ever completes)

Coordinator measurement, one-shot `g9a78b743d98e` (origin/main `9a78b743d`, PR #168 squash-merged, merge SHA `9a78b743d98e2f15f1076d9109ee3cefd0cf4e52` fetch-verified), booted `19:21:26 UTC` (prod default `84a2f739` untouched). The queued `s10-g3d-pd-measure.service` was blocked behind the `s10-wlan-soak` test occupying `multi-user.target`, so `s10-g3d-pd-measure.sh` was run manually `19:43:04–19:44:27 UTC` (10 idle→render→idle cycles, `/root/g3d-pd-11/g3d-pd-11.log`, copies `/home/user/g3d-pd-11-round5-9a78b743d98e/`):

1. **Probe now logs `PMU_EMBEDDED_G3D_OUT` as coded:** `registered G3D power domain (boot state=on, outer=0x1 embedded=0x1 out=0x24)`.
2. **Boot-time `power_off` succeeds once (unchanged):** at 2.329887 s `G3D domain powered off (outer=0x0 embedded=0x0 out=0x8)`; first wake at 12.125623 s `powered on via saved CMU (outer=0x1 embedded=0x1 out=0x24)`.
3. **First runtime `power_off` after the wake still times out:** at 12.286240 s (~160 ms after `power_on`) `failed to power off G3D domain (-110: outer=0x1 emb=0x1 out=0x24); restored clocks so GPU stays active`; the second attempt fails identically and at 12.450279 s the new Round-4 policy engages exactly once: `G3D power-off failed 2 times (-110); pinning domain always-on so GPU stays active`. During the whole run only these **3** G3D-pd lines exist (0 `-110` spam, 0 silent `-EAGAIN` retries).
4. **GPU fully functional on every cycle (round-2/3 behavior still holds):** 10/10 cycles `rc=0`, `idle_status=suspended`/`after_status=suspended` every cycle, `irq_delta` 281–285, renderer 69.7–70.6 fps, devfreq `156 → 433 MHz`, 0 dtzpc SMC failures, 0 GPU/MMU/job faults, 0 oops/BUG/panic, `boot_id` unchanged (`3cff890f-1a43-41ef-b230-b276000a3c26`).
5. **Interpretation (measured, not inferred):** the PMU `out` value differs between the two paths — a successful boot-time `power_off` ends with `out=0x8`, while the failed runtime `power_off` leaves `out=0x24`. The Round-4 changes (correct `regmap_update_bits(BIT(1))`, `OUT_EN` withdraw before `CONFIGURATION` clear, `exynos9820_g3d_pll_disable()`) therefore removed the spam and made the failure honest, but did **not** make the post-wake PMU off-handshake complete. Done-when (a runtime `power_off` reaching `outer=0x0 embedded=0x0` after a completed OFF→ON cycle) is still unmet; round 5 must diff the boot-time vs. post-wake PMU/CMU teardown until `out` also reaches `0x8`.
6. **Artifacts:** logs `/home/user/g3d-pd-11-round5-9a78b743d98e/`; `pmos-mb007.conf` (one-shot entry for `g9a78b743d98e`) removed after this measurement — loader back to exactly 3 entries (prod `84a2f739` default, `4335ac7b` fallback, safemode), `ubootefi.var` unchanged; `s10-gnss-return.timer` fires `22:21:33Z` and reboots to the prod default. This kernel `g9a78b743d98e` stays one-shot only, never default.

### 9.8 Round-5 Fix One-Shot Verdict 2026-12-02 (Measured on `7.2.0-rc2-g8c5ade8a0f14`) — FAILED (boot regression, synchronous external abort, GPU runtime PM wedged; reverted by PR #171)

Coordinator measurement, one-shot `g8c5ade8a0f14` (origin/main `8c5ade8a0`, PR #170 squash-merged, merge SHA `8c5ade8a0f14c6669f1e08a0e2da132c959e4686` fetch-verified), booted `20:26:16 UTC` (prod default `84a2f739` untouched). `s10-g3d-pd-measure.sh` was started manually at `20:33:11 UTC` after the queued service stayed disabled and was aborted at `20:37 UTC` — **0 of 10 cycles completed**:

1. **Boot regression — synchronous external abort:** at `2.183484 s` the kernel logged `Internal error: synchronous external abort: 0000000096000610 [#1] SMP` with `pc = exynos9820_g3d_power_off_hw+0x14c/0x714` (load/read, DFSC `0x10`, `lr = ..._power_off_hw+0x38`), call chain `genpd_sync_state -> genpd_power_off -> _genpd_power_off -> exynos9820_g3d_pd_power_off` triggered from `driver_bound` while `panfrost` was probing (`udev-worker`); system tainted `G S M`. The round-4 kernel `g9a78b743d98e` had **0** such aborts and completed its boot `power_off` at `2.329887 s` (`outer=0x0 embedded=0x0 out=0x8`).
2. **GPU runtime PM wedged after the abort:** `18500000.gpu/power/runtime_status` is stuck at `resuming` permanently; every `s10-g3d-render` client blocks in `rpm_resume` (`panfrost_perfcnt_close -> __pm_runtime_resume`) and is unkillable (D-state), so the measurement never reached cycle 1. `18400000.power-domain` reports `unsupported` for runtime PM.
3. **Root-cause hypothesis (from the reverted diff, not yet instrumented):** PR #170 widened the save/restore set to CMU QCH/PCH `0x3000..0x309c` (40 words), gate `0x2010`, user-mux CON1 registers, and `SYSREG_G3D_DRCG_EN` (`0x18420104`) via syscon, and reads them in `exynos9820_g3d_cmu_save()` while the CMU bus clock is gated; the first such read of an ungated/unpowered window raises the synchronous external abort, the oops kills `udev-worker` mid-`genpd_sync_state`, and genpd never completes the power-off bookkeeping.
4. **Action (measured rollback):** PR #171 reverts `drivers/soc/samsung/exynos9820-g3d.c` to the round-4 state; squash-merged as `f5fbb5121f078c95fe5372fa445fc31b013b5f5b` on `origin/main` (fetch-verified). One-shot entry `pmos-mb007.conf` (for `g8c5ade8a0f14`) removed after this measurement — loader back to exactly 3 entries (prod `84a2f739` default, `4335ac7b` fallback, safemode), `ubootefi.var` byte-identical to `.orig`. This kernel stays one-shot only, never default; the `s10-gnss-return.timer` fires `23:23:22Z` and reboots to the prod default.
5. **Artifacts:** logs `/home/user/g3d-pd-11-round6-8c5ade8a0f14/` (`dmesg-start.txt`, `g3d-pd-11.log`); issue #11 comment `7358616986`.
6. **Lesson for round 6:** any CMU/SYSREG access must happen strictly inside the gates-open window (boot-time off worked with the round-4 register set at `2.3s`); reads outside it abort. The `out=0x8` vs `out=0x24` delta from §9.7 remains the concrete lead for the runtime power-off handshake.

### 9.9 Round-6 Fix One-Shot Verdict 2026-12-04 (Measured on `7.2.0-rc2-ge1fdcf0ae928`) — PARTIAL (SYSREG restore kept the GPU alive across a 36 h one-shot run, but the first post-wake `power_off` still times out `-110` and the domain stays pinned always-on)

Round-6 (PR #173, origin/main `e1fdcf0ae`) added `SYSREG_G3D_DRCG_EN` (`0x18420104`) plus the mux/bus-user CON fields to the save/restore inside the gates-open window only. Coordinator one-shot (booted 2026-12-02 21:43 UTC, measured 2026-12-04 07:11:35–07:12:57 UTC, `boot_id 18285248-0942-42ea-948e-afc32dd8c9e7`, prod default `84a2f739` untouched):

1. **Boot off and wake stay healthy, no boot regression:** boot-time `power_off` at `2.357234 s` reaches `outer=0x0 embedded=0x0 out=0x8`; wake at `14.097579 s` reports `powered on via saved CMU (outer=0x1 embedded=0x1 out=0x24)`. 0 synchronous aborts, 0 dtzpc SMC failures, 0 GPU/MMU/job faults, 0 oops.
2. **GPU fully functional across 36 h one-shot:** 10/10 idle→render→idle cycles `rc=0`, `runtime_status` suspended at every cycle end, `irq_delta` 279–291 per cycle, renderer 69.2–72.2 fps, devfreq scales 156→433 MHz (§9.7: 69.7–70.6 fps — no regression).
3. **First post-wake `power_off` at `14.257990 s` still times out `-110` with the identical triple `outer=0x1 emb=0x1 out=0x24`** (BIT(5) outstanding OUT request never consumed), the rollback restores clocks, and at `14.423121 s` the driver pins the domain always-on after 2 attempts. Exactly 3 G3D-pd lines in the whole run (no retry spam). **Done-when unmet:** no runtime `power_off` reaches `outer=0x0` after a completed OFF→ON cycle.
4. **Round-7 lead (coordinator analysis 2026-12-04):** the post-wake `power_off` drives `PMU_G3D`+`PMU_EMBEDDED_G3D` to `LOCAL_PWR_CFG=0` (rollback proved they poll to 0 and re-arm to 1, `emb_off=true` path) and leaves `PMU_EMBEDDED_G3D_OUT.BIT(5)` set — unlike the working boot off (`out=0x8`). `power_on` also finds `PMU_G3D_STATUS` already 0 and skips its PMU-off entirely, so the standalone `exynos9820_g3d_pmu_power_off()` (rollback path) never clears `PMU_EMBEDDED_G3D_CONFIGURATION` before re-arming OUT — a deeper PMU-off (clear embedded `CONFIGURATION` via the `emb_off=true` rollback order) before the next `power_off` request is the testable next step. No register-access widening; keep the round-4 set.
5. **Artifacts:** logs `/home/user/g3d-pd-11-round7-e1fdcf0ae928/` (`g3d-pd-11.log`, `dmesg-new.log`, `dmesg-end.txt`); loader `pmos-mb007.conf` removed after measurement (exactly 3 entries, `ubootefi.var == .orig`, cmp OK); `s10-g3d-pd-measure.service` disabled.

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

## 5. Honest Risk Assessment

1. **Unverified SM-N975F -> SM-G975F hardware sequence (HIGH):** Although Exynos 9825 (`SM-N975F`) and Exynos 9820 (`SM-G975F`) share the same G3D PMU/CMU layout, neither `power_off` nor `power_on` has been executed on `beyond2lte` yet (`796981b6` itself kept `GENPD_FLAG_ALWAYS_ON`). A wrong QCH/gate/PMU order or missing ACPM handshake can hang the SoC or trigger an SError on the first `power_off` or wake. **Mitigation:** keep all 3 boot entries intact and `ramoops` enabled; use one-shot boot only.
2. **EL3 BL31 SMC compatibility (MEDIUM):** `SMC_CMD_PREPARE_PD_ONOFF` (`0x82000410`, arg1=`1`, arg2=`0x18410204`, arg3=`2`) matches vendor `exynos_pd_tz_restore()` for `pd-embedded_g3d`, but SM-G975F BL31 acceptance has not been measured yet. If rejected, the PMU-only rollback avoids a bus fault but `panfrost` will fail to probe/resume (falling back to software rendering rather than crashing).
3. **`late_initcall_sync` first `power_off` (MEDIUM):** Because `panfrost` is `=m`, `genpd_power_off_unused()` exercises `power_off` during boot before userspace starts. If early boot hangs, appending `pd_ignore_unused` to the one-shot cmdline isolates whether the fault is in `late_initcall_sync` vs post-probe Panfrost runtime PM.
4. **ACPM DVFS + `G3D_SWITCH` interaction after wake (MEDIUM):** Post-wake `devfreq` frequency ramps (`156 -> 433 -> 156 MHz`) must be verified for zero ACPM IPC timeouts and zero Mali job/MMU faults.
5. **System suspend/resume (`s2idle`/sleep) (NOT MEASURED):** Disabling `cmu_g3d` eliminates the known `samsung_clk_syscore_suspend` hazard on `0x18400800`, but full system sleep/wake with `pd_embedded_g3d` remains untested.

## 6. Compile, DTB, and Style Verification

Verified locally on branch `issue-11-g3d-pd` (no full `Image` build, no install, no reboot, no loader change):

- `PATH="/usr/lib/llvm21/bin:$PATH" make O=out ARCH=arm64 LLVM=1 olddefconfig` → enabled `CONFIG_EXYNOS9820_G3D_PD=y` (only config delta).
- `PATH="/usr/lib/llvm21/bin:$PATH" make O=out ARCH=arm64 LLVM=1 W=1 drivers/soc/samsung/` → `drivers/soc/samsung/exynos9820-g3d.o` compiled cleanly, **0 errors, 0 warnings**.
- `PATH="/usr/lib/llvm21/bin:$PATH" make O=out ARCH=arm64 LLVM=1 W=1 exynos/exynos9820-beyond2lte.dtb exynos/exynos9820-beyond1lte.dtb` → **0 new warnings** (only pre-existing unrelated `simple_bus_reg` warnings).
- `dtc -I dtb -O dts` verified in `exynos9820-beyond2lte.dtb`: `clock-controller@18400000` `status = "disabled"`, `power-domain@18400000` (`samsung,exynos9820-g3d-pd`, `label = "G3D"`, `samsung,pmu-syscon = <&pmu_system_controller>`), `gpu@18500000` (`power-domains = <&pd_embedded_g3d>`, `samsung,pmu-syscon = <&pmu_system_controller 0x2104>`, `status = "okay"`).
- `scripts/checkpatch.pl --no-tree`: **0 errors, 0 warnings** on `drivers/soc/samsung/exynos9820-g3d.c`, `Documentation/devicetree/bindings/power/samsung,exynos9820-g3d-pd.yaml`, and `git diff`; `git diff --check` clean; YAML syntax valid via `yaml.safe_load()`.

## 7. Coordinator One-Shot Measurement Criteria

To verify Issue #11 on `beyond2lte` hardware (keeping all 3 boot entries and `ramoops` untouched):

1. **Boot & probe:** confirm `exynos9820-g3d-pd 18400000.power-domain: registered G3D power domain (boot state=on, ...)` and clean `panfrost 18500000.gpu` probe (`rc=0`, `Mali-G76 id 0x7211`, `/dev/dri/renderD128`, 0 DTZPC SMC errors).
2. **Runtime-PM idle -> `power_off`:** let GPU idle (`> 1 s`, no rendering clients); confirm `/sys/devices/platform/soc@0/18500000.gpu/power/runtime_status` transitions to `suspended` and `runtime_suspended_time` advances. (If dynamic debug `module exynos9820_g3d +p` is enabled, verify `G3D domain powered off` without timeout; also confirm PMU `0x2104` / `0x2384` read `0` if inspected safely.)
3. **GPU wake -> `power_on` (10 cycles):** run 10 back-to-back idle (`>= 200 ms`) -> GPU render (`kmscube` or offscreen `EGL_PLATFORM_SURFACELESS_MESA` on `Mali-G76 MC12 (Panfrost)`) -> idle cycles; confirm `runtime_status` toggles `suspended -> active -> suspended` on every cycle with valid rendered frames.
4. **`devfreq` trigger after wake:** apply GPU shader load after waking from `power_off` and verify `/sys/class/devfreq/18500000.gpu/cur_freq` scales `156 -> 433 MHz` and returns cleanly on idle (`trans_stat` increments, 0 ACPM IPC errors).
5. **0-Faults criterion:** zero `panfrost` GPU/MMU/job faults, zero `DTZPC unlock SMC failed`, zero mux/PMU timeouts, zero kernel oops/`WARN`/`BUG`/SError in `dmesg`, and `boot_id` unchanged.

### 9.10 Round-8 PMU-Telemetry One-Shot Verdict 2026-12-04 (Measured on `7.2.0-rc2-g299b8056301c`) — PARTIAL (GPU fully functional; the stalling PMU input of the post-wake `power_off` is now identified)

Round-8 (PR #176, origin/main `299b80563`) added **read-only** PMU regmap telemetry to `exynos9820_g3d_pmu_power_off()`: 7 registers are snapshotted on entry and on the failure path (`0x2384`, `0x2388`, `0x23a4`, `0x2104`, `0x2108`, `0x2120`, `0x2124`), with zero new writes and no change to `CMU_G3D` or `SYSREG_G3D`. Coordinator one-shot (booted 2026-12-04 08:10 UTC, measured 2026-12-04 08:28:52–08:30:14 UTC, `boot_id ada88338-6844-4eec-8c80-811ac1e6f721`, prod default `84a2f739` untouched):

1. **Boot off and wake stay healthy, no boot regression:** boot-time `power_off` at `2.278883 s` reports `entry-ok (ret=0 retries=0 elapsed=639us)` with `g3d[0x2384=0x1 0x2388=0x10 0x23a4=0x0] emb[0x2104=0x1 0x2108=0x10 0x2120=0x24 0x2124=0x0]` and then `G3D domain powered off (outer=0x0 embedded=0x0 out=0x8)`; wake at `11.965555 s` reports `powered on via saved CMU (outer=0x1 embedded=0x1 out=0x24)`. 0 synchronous aborts, 0 dtzpc SMC failures, 0 GPU/MMU/job faults, 0 oops.
2. **GPU fully functional:** 10/10 idle→render→idle cycles `rc=0`, `runtime_status` suspended at every cycle end, `irq_delta` 277–279 per cycle, renderer 68.8–69.9 fps, devfreq scales 156→433 MHz — no regression vs §9.9 (69.2–72.2 fps).
3. **The stalling PMU input is now measured.** The first post-wake `power_off` at `12.125993 s` fails with `-110` after 100935 us and logs `emb[0x2104=0x1 0x2108=0x15 0x2120=0x24 0x2124=0x40]`. Compared with the **working** boot off (`0x2108=0x10`, `0x2124=0x0`) two bits differ:
   - `PMU_EMBEDDED_G3D_STATES` (`0x2108`) reads `0x15` instead of `0x10`, i.e. bit 2 is set in addition to the always-on bit 0. Bit 2 is the PMU state bit that the embedded-G3D block raises while its OFF handshake is still in flight; it never clears while the runtime `power_off` is pending.
   - `PMU_EMBEDDED_G3D_IN` (`0x2124`) reads `0x40` instead of `0x0`, i.e. bit 6 is asserted. In the working boot-off path this input is `0x0`, so bit 6 is an **outstanding request/handshake input** into the embedded G3D PMU that is never consumed by the post-wake `power_off`.
   The outer side is unaffected in both paths (`0x2384=0x1`, `0x2388=0x10`, `0x23a4=0x0`), so the stall is entirely inside the **embedded** G3D PMU domain, not in the outer `PMU_G3D` block.
4. **Round-7 lead refuted, not confirmed:** the round-7 hypothesis assumed `PMU_EMBEDDED_G3D_OUT` (`0x2120=0x24`) was a hanging wake bit. It is not: `0x24` is the Powered-ON state in the working boot-off path too (the boot off starts from `out=0x24` and succeeds). The real difference between working and failing `power_off` is `0x2108=0x15` vs `0x10` and `0x2124=0x40` vs `0x0`.
5. **Done-when still unmet:** no runtime `power_off` reaches `outer=0x0 embedded=0x0` after a completed OFF→ON cycle, so G3D power gating remains open and the domain is pinned always-on after 2 attempts (`G3D power-off failed 2 times (-110); pinning domain always-on so GPU stays active` at `12.290049 s`). Exactly 3 G3D-pd failure lines in the whole run (no retry spam).
6. **Artifacts:** logs `/home/user/g3d-pd-11-round8-299b8056301c/` (`dmesg.txt`, `g3d-pd-11.log`); loader `pmos-mb007.conf` removed after the measurement (exactly 3 entries: prod `84a2f739` default, `4335ac7b` fallback, safemode; `ubootefi.var == .orig`, cmp OK); this kernel stays one-shot only.

### 9.11 Round-9 post-wake entry telemetry verdict 2026-12-04 (Measured on `7.2.0-rc2-gd2eb6a0e73a0`) — PARTIAL (GPU fully functional; the stalling bits appear **during** the embedded off handshake, not at entry)

Round-9 (PR #178, origin/main `d2eb6a0e7`) added the first-wake and
post-wake **entry** snapshots of the same 7 PMU registers. Kernel built,
installed and one-shot booted `2026-12-04 09:11 UTC` (`boot_id
a90702cf-3bb6-4f33-bfcd-ba2fc2c3f842`, prod default `84a2f739` untouched).
The queued unit could not start at `09:11:14Z` (guard: an `s10-g3d-render`
from the boot path was still running) and later sat behind
`beyond2lte-bt-setup` / `s10-wlan-soak` holding `multi-user.target`, so
`s10-g3d-pd-measure.sh` was run manually `09:26:27-09:27:49 UTC`,
10 idle->render->idle cycles:

1. **Boot off and wake unchanged:** boot `power_off` at `2.305275 s` logs
   `entry-ok (ret=0 retries=0 elapsed=825us): g3d[0x2384=0x1 0x2388=0x10
   0x23a4=0x0] emb[0x2104=0x1 0x2108=0x10 0x2120=0x24 0x2124=0x0]` and
   `G3D domain powered off (outer=0x0 embedded=0x0 out=0x8)`; wake at
   `11.752925 s` reports `powered on via saved CMU (outer=0x1 embedded=0x1
   out=0x24)` and `pmu_on first-wake (ret=0 retries=0 elapsed=0us)` with
   `emb[... 0x2108=0x10 ... 0x2124=0x0]`.
2. **New measured fact — the entry state is clean:** the new
   `pmu_off post-wake-entry` snapshot at `11.913967 s` (ret=0, elapsed=0us)
   reads `g3d[0x2384=0x1 0x2388=0x10 0x23a4=0x0] emb[0x2104=0x1
   0x2108=0x10 0x2120=0x24 0x2124=0x0]` — **bit-identical to the working
   boot-off entry.** The failure snapshot 48 us later
   (`fail-emb (ret=-110 retries=0 elapsed=100296us)` at `11.914015 s`) reads
   `emb[0x2104=0x1 0x2108=0x15 0x2120=0x24 0x2124=0x40]`; the retry at
   `12.078263 s` is identical, then rollback (`11.914570 s`) and pinning
   always-on after 2 attempts (`12.078850 s`).
3. **Round-8 reading refuted:** the embedded PMU is *not* already stalled
   before our off request. `PMU_EMBEDDED_G3D_STATES` bit 2 (`0x2108`) and
   `PMU_EMBEDDED_G3D_IN` bit 6 (`0x2124`) still read the working-boot values
   at `post-wake-entry` and only appear while our own `OUT_EN` withdrawal /
   embedded `CONFIGURATION` clear handshake is in flight. No register
   pre-state distinguishes boot-off from runtime-off — the difference is in
   the domain's power history (boot: CMU untouched, never powered on by us;
   runtime: powered on via saved CMU + restored muxes + re-enabled
   `PLL_G3D`) or in a request that only exists after the GPU has run.
   Round 10 must target that, not more entry-state telemetry.
4. **GPU fully functional:** 10/10 cycles `rc=0`, `runtime_status
   suspended` at every cycle end, `irq_delta` 281-285, renderer 69.9-70.6
   fps, devfreq `156->433 MHz`, 0 dtzpc SMC failures, 0 GPU/MMU/job faults,
   0 oops, `boot_id` unchanged.
5. **Done-when still unmet:** no runtime `power_off` reaches
   `outer=0x0 embedded=0x0` after a completed OFF->ON cycle; the domain is
   pinned always-on, exactly 3 G3D-pd failure lines, 0 retry spam.
6. **Artifacts and loader:** logs
   `/home/user/g3d-pd-11-round9-d2eb6a0e73a0/` (`dmesg.txt`,
   `dmesg-new.log`, `g3d-pd-11.log`); `pmos-mb007.conf` removed after the
   completed measurement -> exactly 3 entries (prod `84a2f739` default,
   `4335ac7b` fallback, safemode), `ubootefi.var == .orig` cmp OK, 0
   `LoaderEntryOneShot`, `s10-g3d-pd-measure.service` disabled again;
   return timer `12:16:32Z` boots prod `84a2f739`; this kernel stays
   one-shot only.

### 9.12 Round-10 verdict 2026-12-04 (BLOCKED, no code change) — verified upstream reference added as the concrete lead for round 11

Round 10 (session `b4c79f6a`, worktree `s10-g3d-r10`, started
`2026-12-04 09:41 UTC` against origin/main `9b7e70a72`) ended
`PACKAGE_BLOCKED` with **zero code changes** (worktree clean, no branch, no
PR). The worker declined to invent a non-speculative fix: the repository
contains no verified sequence that documents which source asserts
`PMU_EMBEDDED_G3D_IN` (`0x2124`) bit 6 during the post-wake `0x2100 = 0`
transition, and an off-side `SMC_CMD_PREPARE_PD_ONOFF` has no in-repo
evidence either (the working boot `power_off` completes in 825 us without
any SMC call). All previously attempted register variants (PLL_G3D off,
OUT `BIT(1)`/`BIT(2)`, SYSREG `0x18420104`, 200/1000 ms settle delays) are
exhausted. Refusing blind unverified writes was the correct outcome.

**Concrete new lead (obtained after the block):** the port source of our
driver, `EithanAsulin/exynos-9825-mainline-linux` branch `upstream`, was
fetched and is now preserved **in-repo** as
`Documentation/beyond2lte/recovery/reference/exynos9820-g3d.c.upstream-ref`
(476 lines, `SPDX GPL-2.0-only`, byte-identical to
`raw.githubusercontent.com/.../upstream/drivers/soc/samsung/exynos9820-g3d.c`,
retrieved `2026-12-04`). Two differences against our
`drivers/soc/samsung/exynos9820-g3d.c` are directly relevant to the stall:

1. **Upstream closes the CMU activity path *before* the embedded PMU
   handshake.** `exynos9820_g3d_pd_power_off()` first clears `BIT(2)` in
   `CMU_QCH_BUSIF_HPMG3D` (`0x303c`), then calls
   `exynos9820_g3d_cmu_gates(pd, false)` (drops `GATE_MANUAL|GATE_ENABLE`
   on all 23 G3D gates, including `CMU_GATE_HPM_G3D0` `0x2008`,
   `CMU_GATE_BUSIF_HPMG3D` `0x2038`, `CMU_GATE_D_TZPC_G3D` `0x203c`), and
   only then clears `PMU_EMBEDDED_G3D_CONFIGURATION` (`0x2100`) and polls
   `0x2104`. Our driver does the opposite: it keeps the gates open across
   the whole handshake (required for the measured rollback invariant) and
   never touches the HPM QCH before the PMU clear. A Q-channel left
   requesting activity is exactly the kind of input that can hold
   `PMU_EMBEDDED_G3D_IN` bit 6 asserted during the off handshake.
2. **Upstream polls `PMU_EMBEDDED_G3D_STATUS` (`0x2104`) bit 0 to 0, waits
   130-160 us, then clears the outer `PMU_G3D_CONFIGURATION` (`0x2380`) in
   the same call** — i.e. a two-phase embedded-then-outer off with an
   inter-phase delay. Our `exynos9820_g3d_pmu_power_off()` withdraws
   `OUT_EN` first and races the phases differently.

Round-11 therefore ports the upstream off-sequence ordering (HPM QCH
`0x303c` `BIT(2)` close + HPM/ASB/TZPC gate closure before the embedded
`0x2100` clear, embedded->outer two-phase with delay) while preserving our
measured invariants (failed off leaves the domain powered with gates open
via rollback; `power_on()` restores gates/muxes unconditionally; bounded
retries; no `GENPD_FLAG_ALWAYS_ON` as primary fix). Done-when is unchanged:
first runtime `power_off` after a completed OFF->ON cycle reaches
`outer=0x0 embedded=0x0`.

No hardware measurement was made for round 10 (no kernel change); the
one-shot `7.2.0-rc2-gd2eb6a0e73a0` state from §9.11 stands and this kernel
stays one-shot only.

## 9.13 Round 11: upstream off-sequence ordering ported — verdict PARTIAL (2026-12-04)

Round 11 (`8836e9c6b`, PR #181, squash-merged `2026-12-04 10:41:15 UTC`)
ported the upstream off-sequence ordering from
`Documentation/beyond2lte/recovery/reference/exynos9820-g3d.c.upstream-ref`
into `exynos9820_g3d_cmu_park()` / `exynos9820_g3d_cmu_set_gates()` /
`exynos9820_g3d_pmu_power_off()`: clear `QCH_ENABLE` (`BIT(2)`) in
`CMU_QCH_BUSIF_HPMG3D` (`0x303c`) and gate off the HPM/ASB/TZPC/GPU leaf
gates **before** clearing `PMU_EMBEDDED_G3D_CONFIGURATION` (`0x2100`),
then two-phase embedded->outer with the 130-160 us inter-phase delay
(`PMU_PD_OFF_DELAY_US_MIN/MAX`), while keeping our telemetry, bounded
retries and the rollback invariants.

Measured on one-shot `7.2.0-rc2-g8836e9c6b631` (origin/main `8836e9c6b`,
booted `2026-12-04 10:49:34 UTC`, `boot_id 9decd003-02a4-4efd-8e52-a3eed2f12eac`,
prod default `84a2f739` untouched; `s10-g3d-pd-measure.sh` run manually
`10:57:49-10:59:11 UTC`, 10 idle->render->idle cycles):

- **No boot regression; GPU fully functional:** boot `power_off` at
  `2.455292 s` `entry-ok (ret=0 retries=0 elapsed=270us)` with a clean
  embedded snapshot (`0x2108=0x10 0x2124=0x0`) and
  `G3D domain powered off (outer=0x0 embedded=0x0 out=0x8)`; wake at
  `12.369518 s` `powered on via saved CMU` with `pmu_on first-wake
  (ret=0)`; 10/10 cycles `rc=0`, `runtime_status` suspended at every
  cycle end, `irq_delta` 273-283, renderer 67.8-70.3 fps, devfreq
  156->433 MHz, 0 dtzpc SMC failures, 0 GPU/MMU/job faults, 0 oops.
- **The post-wake stall is unchanged:** the first runtime `power_off`
  at `12.529864 s` enters with a snapshot **bit-identical to the working
  boot-off entry** (`emb[0x2104=0x1 0x2108=0x10 0x2120=0x24 0x2124=0x0]`),
  then times out `-110` after `100091 us` with the same stall bits
  (`emb[0x2108=0x15 0x2124=0x40]`, outer block unchanged), the second
  attempt fails identically, and at `12.690116 s` the driver pins the
  domain always-on — exactly the round-8 failure signature.

**Conclusion:** the HPM QCH / gate-closure ordering is **not** the missing
input — closing the CMU activity path before the embedded `0x2100` clear
does not stop `PMU_EMBEDDED_G3D_IN` bit 6 from being asserted during the
handshake, and entry telemetry stays exhausted (entry is clean in both
paths). Combined with §9.9/§9.12 this leaves, as measured facts: the
stall input is asserted only while our code owns the handshake; the
boot-time off of the *same* code path succeeds twice per boot; the
remaining semantic deltas against the upstream ref are (a) our
saved-CMU/HWACG/mux-parking wake path that the upstream driver does not
have, (b) our OUT/`0x2120` withdrawal sequencing, and (c) the absence of
any TZPC/EL3 prepare call on the runtime off path. Round 12 must work
from that diff, not from more entry telemetry.

**Done-when still unmet:** no runtime `power_off` reaches
`outer=0x0 embedded=0x0` after a completed OFF->ON cycle.
Log copies `/root/g3d-pd-11/` (this boot's run is the last
`=== ... start 2026-12-04T10:57:49Z` block) and
dmesg snapshot in `/home/user/g3d-pd-11-round11-8836e9c6b/`;
loader restored after the measurement: `pmos-mb007.conf` removed
(exactly 3 entries: prod `84a2f739` default, `4335ac7b` fallback,
safemode; `ubootefi.var == .orig`), `s10-g3d-pd-measure.service`
disabled; return timer reboots to prod; this kernel stays one-shot only.

## 9.14 Round 12: embedded CMU options/QCHs + DTZPC save — verdict FIXED (2026-12-04)

Round 12 (`5f4acf9f9`, PR #185, squash-merged into `main` as `1439f92d0`)
closed the remaining deltas against Samsung's Exynos 9820 OSS
(`flexpmu_cal_local_exynos9820.h`, `cmucal-sfr.c`, `pmucal_local.c`,
`exynos-el3_mon.c`):

1. Save and restore `CMU_EMBEDDED_G3D_CONTROLLER_OPTION` (`0x0804`),
   `CMU_G3D_SHORTSTOP` (`0x0820`), `CMU_G3D_CLKDIV2PH` (`0x0824`), user-mux
   CON2 (`0x0108`/`0x0128`/`0x0148`), and the full `CMU_QCH_*` bank
   (`0x301c..0x306c`) inside the gates-open window, and enable
   `CMU_OPT_GLOBAL_EN_AUTO_GATING` in `0x0804` inside `cmu_park()` and
   `cmu_setup()`.
2. Call `exynos9820_g3d_dtzpc_save()` (`SMC_CMD_PREPARE_PD_ONOFF` `0x82000410`,
   `EXYNOS_GET_IN_PD_DOWN` = `0`, `0x18410204`, group `2`) before clearing
   `PMU_EMBEDDED_G3D_CONFIGURATION` (`0x2100 = 0`), with matching
   `exynos9820_g3d_dtzpc_unlock()` on rollback.

Measured on `beyond2lte` (`mb007`, one-shot `7.2.0-rc2-g5f4acf9f9bdf`,
`boot_id 89e4d21f-10be-4fc7-9a94-af3c23cd9606`, `s10-g3d-pd-measure.sh`
`2026-12-04T13:10:18Z–13:11:40Z`, 10 idle->render->idle cycles):

- **Boot & wake clean:** probe at `0.141015 s` (`boot state=on, outer=0x1 embedded=0x1 out=0x24`); boot `power_off` at `2.380863–2.387640 s` (`entry-ok ret=0 retries=0 elapsed=272us`, `outer=0x0 embedded=0x0 out=0x8`); first wake at `11.600462 s` (`powered on via saved CMU`, `first-wake ret=0`).
- **Post-wake `power_off` FIXED:** first post-wake `power_off` at `11.662222–11.662246 s` completed in `316 us` (`post-wake-entry-ok ret=0 retries=0`, `emb[0x2104=0x1 0x2108=0x10 0x2120=0x24 0x2124=0x0]`) to **`G3D domain powered off (outer=0x0 embedded=0x0 out=0x8)`** — zero `-110` timeouts and zero `pinning domain always-on`.
- **10/10 runtime-PM cycles PASS:** every cycle `rc=0`, `idle_status=suspended` and `after_status=suspended`, `susp_time` rose `115760 -> 170555` ms and `act_time` `5094 -> 24413` ms, `irq_delta` `277–283`, renderer `68.3–70.1` fps, devfreq `156 <-> 200..433 MHz`, `dtzpc_smc_failed: 0`, `oops_bug_panic: 0`, `gpu_faults: 0`, `panfrost_lines: 0`.
- **Post-run `pm_genpd/G3D` summary:** `current_state=off-0`, `active_time=28879 ms`, `total_idle_time=198052 ms`, `idle_states S0 Usage=33 Rejected=0`, `18500000.gpu` `suspended`.

**Issue #11 done-when MET.** Log copies saved in `/home/user/g3d-pd-11-round12-5f4acf9f9/` (`dmesg.txt`, `g3d-pd-11.log`).

## 10. Measurement tooling: shutdown safety (2026-12-04)

The measurement renderer is plain userspace, but a hung GPU job puts it in an
uninterruptible kernel wait. Observed on the `g8c5ade8a0f14` one-shot boot:
three `s10-g3d-render` processes stayed alive through `SIGKILL` and the
reboot took about six minutes.

Rules for the measurement path:

- `s10-g3d-pd-measure.sh` refuses to start if `s10-g3d-render` is already
  running, bounds every render with `timeout -s KILL 30`, and stops at the
  first timeout instead of starting more renderers.
- `s10-g3d-pd-measure.service` uses `KillMode=control-group`,
  `TimeoutStopSec=20s`, `SendSIGKILL=yes`.
- The installed systemd (262) does not know `ConditionKernelRelease=` and
  logs `Unknown key ... ignoring`. The unit is therefore kept **disabled**;
  the coordinator sets `S10_G3D_EXPECT_KERNEL=<release>` in a drop-in and
  starts it explicitly for each one-shot kernel.
- Run the measurement only from a unit or a shell that is stopped before a
  reboot; never leave a renderer running when a reboot is requested.

A process stuck in an uninterruptible wait survives every signal, so these
rules limit the damage but do not remove the kernel-side hang.
