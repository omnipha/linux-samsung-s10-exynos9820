# Galaxy S10+ (`beyond2lte`) `s2mps19-clk` (MCLK2 for `cs47l93`) and `cmu_fsys0a` Bus Clock (Issue #267)

This note documents the `s2mps19-clk` 32.768 kHz clock support for `cs47l93`
(`madera` `mclk2`) and the `cmu_fsys0a` `"bus"` clock fix on `exynos9820`
(`beyond2lte`, issue `#267`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`drivers/mfd/sec-common.c`**:
  - Added the `"s2mps19-clk"` MFD cell (`MFD_CELL_OF("s2mps19-clk", NULL, NULL, 0, 0, "samsung,s2mps19-clk")`) to `s2mps19_devs[]`.
- **`drivers/clk/clk-s2mps11.c`**:
  - Added `S2MPS19` variant support using `S2MPS19_PMIC_RTCBUF` (`0x13`), duplicating `s2mps11_clks_init` per probe and applying `CLK_IGNORE_UNUSED` so boot-enabled 32 kHz PMIC buffers remain active across init.
  - Added `"s2mps19-clk"` to `s2mps11_clk_id[]` and `"samsung,s2mps19-clk"` to `s2mps11_dt_match[]`.
- **`Documentation/devicetree/bindings/clock/samsung,s2mps11.yaml`**:
  - Added `"samsung,s2mps19-clk"` to the compatible enum.
- **`arch/arm64/configs/beyond2lte_defconfig`**:
  - Enabled `CONFIG_COMMON_CLK_S2MPS11=y`.
- **`arch/arm64/boot/dts/exynos/exynos9820-common.dtsi` & `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`**:
  - Added `s2mps19_osc: clocks` (`compatible = "samsung,s2mps19-clk"`, `#clock-cells = <1>`, `clock-output-names = "s2mps19_ap", "s2mps19_cp", "s2mps19_bt"`) under `pmic-1`.
  - Wired `clocks = <&s2mps19_osc S2MPS11_CLK_BT>;` and `clock-names = "mclk2";` on `cs47l93: codec@0` (`madera` `spi2.0`).
- **`arch/arm64/boot/dts/exynos/exynos9820.dtsi`**:
  - Fixed `cmu_fsys0a: clock-controller@10a00000` `clock-names` (`"oscclk"`, `"bus"`, `"usb31drd"`, `"usbdp_debug"`) and `clocks` (`<&oscclk>`, `<&cmu_top CLK_DOUT_CMU_FSYS0A_BUS>`, `<&cmu_top CLK_DOUT_CMU_FSYS0A_USB31DRD>`, `<&cmu_top CLK_DOUT_CMU_FSYS0A_USBDP_DEBUG>`).

---

## 2. Verification (`mb007`, `7.2.0-rc2-ga34eae39cde4`) (`measured`)

Booted cleanly on `7.2.0-rc2-ga34eae39cde4` (`tainted = 4100`, `0` Oops/BUG/WARNING
in `dmesg`, `/sys/fs/pstore` empty):

- **`s2mps19-clk` & `madera` `mclk2`**:
  - `dmesg`: `madera spi2.0: CS47L93 silicon revision 1` with `0` `Missing MCLK2, requires 32kHz clock` warnings.
  - `/sys/kernel/debug/clk/clk_summary`:
    - `s2mps19_bt`: enable count `1`, `32768 Hz`, attached to `spi2.0` (`mclk2`).
    - `s2mps19_cp`: `32768 Hz`.
    - `s2mps19_ap`: `32768 Hz`.
  - `/sys/kernel/debug/regmap/firmware:power-management:pmic-1-pmic/registers`: register `13` (`S2MPS19_PMIC_RTCBUF`) reads `45` (`0x45`, `AP32K` + `BT32K` enabled).
- **`cmu_fsys0a` bus clock**:
  - `dmesg`: `0` `exynos_arm64_register_cmu: could not enable bus clock bus; err = -2` errors.
  - `/sys/kernel/debug/clk/clk_summary`: `dout_cmu_fsys0a_bus` enable count `2` (`133333334 Hz`) bound to `10a00000.clock-controller` (`bus`), and `dout_cmu_fsys0a_usb31drd` enable count `1` (`66666667 Hz`).
  - `10b00000.phy` bound to `exynos5_usb3drd_phy`; `10c00000.usb` bound to `dwc3`.
- **Audio (`S10`, `S10Mic`, capture only — no audio output)**:
  - `/proc/asound/cards`: `0 [S10]: s10-abox - S10`, `1 [S10Mic]: s10-mic - S10Mic`.
  - `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1`: `48000` frames at `48000 Hz`, `2` channels, sample range `[-90, 173]`.
- **`iio-sensor-proxy` (`#265` cross-boot check)**:
  - `journalctl -b 0 -u iio-sensor-proxy --no-pager`: `0` `Found proximity sensor but no PROXIMITY_NEAR_LEVEL udev property` lines.
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `2/2` (`0%` packet loss).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `204` frames in `3.01s` (`67.8 fps`).
  - Bluetooth (`s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`; `lsmod | grep bnep`: `bnep 28672 2`.
  - Camera (`s5k2l4-capture` at `4032x3024` with `4` buffers): frame dequeued (`24385536` bytes, `min 0 max 373 mean 64.149 std 5.470`).
  - NFC (`s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP` + `NFC_CMD_START_POLL` + `rfreg configuration update: success`, followed by `NFC_CMD_DEV_DOWN` `EXIT=0`.
  - Display & PMIC: `card1-DSI-1` `connected`/`enabled`; `s2dos05-vdd1` `1600000 uV`, `s2dos05-vdd2` `1800000 uV`, `s2dos05-vdd5` `3000000 uV`.
  - IIO sensors: `max86915` (`iio:device1`) `in_intensity_ir_raw = 27924`; `sx9330` (`iio:device8`) `in_proximity0_raw = 0`, `in_proximity1_raw = 902`.
  - Hall sensors (`/dev/input/by-path/platform-gpio-hall-effect-sensor-event`): present (`event2`).
  - `clkout1`: `26000000 Hz`, `clk_enable_count = 1`.
  - Watchdog: `/dev/watchdog0`, `state = active`, `timeout = 60`.

### Not Measured
- Audio speaker/headphone playback (intentionally omitted).
