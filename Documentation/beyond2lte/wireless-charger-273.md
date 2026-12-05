# Galaxy S10+ (`beyond2lte`) Wireless Charger IDT P9320 & MAX77705 UNO Boost (Issue #273)

This note documents the `usi_cmgp3_i2c` / `hsi2c46` (`15d70000.i2c`) DT wiring,
`wc-uno-vbus` UNO boost regulator in `max77705_charger`, and IDT P9320 wireless
charger driver (`s10-mfc-charger`, `CONFIG_CHARGER_S10_MFC=m`) on `beyond2lte`
(issue `#273`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`arch/arm64/boot/dts/exynos/exynos9820-pinctrl.dtsi` & `exynos9820.dtsi`**:
  - Added `hsi2c46_bus` (`gpm14-0`, `gpm15-0`, `EXYNOS_PIN_FUNC_3`) and disabled `usi_cmgp3_i2c` (`15d700c0.usi`, `sysreg_cmgp 0x2034`) / `hsi2c46` (`15d70000.i2c`, `GIC_SPI 83`, clocks `CLK_GOUT_CMGP_I2C_CMGP3_PCLK` and `CLK_GOUT_CMGP_I2C_CMGP3_IPCLK`).
- **`drivers/power/supply/max77705_charger.c` & `exynos9820-common.dtsi`**:
  - Added `wc-uno-vbus` (`max77705_wc_uno`, `5000000 uV` fixed) regulator toggling `MAX77705_BOOST_MASK` (`BIT(3)`) in `MAX77705_MODE` without `OTG` (`BIT(1)`), keeping `CHG`/`BUCK` bits intact (`0x05 -> 0x0d`), and mutually excluding `usb-otg-vbus` and `WCIN_OK`.
- **`drivers/power/supply/s10-mfc-charger.c` (`CONFIG_CHARGER_S10_MFC=m`)**:
  - Added I2C driver (`idt,mfc-charger`, `idt,p9320`) for the IDT P9320 wireless power transceiver, ported from Samsung Electronics' GPL `mfc_charger.c` / `mfc_charger.h`.
  - Manages `uno-supply` (`wc-uno-vbus`), `wpc-det-gpios` (`gpa2-0`), `wpc-int-gpios` (`gpa3-1`), and `mst-pwr-en-gpios` (`gpg3-5`), registers `power_supply` `"wireless"` (`POWER_SUPPLY_TYPE_WIRELESS`), and exposes sysfs attributes under `/sys/bus/i2c/devices/7-003b/`: `tx_enable`, `chip_id`, `fw_version`, and `telemetry`.
- **`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts` & `arch/arm64/configs/beyond2lte_defconfig`**:
  - Added `wpc_det` (`gpa2-0`), `wpc_int` (`gpa3-1`), enabled `&usi_cmgp3_i2c` / `hsi2c46`, and added `mfc_charger: wireless-charger@3b`.
  - Enabled `CONFIG_CHARGER_S10_MFC=m`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-g91d7d79e4f1b`) (`measured`)

Booted cleanly on `7.2.0-rc2-g91d7d79e4f1b` (`tainted = 4100`, `0` Oops/BUG/WARNING
in `dmesg`, `/sys/fs/pstore` empty):

- **Bus, regulator, and standby probe**:
  - `15d700c0.usi` bound to `exynos-usi`; `15d70000.i2c` bound to `exynos5-hsi2c` (`i2c-7`).
  - `max77705-charger` registered both `usb-otg-vbus` (`regulator.10`, `5000000 uV`, `disabled`) and `wc-uno-vbus` (`regulator.11`, `5000000 uV`, `disabled`).
  - `s10-mfc-charger 7-003b`: `IDT P9320 wireless charger ready (standby)`; `/sys/class/power_supply/wireless` registered (`type=Wireless`, `model_name=IDT P9320`, `manufacturer=IDT/Renesas`, `online=0`, `present=0`).
- **UNO boost power-up (`tx_enable` `0 -> 1 -> 0`)**:
  - Writing `1` to `/sys/bus/i2c/devices/7-003b/tx_enable` enabled `wc-uno-vbus` (`state=enabled`, `5000000 uV`) while `usb-otg-vbus` remained `disabled` and USB/CHGIN stayed uninterrupted (`max77705-charger` `online=1`).
  - `dmesg`: `s10-mfc-charger 7-003b: P9320 powered via UNO: chip_id=0x20 rev=8 fw=0000.0144 prmc=0x0042`.
  - Sysfs verification while `tx_enable=1`:
    - `chip_id`: `0x20 rev=8`
    - `fw_version`: `major=0x0000 minor=0x0144 prmc=0x0042`
    - `telemetry`: `op_mode=0 vout_mv=0 vrect_mv=0 iout_ma=0 die_temp_c=0 op_freq_khz=0 tx_min_khz=0 tx_max_khz=0`
    - `power_supply/wireless`: `present=1`, `online=0`, `voltage_now=0`, `current_now=0`, `temp=0`.
  - Writing `0` to `tx_enable` disabled `wc-uno-vbus` (`state=disabled`), returned `present=0`, and kept cached `chip_id` (`0x20 rev=8`) and `fw_version` (`major=0x0000 minor=0x0144 prmc=0x0042`) readable while unpowered.
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `2/2` (`0%` packet loss, `3.565 ms` avg).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `201` frames in `3.01s` (`66.8 fps`).
  - Bluetooth (`s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`; `bnep` loaded.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded.
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`; `s2dos05-vdd1` `1600000 uV`, `s2dos05-vdd2` `1800000 uV`, `s2dos05-vdd5` `3000000 uV`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=25346`; `sx9330` `in_proximity0_raw=0`, `in_proximity1_raw=563`; `GPIO Hall Effect Sensor` present.
  - Watchdog: `/dev/watchdog0`, `state=active`, `timeout=60`.
  - Audio capture (no output): `S10Mic` present; `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.
  - Camera & OIS: `s5k2l4-capture-onboot` succeeded (`6096384` bytes, `frame_mean_10bit=64.067`); `s10-ois-mcu` (`4-0051`) `hw=CDA1 fw=MA1M`.

### Not Measured
- External Qi charging pad RX (`wpc_det` / `WCIN_OK` / `online=1`) and reverse wireless power sharing TX coil transfer to a receiver device (physical Qi pad / RX device required).
