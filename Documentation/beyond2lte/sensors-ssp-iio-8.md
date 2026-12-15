# BCM47752 SSP In-Kernel IIO Sensor Bridge on `beyond2lte` (Issue #8)

In-kernel Linux IIO bridge (`drivers/iio/common/ssp_sensors/ssp_bcm477x_iio.c`,
`drivers/iio/common/ssp_sensors/ssp_bcm477x_iio.h`,
`drivers/iio/common/ssp_sensors/ssp_bcm477x_core.c`) and DT `mount-matrix`
(`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`) for
[#8](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/8) on
Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, unit `mb007`).

Every statement below is labeled by evidence class: **measured** (directly
observed on `mb007` running `7.2.0-rc2-ge7e36c85bb43`), **in-tree** (verified in
source code), **stock** (LineageOS `exynos9820` `ssp_bbd.c` / `ssp_i2c.c`), or
**not measured** (requires outdoor sky view or physical device movement).

---

## 1. Implementation Summary (`in-tree`)

- **Core transport hook (`drivers/iio/common/ssp_sensors/ssp_bcm477x_core.c`)**:
  - `bcm477x_probe()` creates the IIO bridge via `bcm477x_iio_create(&spi->dev, bcm477x_iio_send_ssp, priv)`.
  - `bcm477x_iio_send_ssp()` frames `[u16 len_le][ssp_payload]` and enqueues it to `/dev/bbd_sensor` when `esw_ready` is set and `/dev/bbd_sensor` is open.
  - `bcm477x_tl_on_rpc()` forwards incoming BBD RPC `0x21` (`BCM477X_RPC_SENSOR_RESPONSE`) payloads to `bcm477x_iio_on_rpc_response()`.
  - `ESW:READY` triggers `bcm477x_iio_on_esw_ready()`; `ESW:NOTREADY`, `ESW:CRASHED`, `BBD:RESET_REQ`, `LHD:STOP`, `/dev/ttyBCM` release, and `/dev/bbd_sensor` release trigger `bcm477x_iio_on_esw_down()`.
  - `patch_firmware` module parameter has mode `0644` so userspace can select `/lib/firmware/bcm_sensorhub_a1.patch` at runtime before starting `lhd`.
- **IIO bridge (`drivers/iio/common/ssp_sensors/ssp_bcm477x_iio.c`)**:
  - Uses `system_dfl_wq` (no deprecated `system_wq`).
  - On `ESW:READY`, queries `SSP_MSG_WHOAMI` (`0x0f`), `SSP_MSG_FIRMWARE_REV` (`0xf0`), and `SSP_MSG_SENSOR_SCANNING` (`0xf4`), then registers supported IIO devices out of:
    - `ssp-bcm477x-accel` (`SSP_SENSOR_ACCEL = 0`, with `in_mount_matrix` from DT)
    - `ssp-bcm477x-gyro` (`SSP_SENSOR_GYRO = 1`)
    - `ssp-bcm477x-magn` (`SSP_SENSOR_MAGN = 4`)
    - `ssp-bcm477x-press` (`SSP_SENSOR_PRESS = 5`, pressure + temperature)
    - `ssp-bcm477x-prox` (`SSP_SENSOR_PROX = 7`, `in_proximity_raw` + `in_proximity_nearlevel = 128`)
    - `ssp-bcm477x-als` (`SSP_SENSOR_LIGHT = 9`, `in_illuminance_input` + RGBC raw channels)
  - Sensors are enabled on demand (`SSP_MSG_BYPASS_SENSOR_ADD` `0xa1`, default delay `50 ms`) when read and auto-disabled (`SSP_MSG_BYPASS_SENSOR_RM` `0xa2`) after `5000 ms` (`SSP_IDLE_DISABLE_MS`) of inactivity.
- **Device tree (`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`)**:
  - Added `mount-matrix = "-1", "0", "0", "0", "1", "0", "0", "0", "-1";` on `&sensorhub`, matching `brcm,acc-position = <4>` (`-X, +Y, -Z`).

---

## 2. Live Measurements on `7.2.0-rc2-ge7e36c85bb43` (`measured`)

