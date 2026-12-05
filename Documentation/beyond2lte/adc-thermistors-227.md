# Exynos 9820 CMGP ADC (`15c40000.adc`) & Board Thermistors on `beyond2lte` (Issue #227)

In-tree support for the Exynos 9820 CMGP 12-bit 10-channel ADC (`exynos_adc`
`exynos_adc_v3_data`) and the 6 `beyond2lte` board NTC thermistors via
`generic-adc-thermal` for
[#227](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/227) on
Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, unit `mb007`).

---

## 1. Implementation Summary (`in-tree`)

- **`drivers/iio/adc/exynos_adc.c` & `Documentation/devicetree/bindings/iio/adc/samsung,exynos-adc.yaml`**:
  - Added `exynos_adc_v3_data` (`samsung,exynos9820-adc`, `samsung,exynos-adc-v3`):
    - `num_channels = MAX_ADC_V2_CHANNELS` (`10`), `mask = ADC_DATX_MASK` (12-bit).
    - `dat_offset = ADC_V3_DAT_OFFSET` (`0x08`) read in `exynos_adc_isr`.
    - `optional_vdd = true` (`devm_regulator_get_optional` when no `vdd-supply` is
      wired in DT; `IIO_CHAN_INFO_SCALE` returns `-EINVAL`, so `generic-adc-thermal`'s
      `iio_read_channel_processed()` uses raw 12-bit counts directly against the
      vendor raw-ADC lookup tables).
    - `exynos_adc_v3_init_hw()` / `exynos_adc_v3_exit_hw()` using
      `ADC_V2_CON1_SOFT_NON_RESET` and `ADC_V2_CON2_C_TIME(6)`.
- **`arch/arm64/boot/dts/exynos/exynos9820.dtsi`**:
  - Added `exynos_adc: adc@15c40000` (`compatible = "samsung,exynos9820-adc"`,
    `GIC_SPI 84`, clock `<&cmu_cmgp CLK_GOUT_CMGP_ADC_CMGP_PCLK_S0>`, `status = "disabled"`).
- **`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts` & `beyond2lte_defconfig`**:
  - Enabled `&exynos_adc` and wired 6 `generic-adc-thermal` nodes + `thermal-zones`
    (`ap-thermal` ch 0, `usb-thermal` ch 1, `wf-thermal` ch 2, `chg-thermal` ch 3,
    `wpc-thermal` ch 4, `pa-thermal` ch 7) using the LineageOS GPL
    `exynos9820-beyond2lte_eur_open_26.dts` lookup tables.
  - Enabled `CONFIG_GENERIC_ADC_THERMAL=m` (`thermal_generic_adc` module).

---

## 2. Measured Verification on `mb007` (`7.2.0-rc2-g94d37485c18a`)

### 2.1 IIO Devices & Raw ADC Channels

- `/sys/bus/iio/devices/iio:device0` (`15c40000.adc`) exposed `in_voltage0_raw`..`in_voltage9_raw`:
  - `in_voltage0_raw`: `988` (`ap`)
  - `in_voltage1_raw`: `1689` (`usb`)
  - `in_voltage2_raw`: `1421` (`wf`)
  - `in_voltage3_raw`: `1298` (`chg`)
  - `in_voltage4_raw`: `1657` (`wpc`)
  - `in_voltage5_raw`: `0`
  - `in_voltage6_raw`: `0`
  - `in_voltage7_raw`: `2624` (`pa`)
  - `in_voltage8_raw`: `213`
  - `in_voltage9_raw`: `2740`
- `/sys/bus/iio/devices/iio:device1..6`: `thermal-sensor-{ap,usb,wf,chg,wpc,pa}` (`in_temp_input`).

### 2.2 Thermal Zones at Idle & Under Load

Existing `thermal_zone0..5` preserved alongside new `thermal_zone6..11`:
- Initial idle read:
  - `thermal_zone0` (`max170xx_battery`): `29500` m°C
  - `thermal_zone1..3` (`cpucl2/1/0-thermal`): `60000` / `61000` / `62000` m°C
  - `thermal_zone4..5` (`g3d-thermal`, `isp-thermal`): `52000` / `53000` m°C
  - `thermal_zone6` (`ap-thermal`): `48941` m°C
  - `thermal_zone7` (`usb-thermal`): `31928` m°C
  - `thermal_zone8` (`wf-thermal`): `37487` m°C
  - `thermal_zone9` (`chg-thermal`): `41135` m°C
  - `thermal_zone10` (`wpc-thermal`): `33019` m°C
  - `thermal_zone11` (`pa-thermal`): `36860` m°C
- 8s CPU (`6x yes`) + GPU (`s10-g3d-render 8`, `570` frames / `8.01s` = `71.2 fps`) load test:
  - `ap-thermal`: `45088` -> `50173` m°C (`+5.085 °C`)
  - `chg-thermal`: `40837` -> `41243` m°C (`+0.406 °C`)
  - `pa-thermal`: `36909` -> `36981` m°C (`+0.072 °C`)

### 2.3 Suspend/Resume (`s2idle`) & Companion Checks

- `rtcwake -m mem -s 3`: `rc=0`, `/sys/power/suspend_stats/success` `0 -> 1`.
- Post-resume reads succeeded: `in_voltage0_raw = 1042`, `in_voltage7_raw = 2632`,
  `ap-thermal = 47676`, `usb-thermal = 32258`, `wf-thermal = 37383`,
  `chg-thermal = 41243`, `wpc-thermal = 33217`, `pa-thermal = 37174` m°C.
- Companions verified on the same boot: `wlan0` `UP`/`DORMANT`, C2 `cpuidle/state1`
  active on all 8 CPUs (`4644`..`10226` transitions), `s10-g3d-render` `67.1 fps` /
  `71.2 fps`, `s5k3j1-capture --check-only` `rc=0`.
