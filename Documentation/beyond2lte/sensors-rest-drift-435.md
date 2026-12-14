# `ssp-bcm477x-{accel,gyro}` 10-Minute Rest Bias and Drift on `beyond2lte` (Issue #435)

Measured on **2026-12-14** on `mb007` (`SM-G975F`, `beyond2lte`) running
`7.3.8-g688f5a7911cc` (`#1 SMP PREEMPT`, `boot_id = fee23183-1fd8-404c-b6eb-e7024e2fc270`).
Every value below is **measured** directly from Linux IIO sysfs on the stationary device.

---

## 1. Setup & Environment (`measured`)

- **Sensors (`lhd` + `ssp_bcm477x` IIO bridge):**
  - `ssp-bcm477x-accel` (`/sys/bus/iio/devices/iio:device9`): `in_accel_sampling_frequency = 20.0 Hz`, `in_accel_scale = 0.002394202 m/s²/LSB` (`9.80665 / 4096`), `in_mount_matrix = "1, 0, 0; 0, -1, 0; 0, 0, -1"`.
  - `ssp-bcm477x-gyro` (`/sys/bus/iio/devices/iio:device10`): `in_anglvel_sampling_frequency = 20.0 Hz`, `in_anglvel_scale = 0.000017453 rad/s/LSB` (`0.001 °/s = 1 mdps/LSB`).
- **Sampling window:** `600.00 s` (`10 min`) continuous rest logging at `5 Hz` (`0.2 s` cadence -> `3,001` samples), keeping the `5000 ms` SSP IIO idle-disable timer continuously active.
- **Board rest state & transport health:**
  - Device resting stationary on tilted bench rig (`|g| = 9.8219 m/s²`).
  - Temperature stayed cool and steady: `ssp-bcm477x-press` `34.98 -> 34.33 °C`, `ap-thermal` `38.03 -> 37.18 °C`.
  - `/sys/bus/spi/devices/spi17.0/bbd_stats`: `rx_frames` `61,428 -> 76,686` (`+15,258`), `rx_sensor_rpcs` `56,319 -> 71,577` (`+15,258`), `rx_bad_crc=0`, `rx_bad_escape=0`, `rx_overflow=0`, `rx_bad_len=0`, `sensor_writes_dropped=0`.

---

## 2. Accelerometer (`ssp-bcm477x-accel`, `n = 3,001`, `600.0 s`) (`measured`)

| Axis | Raw Mean (LSB) | Raw Std (LSB) | Mounted Mean (`m/s²`) | Std (`m/s²`) | Min..Max Mounted (`m/s²`) | Linear Slope (`m/s²/min`) | `600 s` Linear Drift (`m/s²`) | Last 60 s − First 60 s (`m/s²`) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `X` | `+101.45` | `6.30` | `+0.2429` | `0.0151` | `+0.1484 .. +0.7733` | `-0.000108` | `-0.0011` (`-0.45` LSB) | `-0.0036` |
| `Y` | `+3743.01` | `6.18` | `-8.9615` | `0.0148` | `-9.1099 .. -8.6718` | `-0.000458` | `-0.0046` (`-1.91` LSB) | `-0.0047` |
| `Z` | `-1675.97` | `5.43` | `+4.0126` | `0.0130` | `+3.8810 .. +4.4389` | `-0.000129` | `-0.0013` (`-0.54` LSB) | `-0.0041` |
| `\|a\|` | — | — | `9.8219` | `0.0138` | `9.6824 .. 9.9857` | `+0.000357` | `+0.0036` | `+0.0024` |

- Result: total vector magnitude `9.8219 m/s²` matches standard gravity within `0.16%`, with per-axis linear drift `< 0.0005 m/s²/min` (`< 0.005 m/s²` over `10 min`).

---

## 3. Gyroscope (`ssp-bcm477x-gyro`, `n = 3,001`, `600.0 s`) (`measured`)

1. **Startup auto-calibration (`t = 0 .. 30 s`):**
   - At `t = 0.00 s` (initial stream activation), BCM47752 emitted an initial coarse offset of `(-2148, -1008, +1575) mdps` (`-2.148, -1.008, +1.575 °/s`).
   - Firmware online rest calibration converged rapidly: `< 1.0 °/s` on all 3 axes by `t = 5.20 s` (`(-228, +231, +693) mdps`) and within `~0.13 °/s` by `t = 30.0 s` (`(+44, +132, -54) mdps`).
   - Consequently, `first_60s_mean` (`(-0.1095, +0.0024, +0.2001) °/s`) settled to `last_60s_mean` (`(+0.0108, +0.0066, +0.0031) °/s`).
2. **Full `600.0 s` (`n = 3,001`) and steady-state `t = 60..600 s` (`n = 2,701`) bias & drift:**

| Axis | Full `600 s` Bias (`°/s` / `rad/s`) | Full `600 s` Std (`°/s`) | Full Min..Max (`°/s`) | Steady `60..600 s` Bias (`°/s`) | Steady Std (`°/s`) | Steady Linear Drift (`°/s/min` / `rad/s/min`) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `X` | `-0.0138` / `-0.000241` | `0.4652` | `-3.148 .. +2.786` | `-0.0032` | `0.3920` | `-0.00109` / `-1.89e-5` |
| `Y` | `-0.0022` / `-0.000039` | `0.2643` | `-1.056 .. +1.231` | `-0.0027` | `0.2477` | `-0.00036` / `-6.34e-6` |
| `Z` | `+0.0369` / `+0.000645` | `0.5071` | `-2.529 .. +2.940` | `+0.0188` | `0.4931` | `+0.00021` / `+3.67e-6` |

- Result: once firmware auto-calibration settles (`< 30 s`), steady-state rest bias is `< 0.02 °/s` (`-3.2, -2.7, +18.8 mdps`) and per-axis linear drift is `<= 0.0011 °/s/min` (`-1.085, -0.363, +0.210 mdps/min`).
