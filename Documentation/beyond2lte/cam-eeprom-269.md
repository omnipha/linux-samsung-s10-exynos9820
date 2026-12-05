# Galaxy S10+ (`beyond2lte`) Camera Calibration EEPROMs & Shared Bus Pinctrl (Issue #269)

This note documents the read-only camera calibration EEPROM NVMEM driver
(`s10-cam-eeprom`), shared per-adapter camera I2C pinctrl refcounting
(`s10-cam-bus`), and `beyond2lte` DTS wiring (issue `#269`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`drivers/media/platform/samsung/exynos9820-camera/s10-cam-bus.c` & `s10-cam-bus.h`** (`CONFIG_S10_CAM_BUS`):
  - Extracted per-adapter `"default"` (idle input) and `"camera-on"` (active HSI2C) pinctrl refcounting into `s10_cam_bus_pins_get()`, `s10_cam_bus_pins_acquire()`, and `s10_cam_bus_pins_release()`.
  - Updated `s5k-cis.c` and `ak7374.c` to share `s10-cam-bus` instead of holding independent `pinctrl` handles on shared adapters.
- **`drivers/media/platform/samsung/exynos9820-camera/s10-cam-eeprom.c`** (`CONFIG_NVMEM_S10_CAM_EEPROM=m`):
  - Added read-only NVMEM I2C EEPROM driver (`compatible = "samsung,s10-cam-eeprom"`, `read_only = true`, `root_only = true`, 16-bit big-endian addressing, `64`-byte read chunks).
  - Sequences `vddio` and optional `shared-io` supplies plus `s10-cam-bus` pins under runtime PM with `200 ms` autosuspend (`S10_EEPROM_AUTOSUSPEND_MS`).
- **`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`**:
  - `rear2_eeprom: eeprom@51` (`label = "rear2-cam-eeprom"`, `size = <0x4000>`, `vddio-supply = <&s2mpb02_ldo8>`, `shared-io-supply = <&s2mpb02_ldo6>`) on `hsi2c_cam1` (`10870000.i2c`).
  - `rear_eeprom: eeprom@50` (`label = "rear-cam-eeprom"`, `size = <0x10000>`, `vddio-supply = <&s2mpb03_ldo3>`, `shared-io-supply = <&s2mpb02_ldo7>`) on `hsi2c_cam3` (`10890000.i2c`).
  - `front_eeprom: eeprom@51` (`label = "front-cam-eeprom"`, `size = <0x4000>`, `vddio-supply = <&s2mpb02_ldo6>`) on `hsi2c_usi08` (`108f0000.i2c`).
- **`arch/arm64/configs/beyond2lte_defconfig`**:
  - Enabled `CONFIG_NVMEM_S10_CAM_EEPROM=m` (which selects `CONFIG_S10_CAM_BUS`).

---

## 2. Verification (`mb007`, `7.2.0-rc2-g6bbf75b68d0d`) (`measured`)

Booted cleanly on `7.2.0-rc2-g6bbf75b68d0d` (`tainted = 4100`, `0` Oops/BUG/WARNING
in `dmesg`, `/sys/fs/pstore` empty):

- **NVMEM probe, deterministic full readback, and runtime PM**:
  - `rear-cam-eeprom` (`12-0050`, `65536` bytes): two full reads in `6.670s` and `6.672s`, identical content (`non_ff=39216`, `non_00=53094`), `runtime_status` `suspended -> active -> suspended`.
  - `rear2-cam-eeprom` (`9-0051`, `16384` bytes): two full reads in `1.567s` and `1.578s`, identical content (`non_ff=6213`, `non_00=15430`), `runtime_status` `suspended -> active -> suspended`.
  - `front-cam-eeprom` (`13-0051`, `16384` bytes): two full reads in `1.659s` and `1.688s`, identical content (`non_ff=11303`, `non_00=12351`), `runtime_status` `suspended -> active -> suspended`.
  - `0` I2C errors (`-ETIMEDOUT`/`-ENXIO`) across all reads.
- **All 5 camera sensors (`*-capture-onboot`, `rc=0`)**:
  - `s5k2l4`: `6096384` bytes (`min 33 max 220 mean 64.076 std 3.951`).
  - `s5k3j1`: `4990464` bytes (`min 50 max 384 mean 66.461 std 3.588`).
  - `s5k3p9`: `7962624` bytes (`min 47 max 86 mean 64.077 std 2.059`).
  - `s5k3m3`: `6096384` bytes (`min 34 max 155 mean 64.584 std 3.073`).
  - `s5k4ha`: `884736` bytes (`min 51 max 89 mean 64.831 std 2.266`).
- **Concurrent shared-bus AF/capture + EEPROM reads (`s10-cam-bus`)**:
  - `hsi2c_cam3`: `s10-focus-sweep s5k2l4 --min 100 --max 600 --step 100` (`rc=0`, `best_pos=100`, `best_lap=315.513`) concurrently with full `65536`-byte `rear-cam-eeprom` read (`6.634s`, identical hash).
  - `hsi2c_usi08`: `s10-focus-sweep s5k3j1 --min 100 --max 600 --step 100` (`rc=0`, `best_pos=100`, `best_lap=23.177`) concurrently with full `16384`-byte `front-cam-eeprom` read (`1.681s`, identical hash).
  - `hsi2c_cam1`: `s5k3p9-capture` (`rc=0`, `mean 64.047`, `std 2.057`, `max 90`) concurrently with full `16384`-byte `rear2-cam-eeprom` read (`1.705s`, identical hash).
  - All three EEPROMs returned to `runtime_status = suspended` afterwards with `0` `dmesg` errors.
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `2/2` (`0%` packet loss).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `208` frames in `3.00s` (`69.3 fps`).
  - Bluetooth (`s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`; `bnep` loaded.
  - NFC (`s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded.
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`/`enabled`; `s2dos05-vdd1` `1600000 uV`, `s2dos05-vdd2` `1800000 uV`, `s2dos05-vdd5` `3000000 uV`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw = 24758`; `sx9330` `in_proximity0_raw = 0`, `in_proximity1_raw = 2656`; `platform-gpio-hall-effect-sensor-event` present.
  - Watchdog: `/dev/watchdog0`, `state=active`, `timeout=60`.
  - Audio capture (no output): `S10` and `S10Mic` present; `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.

### Not Measured
- Audio speaker/headphone playback (intentionally omitted).
- Calibration payload semantic parsing (CRC/shading/PDAF tables left to userspace/libcamera).