1. **Module parameter & bring-up with `lhd`**:
   - `/sys/module/ssp_bcm477x/parameters/patch_firmware` mode `644`; writing `bcm_sensorhub_a1.patch` loaded `909780` bytes via `/dev/bbd_patch`.
   - `dmesg`: `bcm477x-ssi spi17.0: SSP IIO bridge ready (whoami=0x55 fw=22072000 scanning=0x00050f773f07f6bf)`.
   - All 6 IIO devices registered:
     - `iio:device0`: `ssp-bcm477x-accel` (`in_mount_matrix`: `-1, 0, 0; 0, 1, 0; 0, 0, -1`)
     - `iio:device1`: `ssp-bcm477x-gyro`
     - `iio:device2`: `ssp-bcm477x-magn`
     - `iio:device3`: `ssp-bcm477x-press`
     - `iio:device4`: `ssp-bcm477x-prox`
     - `iio:device5`: `ssp-bcm477x-als`
2. **Sysfs readings across all 6 sensors**:
   - `accel`: `raw = (-7, -50, -4147)`, `scale = 0.002394202` (~`-9.93 m/s^2` raw Z -> `+9.93 m/s^2` after `mount-matrix`)
   - `gyro`: `raw = (142, -157, 724)`, `scale = 0.000017453`
   - `magn`: `raw = (-284, -717, 3268)`, `scale = 0.000150000`
   - `press`: `in_pressure_input = 103.268334960`, `in_temp_input = 30810` (`30.81 C`)
   - `prox`: `in_proximity_raw = 0`, `in_proximity_nearlevel = 128`
   - `als`: `in_illuminance_input = 50`, `r/g/b/c = 63 13 148 30`
3. **`iio-sensor-proxy` & `monitor-sensor`**:
   - Udev automatically started `iio-sensor-proxy.service` (`active (running)`).
   - `monitor-sensor` reported:
     - `Has accelerometer (orientation: undefined, tilt: face-up)`
     - `Has ambient light sensor` (`48.0..50.0 lux`)
     - `Has proximity sensor (near: 0)`
4. **Idle auto-disable & re-enable**:
   - With `iio-sensor-proxy` stopped for 6.5 s, `rx_sensor_rpcs` remained steady at `1547 -> 1547` over a 2 s observation window.
   - Reading `in_accel_{x,y,z}_raw` re-enabled streaming cleanly (`(-2, -61, -4129)`, `rx_sensor_rpcs=1554`).
5. **Coexistence with `gpsd` GNSS session**:
   - After allowing `gpsd` (configured with `SensorsEnable="false" SensorsMask="0"`) ~28 s to finish its `Connect_RILD` retry window, `tools/s10-gnss/s10-gnss-session.py --duration 15` drove `GPSD:CORE_ON` -> 14 1-Hz epochs (`171` NMEA sentences, `14` `GNSS_SV_STATUS` reports) -> `GPSD:CORE_OFF`.
   - Concurrent IIO reads during active GNSS navigation succeeded (`accel=(-1, -60, -4160)`, `als=44`); `/sys/bus/spi/devices/spi17.0/bbd_stats` recorded `rx_bad_crc=0`, `rx_bad_escape=0`, `rx_overflow=0`, `rx_bad_len=0`, `sensor_writes_dropped=0`.
6. **Suspend / resume (`s2idle`) & clean teardown**:
   - `rtcwake -m mem -s 3` with `lhd` + `iio-sensor-proxy` active: `rc=0`, `suspend_stats/success` `0 -> 1`.
   - Post-resume: `lhd` stayed alive, all 6 IIO devices remained registered and returned live samples (`accel=(-3, -52, -4134)`, `gyro=(-908, 294, 531)`, `magn=(-258, -755, 3243)`, `press=103.273120117`, `temp=27970`, `prox=0`, `als=43`), and `monitor-sensor` reported `Tilt changed: face-up` and `43..44 lux`.
   - Stopping `lhd` cleanly unregistered all 6 IIO devices (`/sys/bus/iio/devices/` empty), and restarting `lhd` re-registered all 6.
   - Zero `system_wq` warnings, zero Oops/BUG/faults in `dmesg`.
   - Baseline system checks on `7.2.0-rc2-ge7e36c85bb43`: `card1-DSI-1` (`s10-panel` `78/255`), `wlan0 UP`, `s10-g3d-render 3` (`Mali-G76 MC12 (Panfrost)`, `69.8 fps`).
   - Host unit tests: `make -C tools/s10-gnss check` passed (`26/26` tests).

