# Galaxy S10+ (`beyond2lte`) S2MPS20 Slave PMIC & ADC Powermeter

This note documents the Samsung `S2MPS20` slave PMIC MFD, IRQ, regulator, and ADC power/current `hwmon` support on branch `feature/s2mps20-pmic` (`415faa121eae`, tested as `7.2.0-rc2-g415faa121eae` on `mb007`).

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`include/linux/mfd/samsung/core.h`, `include/linux/mfd/samsung/irq.h`, `include/linux/mfd/samsung/s2mps20.h`**:
  - Added `S2MPS20` device type, `s2mps20` common/PMIC IRQ enums and bitmasks, and `s2mps20` register/ADC definitions.
- **`drivers/mfd/sec-acpm.c`, `drivers/mfd/sec-common.c`, `drivers/mfd/sec-irq.c`**:
  - Added `samsung,s2mps20-pmic` OF match on `acpm_chan_id = 2`, `speedy_channel = 1`, with `s2mps20_regmap_config_pmic` (`0x00..0x4c`) and `s2mps19_regmap_config_common`.
  - Registered `s2mps20-regulator` and `s2mps20-meter` MFD cells and `s2mps20` / `s2mps20-pmic` chained `regmap_irq_chip` handlers.
- **`drivers/regulator/s2mps11.c`**:
  - Added `s2mps20_regulators` (`ldo1s`, `ldo2s`, `ldo7s..ldo12s`, `buck1s`, `buck2s`) and `s2mps20-regulator` platform ID.
- **`drivers/hwmon/s2mps20-hwmon.c`, `drivers/hwmon/Kconfig`, `drivers/hwmon/Makefile`**:
  - Added `CONFIG_SENSORS_S2MPS20` (`s2mps20-meter` -> `s2mps20` hwmon) exposing `curr{1,2,3}_input` (mA), `power{1,2,3}_input` (uW), and labels `BUCK1S`, `BUCK2S`, `BUCK3S`.
- **`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`, `arch/arm64/configs/beyond2lte_defconfig`**:
  - Added `pmic-2` (`compatible = "samsung,s2mps20-pmic"`, `gpa2 5` `IRQ_TYPE_LEVEL_LOW` with `s_pmic_irq` pinctrl) and enabled `buck1s` (`s_vdd_buck1`, `450..950 mV`), `buck2s` (`s_vdd_buck2`, `900..1300 mV`), `ldo1s` (`s_vdd_ldo1`, `450..950 mV`), and `ldo2s` (`s_vdd_ldo2`, `1600..1950 mV`) as `regulator-always-on`.
  - Enabled `CONFIG_SENSORS_S2MPS20=y` in `beyond2lte_defconfig`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-g415faa121eae`) (`measured`)

Booted cleanly on `7.2.0-rc2-g415faa121eae` (`0` Oops/BUG/WARNING/Call trace/panic lines in `journalctl -k -b 0`, `/sys/fs/pstore` empty, `systemctl --failed --no-pager` `0 loaded units listed`, `tainted` `4100`):

- **`s2mps20` MFD, regmaps, and IRQs**:
  - Debugfs regmaps present: `firmware:power-management:pmic-2-common` (`0: 02`, `2: fe`) and `firmware:power-management:pmic-2-pmic` (`0x02..0x4c`, including `B1S_CTRL` `0x0e: f8`, `B1S_OUT` `0x0f: 26`, `B2S_CTRL` `0x10: d8`, `B2S_OUT` `0x11: 80`, `L1CTRL` `0x17: d2`, `L2CTRL` `0x18: ec`, `ADC_CTRL1..3` `0x49..0x4b: 2b 40 8b`).
  - `/proc/interrupts`: IRQ `139` (`gpa2 5 Level s2mps20`) and IRQ `140` (`s2mps20 0 Edge s2mps20-pmic`), `0` interrupts across boot and tests (no IRQ storm).
- **`s2mps20` regulators**:
  - `/sys/kernel/debug/regulator/regulator_summary`:
    - `s_vdd_buck1`: `537mV` (`450..950mV`, `1` open consumer)
    - `s_vdd_buck2`: `1100mV` (`900..1300mV`, `1` open consumer)
    - `s_vdd_ldo1`: `750mV` (`450..950mV`, `1` open consumer)
    - `s_vdd_ldo2`: `1800mV` (`1600..1950mV`, `1` open consumer)
    - `ldo7s..ldo12s`: registered (`1800mV`, `1000mV`, `1000mV`, `1800mV`, `1800mV`, `2800mV`)
- **`s2mps20-hwmon` (`hwmon3`, `name=s2mps20`)**:
  - Labels: `BUCK1S` (`curr1`/`power1`), `BUCK2S` (`curr2`/`power2`), `BUCK3S` (`curr3`/`power3`).
  - Idle baseline: `curr1_input=94..125` mA, `power1_input=61328..75000` uW; `curr2_input=125..141` mA, `power2_input=137890..162890` uW; `curr3_input=47` mA, `power3_input=35156` uW.
  - Under `s10-g3d-render 3` (Panfrost `Mali-G76 MC12`, `201` frames, `66.9 fps`): `BUCK1S` rose to `curr1_input=313` mA, `power1_input=181835` uW (`BUCK2S` `250` mA / `270800` uW) and returned to `curr1_input=125` mA / `power1_input=75000` uW once idle.
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, 5 GHz link active.
  - MFC (`tools/s10-mfc/s10-mfc-test`): all 6 H.264/HEVC encode+decode pipelines (`128x128`, `1920x1080`, `3840x2160`) passed.
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - Camera (`s5k2l4-capture`): `4032x3024` `BA10` capture succeeded (`24385536` bytes, `frame_min_10bit=0`, `frame_max_10bit=428`, `frame_mean_10bit=64.183`, `0` errors).
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded on `nfc0`.
  - IIO sensors: `max86915` (`117252`, `123792`, `18328`, `15732`) and `sx9330` (`0`, `0`, `2836`, `3139`) present and readable.
  - USB/Type-C (`max77705-usbc`, `typec/port0`): `ONLINE=1`, `USB_TYPE=C [PD]`, `VOLTAGE_NOW=9000000`, `CURRENT_MAX=3000000`.
  - Watchdog & CPU idle & thermals: `/dev/watchdog0` present, C2 `cpuidle/state1/usage` active (`8067` on `cpu0`), `12/12` thermal zones reporting (`29.5..56.0 °C`).
  - Modem (`s10-cp-bringup.service`): `active (exited)` with `s10modemd.py` running.
