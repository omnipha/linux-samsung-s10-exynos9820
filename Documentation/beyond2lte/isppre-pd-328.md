# Galaxy S10+ (`beyond2lte`) Dynamic `ISPPRE` Power Domain (`#328`)

This note documents the dynamic `ISPPRE` power domain (`pd_isppre`, `0x15862500`) implementation on branch `feat/isppre-pd-poweroff` (commit `c08cce262`), removing the permanent `s10-isppre-hold` always-on keepalive so `pd_isppre` powers down to `off-0` whenever cameras are idle.

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007` running `7.2.0-rc2-gc08cce262d6c`) or **in-tree** (verified in repository source).

---

## 1. Implementation (`in-tree`)

- **`drivers/pmdomain/samsung/exynos-pm-domains.c`** and **`Documentation/devicetree/bindings/power/pd-samsung.yaml`**:
  - Added `samsung,exynos9820-isppre-pd` compatible with DTZPC `samsung,exynos-dtzpc-addr = <0x17010204>` and `CMU_ISPPRE` / `SYSREG_ISPPRE` save/restore around domain power-off/on.
  - Saves/restores `CMU_ISPPRE` (`0x17000100`, `0x17000800`, `0x17001804`, QCH `0x3020..0x30bc`) and `SYSREG_ISPPRE` (`0x17020104`, `0x17020108`), parks `MUX_CLKCMU_ISPPRE_BUS_USER` on `OSCCLK` while off, gates `CLK_DOUT_CMU_ISPPRE_BUS`, and locks/unlocks DTZPC `0x17010204` (ported from LineageOS `android_kernel_samsung_exynos9820` `flexpmu_cal_local_exynos9820.h` / `pmucal_local.c`).
- **`drivers/media/platform/samsung/exynos9820-camera/s10-isppre-clock.c`**:
  - Added `pm_runtime` (`s10_isppre_runtime_resume` / `s10_isppre_runtime_suspend` toggling `clk_enable` / `clk_disable` on `bus`), dropped the permanent `pm_runtime_resume_and_get()` hold after probe, and kept cleanup safe when domain is suspended.
- **`drivers/media/platform/samsung/exynos9820-camera/exynos9820-csis.c`**, **`Kconfig`**, **`arch/arm64/boot/dts/exynos/exynos9820.dtsi`**, **`exynos9820-beyond{1,2}lte.dts`**, **`tools/s10-camera/`**:
  - Wired `samsung,exynos9820-isppre-pd` on `pd_isppre` and removed `s10-isppre-hold`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-gc08cce262d6c`) (`measured`)

Booted `7.2.0-rc2-gc08cce262d6c` (`tainted=4100`, `/sys/fs/pstore` empty, `0` Oops/BUG/WARNING/External Abort in `dmesg`, `journalctl -k -b 0 -p err` empty, `systemctl --failed --no-pager` `0 loaded units listed`):

- **Idle `ISPPRE` & CCF runtime PM (`measured`)**:
  - `/sys/kernel/debug/pm_genpd/pm_genpd_summary`: `ISPPRE` in `off-0`, with `17000000.clock-controller` and `17030000..17090000.camera-csis` all `suspended`.
  - Reading `/sys/kernel/debug/clk/clk_summary` inspected `mout_cmu_isppre_bus`, `gout_cmu_isppre_bus`, `dout_cmu_isppre_bus`, and `s10-isppre-*` safely with zero External Abort; `ISPPRE` returned to `off-0` immediately afterward.
- **All 5 Camera Sensors + Repeat Cycle (`measured`)**:
  - Sequential capture runs (`tools/s10-camera/s5k*-capture-onboot`) all returned `rc=0`, and `ISPPRE` returned to `off-0` with all 5 children `suspended` after every single run:
    - `s5k2l4-capture-onboot`: `rc=0`, `6096384` bytes, `min=40`, `max=212`, `mean=64.019`, `std=3.958`
    - `s5k3p9-capture-onboot`: `rc=0`, `7962624` bytes, `min=45`, `max=84`, `mean=64.062`, `std=2.054`
    - `s5k3m3-capture-onboot`: `rc=0`, `6096384` bytes, `min=34`, `max=130`, `mean=64.592`, `std=3.068`
    - `s5k3j1-capture-onboot`: `rc=0`, `4990464` bytes, `min=47`, `max=358`, `mean=64.809`, `std=3.045`
    - `s5k4ha-capture-onboot`: `rc=0`, `884736` bytes, `min=50`, `max=86`, `mean=64.544`, `std=2.217`
    - Repeat `s5k2l4-capture-onboot`: `rc=0`, `6096384` bytes, `min=33`, `max=228`, `mean=64.120`, `std=3.961` (`ISPPRE` `off -> on -> capture -> off -> on -> capture` verified, `off-0` afterward).
- **Companion Subsystems & Idle Power (`measured`)**:
  - `wlan0`: `UP` at `5620.0 MHz`, gateway ping `3/3` (`0%` loss, `2.966 ms` avg).
  - Panfrost GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `319` frames in `3.01s` (`106.1 fps`).
  - MFCv13 (`./tools/s10-mfc/s10-mfc-test`): all 6 H.264/HEVC pipelines (`128x128`, `1920x1080`, `3840x2160`) passed.
  - Sensorhub (`s10-sensorhub`): `active`, 6 SSP IIO sensors (`ssp-bcm477x-{accel,gyro,magn,press,prox,als}`) present.
  - Bluetooth (`s10-bt-health --json`): `status=healthy`, `powered=true`, `pairable=true`, `exit_code=0`.
  - Watchdogs: `/dev/watchdog`, `/dev/watchdog0`, `/dev/watchdog1` present.
  - CPUidle C2 (`state1` across `cpu0..cpu7`): active on all 8 CPUs (`7376..20937` entries).
  - MIF DEVFREQ (`1a100000.memory-controller`): scaling `421..2093 MHz` (`4096` transitions).
  - Idle power (`hwmon2` `max77705`, `hwmon3` `s2mps20`, 5x 1s samples while `ISPPRE` `off-0`): `VSYS_REG` `4340..4343 mV`, `ISYS_REG` `516..714 mA`; `BUCK1S` `61523..672851 uW`, `BUCK2S` `99121..129296 uW`, `BUCK3S` `34960..35156 uW`.