---

## 3. Not Measured / Blocked (`not measured`)

- **Outdoor GNSS 3D PVT fix (`>= 4` SVs)**: blocked on taking the device outdoors with open sky view.
- **Physical device rotation / hand-over-proximity**: `monitor-sensor` confirmed `face-up` and `near: 0` stationary on desk; physical orientation flips (`normal`/`left-up`/`right-up`/`bottom-up`) and hand-cover `near: 1` transition require a human physically moving/covering the phone.

---

## 4. Under-Display ALS Frame Layout & Stimulus Verification (`7.3.8-g688f5a7911cc`, `#459`)

Investigated on `2026-12-15` on `mb007` (`7.3.8-g688f5a7911cc`, `boot_id=629bb71c-69bc-4a2a-bd68-5947f18906d7`) after `iio:device14` (`ssp-bcm477x-als`) read `0` across all channels in a dark room at `02:08–03:41 UTC`.

### 4.1 Frame Layout vs. Stock GPL Source (`stock` + `measured`)

- **Stock GPL reference** (`LineageOS/android_kernel_samsung_exynos9820` commit `a412cfaf86b980ce35cae96a35f678c8ea551575`):
  - `arch/arm64/configs/exynos9820-beyond2lte_defconfig` enables `CONFIG_SENSORS_SSP_LIGHT_REPORT_LUX=y`, `CONFIG_SENSORS_SSP_LIGHT_ADDING_LUMINANCE=y`, `CONFIG_SENSORS_SSP_LIGHT_MAX_ATIME_2BYTE=y`, `CONFIG_SENSORS_SSP_LIGHT_MAX_GAIN_2BYTE=y`, and leaves `CONFIG_SENSORS_SSP_F62` unset.
  - `drivers/sensorhub/brcm/sensor_list.h` defines `SENSOR_INFO_LIGHT` with `get_data_len = 21` (`u32 lux`, `s32 cct`, `u16 r`, `u16 g`, `u16 b`, `u16 w`, `u16 a_gain`, `u16 a_time`, `u8 brightness` in `ssp.h`), followed by `get_timestamp()` (`8` bytes in `ssp_data.c`) = **`29` bytes**.
- **`in-tree` (`drivers/iio/common/ssp_sensors/ssp_bcm477x_iio.c:459-474`)**: `case SSP_SENSOR_LIGHT:` expects `29` bytes (`lux` `u32 LE` at `idx+0`, `r/g/b/c` `u16 LE` at `idx+8/10/12/14`).
- **Live `/dev/ttyBCM` tap (`measured`)**: issuing `SSP_MSG_BYPASS_SENSOR_ADD` (`0xa1`, `type=9`, `delay=50 ms`) yielded `SSP_INST_BYPASS_DATA` (`0x37 0x09` + 29 bytes) immediately followed by `SSP_INST_DEBUG_DATA` (`0x03`) ASCII hub diagnostics in the same frame:
  - **Dark panel (`brightness=0` / dark desk)**:
    - Hex (`0x37 0x09` + 29 B): `37 09 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 08 0c 08 00 00 00 00 00 00 00 00 00` (`lux=0 cct=0 r=0 g=0 b=0 w=0 a_gain=2048 a_time=2060 br=0 ts=0`).
    - Hub debug text (`0x03`): `#>r=0 g=0 b=0 c=0 itime=2060 again=2048 lux=0 0 copr_lux=0 ready=1 report 1 algomode 2, AC -1, pers 1, algo_ready 1` / `#>brightness  = 0` / `$$ In Light current brightness set 0`.
  - **Fullscreen white `#ffffff` GTK4 window at `s10-panel/brightness=255`**:
    - Hex (`0x37 0x09` + 29 B): `37 09 15 01 00 00 00 00 00 00 63 01 57 00 85 01 5f 00 00 04 0c 08 00 00 00 00 00 00 00 00 00` (`lux=277 cct=0 r=355 g=87 b=389 w=95 a_gain=1024 a_time=2060 br=0 ts=0`).
    - Hub debug text (`0x03`): `#>r=355 g=87 b=389 c=95 itime=2060 again=1024 lux=277 0 copr_lux=0 ready=1 report 1 algomode 2, AC -1, pers 1, algo_ready 1`.
  - Every decoded channel in `bcm477x_iio_decode_bypass()` matches the hub firmware's own `0x03` diagnostic printout bit-for-bit.

