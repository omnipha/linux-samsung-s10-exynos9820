# Exynos9820 MIF (Memory Interface) DEVFREQ on `beyond2lte`

Implemented in `drivers/devfreq/exynos9820-mif.c` (`CONFIG_ARM_EXYNOS9820_MIF_DEVFREQ=m`)
and enabled for `beyond2lte` via `mif_devfreq` (`memory-controller@1a100000`) in
`arch/arm64/boot/dts/exynos/exynos9820.dtsi` and
`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`.

Every claim below was directly measured on `mb007` (`SM-G975F`, `beyond2lte`)
running `7.2.0-rc2-g6e77be41f40a` on **2026-12-06**.

## Design & Provenance

- **PPC utilization sampling**: Reads the 10 hardware UM/PPC memory-bus
  monitors (`0x1a100000..0x1a1d0000`) on a 50 ms `simple_ondemand` polling loop
  (`upthreshold=60`, `downdifferential=10`). Register layout and sampling
  sequence derived from LineageOS `android_kernel_samsung_exynos9820`
  `drivers/devfreq/exynos/exynos-ppc.c` (GPL-2.0-only).
- **OPP table & ACPM DVFS**: `421`, `676`, `845`, `1014`, `1352`, `1794`, and
  `2093 MHz` driven via `<&acpm_ipc EXYNOS9820_CLK_ACPM_DVFS_MIF>`.
- **CPU & GPU minimum MIF floor constraints**: Unconstrained MIF scaling
  (`f7d23998b`) caused a `SIGILL` on `cpucl2` and an unclean hardware reset.
  `DEV_PM_QOS_MIN_FREQUENCY` floor constraints derived from LineageOS
  `exynos9820.dts` (`dm-constraints`) and `exynos9820-mali_common.dtsi` keep
  MIF at or above required floors via `cpufreq` (`CPUFREQ_PRECHANGE`/
  `POSTCHANGE`) and `panfrost` (`DEVFREQ_TRANSITION_NOTIFIER`):
  - `cpucl1`: `>= 1898 MHz -> 1352 MHz` MIF; `>= 2314 MHz -> 2093 MHz` MIF
  - `cpucl2`: `>= 1378 MHz -> 1352 MHz` MIF; `>= 1820 MHz -> 1794 MHz` MIF;
    `>= 2236 MHz -> 2093 MHz` MIF
  - `18500000.gpu` (Panfrost): `>= 156 MHz -> 676 MHz`, `>= 325 MHz -> 1014 MHz`,
    `>= 377 MHz -> 1352 MHz`, `>= 572 MHz -> 1794 MHz`, `>= 650 MHz -> 2093 MHz`

## Measurements (`7.2.0-rc2-g6e77be41f40a`)

### 1. Floor Enforcement & Dynamic Scaling

- `cpucl2` load (`taskset -c 6`, `cpu6=2236000`): `mif_min=2093000000`,
  `mif_cur=2093000000`; dropped back to `mif_min=676000000`, `mif_cur=845000000`
  at idle (`cpu6=520000`).
- `cpucl1` load (`taskset -c 4`, `cpu4=1898000`): `mif_min=1352000000`,
  `mif_cur=1352000000`; dropped back to `mif_min=676000000`, `mif_cur=1014000000`
  at idle (`cpu4=507000`).
- GPU load (`s10-g3d-render 5`, `gpu_cur=433000000`): `mif_min=1352000000`,
  `mif_cur=1352000000..2093000000`, `343` frames in `5.00 s` (`68.6 fps`);
  dropped to `mif_min=676000000`, `mif_cur=845000000` post-load.

### 2. Voltage Scaling & Idle Power

- ACPM scales `buck1m` from `637500 uV` (`powersave`, `1352 MHz` sampled) to
  `756250 uV` (`performance`, `2093 MHz`).
