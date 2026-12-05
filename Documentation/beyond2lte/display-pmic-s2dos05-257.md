# S2DOS05 Display Companion PMIC (`hsi2c44@15d50000`, `beyond2lte`, Issue #257)

The Samsung S2DOS05 AMOLED display companion PMIC (`5-0060`, `hsi2c44@15d50000`
under `usi_cmgp2_i2c@15d500c0`) on `beyond2lte` (`mb007`) is driven by the
in-tree mainline drivers `drivers/mfd/sec-i2c.c` (`sec-pmic-i2c`,
`CONFIG_MFD_SEC_I2C=y`) and `drivers/regulator/s2dos05-regulator.c`
(`s2dos05-regulator`, `CONFIG_REGULATOR_S2DOS05=y`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Hardware Wiring (`in-tree` + `measured`)

- **USI & I2C Controller**:
  - `usi_cmgp2_i2c: usi@15d500c0` (`samsung,exynos850-usi`,
    `samsung,mode = <USI_MODE_I2C>`, `samsung,clkreq-on`,
    `samsung,sysreg = <&sysreg_cmgp 0x2024>`) (`in-tree`).
  - `hsi2c44: i2c@15d50000` (`samsung,exynosautov9-hsi2c`, `clock-frequency = <100000>`,
    `GIC_SPI 81` -> IRQ `107` / `GIC-0 113 Level 15d50000.i2c`, `402` interrupts
    observed in `/proc/interrupts`) (`in-tree` + `measured`).
- **Clocks** (`in-tree` + `measured`):
  - `gout_cmgp_i2c_cmgp2_pclk` (`400000000 Hz` `measured`).
  - `gout_cmgp_i2c_cmgp2_ipclk` (`400000000 Hz` `measured`).
- **Pinctrl (`&pinctrl_cmgp`)** (`in-tree`):
  - `hsi2c44_bus`: `gpm10-0`, `gpm11-0`, `EXYNOS_PIN_FUNC_3`,
    `EXYNOS_PIN_PULL_NONE`, `EXYNOS7_PIN_DRV_LV1`.
- **S2DOS05 Regulators (`pmic@60`)** (`in-tree`):
  - `ldo1` (`s2dos05-vdd2`): `1800000..1800000 uV`, `regulator-boot-on`,
    `regulator-always-on`.
  - `ldo4` (`s2dos05-vdd5`): `3000000..3000000 uV`, `regulator-boot-on`,
    `regulator-always-on`.
  - `buck` (`s2dos05-vdd1`): `1500000..1600000 uV`, `regulator-boot-on`,
    `regulator-always-on`.
  - `always-on` + `boot-on` are set so `regulator_init_complete()` does not
    power down the active AMOLED panel rails.

---

## 2. Clean-Boot Verification (`mb007`, `7.2.0-rc2-g78c41b7338a4`) (`measured`)

Booted cleanly on `7.2.0-rc2-g78c41b7338a4` (`tainted = 4100`, `0` Oops/BUG/WARNING,
`/sys/fs/pstore` empty):

- **Device & Driver Binding**:
  - `/sys/bus/i2c/devices/5-0060` bound to `sec-pmic-i2c`
    (`OF_COMPATIBLE_0=samsung,s2dos05`) with `s2dos05-regulator` child device.
- **Live Regulator Readback**:
  - `regulator.5` (`s2dos05-vdd2` / `ldo1`): `enabled`, `1800000 uV` (`1800000..1800000`).
  - `regulator.6` (`ldo2`, undeclared in DT): `disabled`, `1800000 uV`.
  - `regulator.7` (`ldo3`, undeclared in DT): `disabled`, `3000000 uV`.
  - `regulator.8` (`s2dos05-vdd5` / `ldo4`): `enabled`, `3000000 uV` (`3000000..3000000`).
  - `regulator.9` (`s2dos05-vdd1` / `buck`): `enabled`, `1600000 uV` (`1500000..1600000`).
- **Display & Touchscreen**:
  - `exynos9820-decon 19030000.display-controller`: `fb0: exynosdrmfb`,
    `card1-DSI-1` `connected` / `enabled`, mode `1440x3040`.
  - `backlight/s10-panel`: `brightness = 78` (`max_brightness = 255`).
  - `s6sy761` (`0-0048`): bound as `input2`.
- **Companion checks on the same boot**:
  - `wlan0`: `UP` (`LOWER_UP`), gateway ping `2/2` (`0%` packet loss).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `204` frames in `3.01s` (`67.8 fps`).
  - Bluetooth (`s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - Camera (`s5k2l4-capture-onboot`): `2016x1512` raw capture `rc=0` (`6096384` bytes).
  - IIO sensors: `max86915` (`iio:device1`) `in_intensity_ir_raw = 16423`;
    `sx9330` (`iio:device8`) `in_proximity0_raw = 0`, `in_proximity1_raw = 3411`.
  - Watchdog: `/dev/watchdog0` (`S3C2410 Watchdog`), `state = active`, `timeout = 60`.
