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