- 20 s idle (`powersave` at `676 MHz` vs `performance` at `2093 MHz`):
  - `ISYS_REG` (`hwmon2/curr2_input`): `506.4 mA` (`2198.2 mW` inst / `2264.6 mW`
    avg) vs `536.2 mA` (`2328.1 mW` inst / `2324.6 mW` avg).
  - `s2mps20` (`hwmon3`): `BUCK1S` `56611 uW` vs `60498 uW`, `BUCK2S` `86464 uW`
    vs `97655 uW`.
- 30 s idle (`simple_ondemand` `845..2093 MHz`, median `1183 MHz` vs
  `performance` `2093 MHz`): `PSYS` inst `2415.3 mW` vs `2465.0 mW` (`2491.0 mW`
  vs `2435.2 mW` avg).

### 3. Module Unload / Reload

- `rmmod exynos9820_mif` (`rc=0`) removed `1a100000.memory-controller` cleanly
  and restored `2093 MHz`; `modprobe exynos9820_mif` (`rc=0`) re-probed with
  `10 PPC monitors, initial 2093 MHz, CPU+GPU coupled` and `min_freq=421000000`
  while GPU was runtime-suspended.

### 4. Combined Load Soak (`511.8 s`, `2026-12-06T13:41:35Z -> 13:50:13Z`)

300 s sustained + 10x C2-burst (`15 s` active / `5 s` idle) under `simple_ondemand`
with `slab_debug=FZPU,buffer_head`:

| Metric | Measured Result | Status |
| --- | --- | :---: |
| Kernel / `boot_id` | `7.2.0-rc2-g6e77be41f40a`, `boot_id` unchanged | **PASS** |
| CPU + `4 GiB` RAM (`cpu0..cpu7`) | `1,940,703` SHA-256 + `zlib` + page-verify iterations, `0` errors | **PASS** |
| Storage (`ext4` + `tmpfs`) | `4,374` `ext4` + `4,374` `tmpfs` cycles, `0` errors; `/dev/sda`: `+133,869` writes, `+35,362.57 MiB`, `+141,196 ms` `io_ticks` | **PASS** |
| GPU (`18500000.gpu` Panfrost) | `48` `s10-g3d-render 10` runs, `0` errors, `62.5..67.8 fps` (`64.6 fps` avg; post-soak `68.7 fps`) | **PASS** |
| MFCv13 (`s5p-mfc`) | `49` `s10-mfc-test` runs (`294` encode/decode pipelines), `0` errors | **PASS** |
| Full-res Camera (`s5k3p9` + `s5k2l4`) | `25` `4608x3456` `s5k3p9` + `24` `4032x3024` `s5k2l4` captures, `0` errors | **PASS** |
| `HWRNG` & `SSP IIO` | `49` `/dev/hwrng` (`4096 B`) + `49` `ssp-bcm477x-accel` reads, `0` errors | **PASS** |
| MIF DEVFREQ transitions | `+426` during soak (`1,225` total transitions across `676..2093 MHz`) | **PASS** |
| C2 idle (`state1/usage` delta) | `+1,162..+6,354` entries across all 8 cores | **PASS** |
| Thermal peaks / 6 s cooldown | Peaks `cpucl2` `94.0 °C`, `cpucl1` `90.0 °C`, `cpucl0` `89.0 °C`, `g3d` `80.0 °C`, `isp` `78.0 °C`, `battery` `29.5 °C`; cooled to `63.0..65.0 °C` in `6 s` | **PASS** |
| `dmesg` / `pstore` / Signals | `119` new lines, `0` Oops/BUG/WARNING/SError/lockup/errors; `tainted=4100`; `/sys/fs/pstore` empty; `0` fatal signals | **PASS** |
| Watchdog / WLAN / BT / Sensorhub / Charger | `/dev/watchdog0` `active` (`60 s`); `wlan0` gateway ping `0%` loss (`3.500 ms` avg); `s10-bt-health` `healthy`; `s10-sensorhub` `active`; `max77705-charger` `Good` / `Full` (`99%`) | **PASS** |
