# Galaxy S10+ (`beyond2lte`) MFC Power-Domain Unpinning & Real USB PHY Rails

This note documents two device-tree cleanups in `arch/arm64/boot/dts/exynos/exynos9820.dtsi` and `arch/arm64/boot/dts/exynos/exynos9820-common.dtsi` on branch `feature/mfc-pd-usb-rails` (`72d48645a211`):

1. **Unpin `pd_mfc` (`MFC` power domain) at idle**: omitted the `clocks` reference (`CLK_GOUT_MFC_SYSREG_MFC_PCLK`) on `sysreg_mfc: syscon@18810000` so the always-on `syscon` node no longer pins `cmu_mfc` (`18800000.clock-controller`) and `pd_mfc` active when `s5p-mfc` (`188d0000.codec`) is idle.
2. **Real `s2mps19` USB PHY rails on `&usbdrd`**: defined `ldo10m` (`vdd10_usb`, `700..1100 mV`), `ldo11m` (`vdd18_usb`, `1600..1950 mV`), and `ldo12m` (`vdd33_usb`, `1800..3350 mV`) under `s2mps19` regulators and wired `vdd10-supply = <&ldo10m>` and `vdd33-supply = <&ldo12m>` on `&usbdrd` instead of `&reg_dummy`.

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`arch/arm64/boot/dts/exynos/exynos9820.dtsi`**:
  - Removed `clocks = <&cmu_mfc CLK_GOUT_MFC_SYSREG_MFC_PCLK>;` from `sysreg_mfc: syscon@18810000`.
- **`arch/arm64/boot/dts/exynos/exynos9820-common.dtsi`**:
  - Added `ldo10m` (`vdd10_usb`), `ldo11m` (`vdd18_usb`), and `ldo12m` (`vdd33_usb`) regulator nodes under `s2mps19`.
  - Updated `&usbdrd` to use `vdd10-supply = <&ldo10m>` and `vdd33-supply = <&ldo12m>`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-g72d48645a211`) (`measured`)

Booted cleanly on `7.2.0-rc2-g72d48645a211` (`0` Oops/BUG/WARNING/Call trace/Unable to handle/Kernel panic in `journalctl -k -b 0`, `/sys/fs/pstore` empty, `systemctl --failed --no-pager` `0 loaded units listed`, `tainted` `4100`):

- **`pd_mfc` runtime power-off**:
  - `/sys/kernel/debug/pm_genpd/pm_genpd_summary` at idle: `MFC` domain `off-0`, with `18800000.clock-controller`, `18890000.sysmmu`, `188b0000.sysmmu`, and `188d0000.codec` all `suspended`.
  - `/sys/bus/platform/devices/18800000.clock-controller/power/runtime_status` = `suspended`, `runtime_suspended_time` = `128513` ms.
  - `/sys/kernel/debug/clk/clk_summary` at idle: `gout_mfc_sysreg_mfc_pclk` prepare/enable counts `0/0`.
  - `tools/s10-mfc/s10-mfc-test`: all 6 H.264/HEVC encode+decode pipelines (`128x128`, `1920x1080`, `3840x2160`) passed (`0` SysMMU/MFC/clock errors); post-test `MFC` domain returned cleanly to `off-0` with all 4 devices `suspended`.
- **Real `s2mps19` USB PHY rails & Type-C**:
  - `/sys/kernel/debug/regulator/regulator_summary`: `vdd10_usb` (`850 mV`, `1` open consumer `soc@0:usb@10c00000-vdd10`), `vdd18_usb` (`1800 mV`), `vdd33_usb` (`3000 mV`, `1` open consumer `soc@0:usb@10c00000-vdd33`); `dummy_reg` has `0` open consumers.
  - `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`; `/sys/class/udc/10c00000.usb` present (`usb0` interface configured); `max77705-usbc` reports `POWER_SUPPLY_ONLINE=1`, `POWER_SUPPLY_USB_TYPE=C [PD]`, `POWER_SUPPLY_VOLTAGE_NOW=9000000`, `POWER_SUPPLY_CURRENT_MAX=3000000`; `typec/port0` reports `[device]` / `[sink]` / `usb_power_delivery`.
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `2/2` (`0%` packet loss, avg `2.888 ms`).
  - GPU (`s10-g3d-render 3`): `renderer: Mali-G76 MC12 (Panfrost)`, `frames: 201 elapsed: 3.00s fps: 67.0`; `G3D` domain returned to `off-0`.
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - Camera (`s5k2l4-capture`): `4032x3024` `BA10` capture succeeded (`24385536` bytes, `frame_min_10bit=0`, `frame_max_10bit=433`, `frame_mean_10bit=64.179`, `0` errors).
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded on `nfc0`.
  - IIO sensors: `max86915` (`iio:device1`) `in_intensity_ir_raw=18682`, `in_intensity_red_raw=16002`; `sx9330` (`iio:device8`) `in_proximity0_raw=0`, `in_proximity1_raw=2965`.
  - Watchdog & CPU idle & thermals: `/sys/class/watchdog/watchdog0` `active`, `timeout=60`; C2 `cpuidle/state1/usage` active on all 8 cores (`4024..10390`); `12/12` thermal zones reporting (`29.5..56.0 °C`).
  - Modem (`s10-cp-bringup` + `ModemManager`): `s10-cp-bringup.service` `active (exited)`, `/dev/s10modem-{at0,at1,evt,net0}` present, `ModemManager` registered (`state: failed`, `failed reason: sim-missing`).