### 4.2 Root Cause of Bench `0 lux` & Stimulus Verification (`measured`)

- **Why bench reads showed `0`**:
  - On `beyond2lte`, `ams TMD4910` / `TCS3407` sits **under the front AMOLED panel** (`s6e3ha9`), whereas `max86915` (`iio:device1`, which drives internal LEDs) and `white:torch` are on the rear (`white:torch=10` leaves `iio:device14` at `0`).
  - With `DSI-1` blanked (`bl_power=4`) or displaying the dark `deck` shell (`prefer-dark`) at `brightness=27` in a dark room, essentially zero photons reach the under-display photodiode (`r=0 g=0 b=0 c=0 lux=0`; setting `brightness=255` on the dark shell raises it only to `illum=3 r=5 g=1 b=16 c=6`).
  - Note: mainline does not transmit Android's `MSG2SSP_PANEL_INFORMATION` (`0x91`) / `MSG2SSP_AP_SET_LIGHT_COEF` (`0x49`) updates (`LineageOS` `ssp_dev.c:758-875`), so the hub logs `brightness = 0` and `copr_lux=0` in `algomode 2`.
- **Runtime `lhd` config & binder startup**:
  - Diffing `/run/s10-sensorhub/lhd.conf` against `/opt/android-root/vendor/lhd.conf` confirms all functional options match (`LheSensorIpc=true`, `LhePinMux=P17=M1`, `LheClockMHz=100`, `LheAutoBaudDelayMS=10`, `LheMaxMcuResetTries=3`, `Log=JAVA`, `LheFailSafe=LOG`, `SkipSensorWakeLock=true`, `LoggerWakeLockEnable=false`); only mainline sysfs/run paths differ (`GpioNPowerPath=/sys/bus/spi/devices/spi17.0/mcu_req`, `GpioNStdbyPath=/sys/bus/spi/devices/spi17.0/gps_pwr_en`, `LogDirectory=/run/s10-sensorhub/log`, `NvStorageDir=/run/s10-sensorhub/nv/`).
  - The 4 `binder: ... cannot find target node / transaction call to 0:0 failed ... -22` `dmesg` lines occur once per `lhd`/`gpsd` startup when probing for Android `hwservicemanager` before falling back to `/dev/bbd_sensor`.
- **Repeatable white-screen stimulus (`DSI-1` `#ffffff` fullscreen GTK4 window) on `iio:device14` (`ssp-bcm477x-als`) + `net.hadess.SensorProxy`**:
  - Initial `brightness=255` (`1.5 s` settle): `in_illuminance_input=276`, `red=355`, `green=86`, `blue=397`, `clear=96`, `net.hadess.SensorProxy LightLevel` = `d 276`.
  - Brightness sweep (`brightness = 27 -> 128 -> 255 -> 27`, `0.3 s` settle after trigger read):
    - `27`: `lux=0 r=0 g=0 b=0 c=0 SensorProxy=d 0`
    - `128`: `lux=90 r=115 g=28 b=123 c=30 SensorProxy=d 90`
    - `255`: `lux=108 r=185 g=44 b=414 c=100 SensorProxy=d 86`
    - `27`: `lux=0 r=0 g=0 b=116 c=28 SensorProxy=d 0` (single-channel sysfs reads can span a 50 ms bypass update during decay)
- **Host unit tests**: `make -C tools/s10-gnss check` passed (`30/30` tests + `sh -n`).
