# Galaxy S10+ (`beyond2lte`) Camera OIS MCU & Variable Aperture (Issue #271)

This note documents the `PERIC1_USI17_USI` clock addition, `usi_ois` /
`hsi2c37` (`10990000.i2c`) DT wiring, and STM32 OIS & variable aperture MCU
driver (`s10-ois-mcu`, `CONFIG_VIDEO_S10_OIS_MCU=m`) on `beyond2lte`
(issue `#271`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`drivers/clk/samsung/clk-exynos9820.c` & `include/dt-bindings/clock/exynos9820.h`**:
  - Added `CLK_MOUT_PERIC1_USI17_USI`, `CLK_DOUT_PERIC1_USI17_USI`, `CLK_GOUT_PERIC1_USI17_USI_IPCLK`, and `CLK_GOUT_PERIC1_USI17_USI_PCLK` (`USI17_USI` offsets `0x02c0` mux, `0x1834` div, `0x2118`/`0x211c` gates).
- **`arch/arm64/boot/dts/exynos/exynos9820.dtsi` & `exynos9820-pinctrl.dtsi`**:
  - Added `hsi2c37_bus` (`gph0-4`, `gph0-5`) and disabled `usi_ois` (`109900c0.usi`, `sysreg_peric1 0x104c`) / `hsi2c37` (`10990000.i2c`, `GIC_SPI 427`).
- **`drivers/media/platform/samsung/exynos9820-camera/s10-ois-mcu.c`** (`CONFIG_VIDEO_S10_OIS_MCU=m`):
  - STM32 OIS & rear variable aperture MCU driver (`compatible = "samsung,s10-ois-mcu"`), ported from `fimc-is-device-ois_mcu.c`.
  - Manages `vddd` (`s2mpb02_ldo10`), `vm` (`s2mpb03_ldo7`), optional `vddio` (`s2mpb03_ldo3`), optional `vddaf` (`s2mpb02_ldo14`), `reset`/`boot0` GPIOs, `s10-cam-bus` pinctrl, and runtime PM (`500 ms` autosuspend).
  - Exposes sysfs attributes under `/sys/bus/i2c/devices/4-0051/`: `fw_version`, `ois_select`, `ois_mode`, `aperture`, `aperture_hall`, `gyro_selftest`, and `ois_sine_test`.
- **`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts` & `arch/arm64/configs/beyond2lte_defconfig`**:
  - Added `s2mpb02_ldo10` (`VDDD_1.8V_OIS`, `1.8 V`), `s2mpb03_ldo7` (`VDD_VM_2.8V_OIS`, `2.8 V`), `s10_ois_i2c_idle`/`s10_ois_i2c_active` (`gph0-4`/`gph0-5`), and `ois_mcu: mcu@51` on `hsi2c37`.
  - Enabled `CONFIG_VIDEO_S10_OIS_MCU=m`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-g1eb3349265a7`) (`measured`)

Booted cleanly on `7.2.0-rc2-g1eb3349265a7` (`tainted = 4100`, `0` Oops/BUG/WARNING
in `dmesg`, `/sys/fs/pstore` empty):

- **OIS MCU probe, regulators, and runtime PM**:
  - `s10-ois-mcu 4-0051`: `OIS MCU ready (hw=CDA1 fw=MA1M)`.
  - `fw_version`: `hw=CDA1 fw=MA1M`.
  - `power/runtime_status`: autosuspends to `suspended` after `500 ms` idle; all four OIS rails (`VDDD_1.8V_OIS` `1800000 uV`, `VDDAF_COMMON_CAM` `3300000 uV`, `VDDIO_1.8V_CAM` `1800000 uV`, `VDD_VM_2.8V_OIS` `2800000 uV`) transition cleanly `enabled` <-> `disabled` across active/suspended states.
- **OIS modes (`ois_mode`)**:
  - Transitions `off -> centering -> still -> video -> off` succeeded; `runtime_status` stayed `active` while mode != `off` and returned to `suspended` after `off`.
- **Rear variable aperture (`aperture`, `aperture_hall`, and optical `s5k2l4-capture`)**:
  - Initial `aperture_hall`: `0x03f7` (`f/2.4` mechanical state); writing `2.4` read `ap=2.4`, `aperture_hall=0x03f6`; writing `1.5` read `ap=1.5`, `aperture_hall=0x0017` (`0x000f`–`0x0017` range across cycles).
  - Optical flux verification via `s5k2l4-capture` at fixed `exposure=6000`, `gain=512` under steady `white:torch` illumination:
    - `f/1.5` (`aperture_hall=0x0015`): `frame_mean_10bit=116.946`, `std=25.735`, `>70: 99.468%` (`52.95` ADU above `64`-LSB black level).
    - `f/2.4` (`aperture_hall=0x03f6`): `frame_mean_10bit=89.690`, `std=13.615`, `>70: 94.337%` (`25.69` ADU above `64`-LSB black level).
    - Measured net light ratio `f/1.5` vs `f/2.4`: `2.06x` (`aperture` restored to `1.5` afterwards).
- **Actuator sine-wave test (`ois_sine_test`) and gyro self-test (`gyro_selftest`)**:
  - `ois_sine_test` (`threshold=50`): `result=0x00 sinx=0 siny=0 sinx_cnt=0 siny_cnt=0` (passing for both `ois_select=1` wide, `2` tele, and `3` both; direct I2C verification at strict `threshold=1` confirmed both wide `0x00C0..0x00C7` `358, 368, 27, 27` and tele `0x00E4..0x00EB` `350, 371, 36, 42` actuators drive and report sine oscillation).
  - `gyro_selftest`: returned `status=160 gstlog0=0 gstlog1=0` (`0x0004` already reads `0x20` on `mb007` after reset, becoming `0xA0` after `0x0014=0x08`, including with `ak7374_tele` (`VDDAF_2.8V_SUB`) and `s5k2l4` powered).
- **Camera, AF, and EEPROM regression checks**:
  - All 5 camera sensors (`*-capture-onboot`, `rc=0`):
    - `s5k2l4`: `6096384` bytes (`min 35 max 215 mean 64.080 std 3.953`).
    - `s5k3j1`: `4990464` bytes (`min 50 max 375 mean 66.169 std 3.461`).
    - `s5k3p9`: `7962624` bytes (`min 49 max 86 mean 64.072 std 2.057`).
    - `s5k3m3`: `6096384` bytes (`min 34 max 148 mean 64.612 std 3.074`).
    - `s5k4ha`: `884736` bytes (`min 53 max 82 mean 64.727 std 2.255`).
  - `s10-focus-sweep`: `s5k2l4` (`best_pos=100`, `best_lap=316.497`, `ratio=1.0125`); `s5k3j1` (`best_pos=200`, `best_lap=23.377`, `ratio=1.0172`).
  - All 3 camera EEPROMs (`nvmem` full reads, `0` errors, all returned to `suspended`):
    - `rear-cam-eeprom` (`65536` bytes), `rear2-cam-eeprom` (`16384` bytes), `front-cam-eeprom` (`16384` bytes).
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `2/2` (`0%` packet loss).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `205` frames in `3.00s` (`68.3 fps`).
  - Bluetooth (`s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`; `bnep` loaded.
  - NFC (`s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded.
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`; `s2dos05-vdd1` `1600000 uV`, `s2dos05-vdd2` `1800000 uV`, `s2dos05-vdd5` `3000000 uV`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=25153`; `sx9330` `in_proximity0_raw=0`, `in_proximity1_raw=1233`; `gpio-hall-effect-sensor` present.
  - Watchdog: `/dev/watchdog0`, `state=active`, `timeout=60`.
  - Audio capture (no output): `S10Mic` present; `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.

### Not Measured
- Audio speaker/headphone playback (intentionally omitted).
- Live OIS image stabilization during physical camera motion / video capture.
- Root cause of `0x0004` bit 5 (`0x20`) gyro flag on `mb007` (`gyro_selftest` `status=160`).
