<div align="center">

# 📱 Galaxy S10+ · `beyond2lte`

![Model](https://img.shields.io/badge/model-SM--G975F-1428A0)
![SoC](https://img.shields.io/badge/SoC-Exynos%209820-1428A0)
![State](https://img.shields.io/badge/state-boots%20%2B%20wide%20support-brightgreen)
![Units](https://img.shields.io/badge/measured%20on-1%20unit-lightgrey)

[⬅ Back to overview](../../README.md) · [🔬 Full measurements](status-details.md) · [🧾 Bring-up evidence](bringup-evidence.md) · [🛠️ Build and release](build-and-release.md) · [🛟 Recovery](recovery/)

</div>

✅ works · 🟡 partial · ⚪ not measured · 🔴 blocked

## 🧱 Core

| | Area | State | Open |
|---|---|---|---|
| ✅ | Boot, storage | Linux `7.3.8` boots, `12 GiB` DRAM (#239), `ext4` + `zram0` swap (#353, #386) | Long-term reliability (#44) |
| 🟡 | Stability | `1829 s` + `1830 s` `7.3.8` soaks ([load-44-soak-20261213.md](load-44-soak-20261213.md), #44); `3 h` `7.2` soak; early WDT (#229) | Multi-hour `7.3.8` soak (#44), #229 |
| ✅ | Thermal, cpufreq | `12` zones, `18` trips, S2MPS19 rails, `MIF` devfreq, C2 idle, active `cpu0`/`4`/`6` throttling ([cpuidle-psci-rcu-idle.md](cpuidle-psci-rcu-idle.md), #21, #319, #366) | `g3d` `88 °C` trip |
| 🟡 | microSD slot | `dwmmc2@13d00000` probes (`mmc0`), `2.8 V` rails ([microsd-dwmmc2-255.md](microsd-dwmmc2-255.md)) | Physical card I/O (#255) |

## 🖥️ Display and input

| | Area | State | Open |
|---|---|---|---|
| ✅ | Display | Native DECON0 `DSI-1` `1440×3040@60`, SysMMU, DPMS, `deck`/`keel` ([display-decon-15.md](display-decon-15.md), #353) | Suspend (#14), visual check |
| ✅ | Brightness | `s10-panel` AOR `0..255`, `bl_power`, `GAMMA_LUT`, `deck` adaptive (#15, #335) | Visual luminance check |
| ✅ | Touch | `s6sy761` `17` slots, `0..4096`, rotated hits ([phosh-display-touch.md](phosh-display-touch.md), #353) | Suspend (#14) |
| ✅ | Vibration | `max77693-haptic` 6-step PWM ladder + `feedbackd` theme ([haptics-13.md](haptics-13.md)) | Owner low-step check (#13) |
| ✅ | GPU | Mali-G76 Panfrost `156..702 MHz`, `g3d-pd` PM (`7.3.8` `10.0 ms`, #11, #321, #366) | `g3d-thermal <= 76.0 °C` (90 s load, `88 °C` trip unreached); suspend (#14) |

## 📡 Connectivity

| | Area | State | Open |
|---|---|---|---|
| ✅ | Wi-Fi | BCM4375 `DE`/5 GHz, AP→STA, `6×` 60-min soaks ([wlan-20.md](wlan-20.md), #359, #363) | Suspend (#14) |
| 🟡 | Bluetooth | 2 Mbps patchram, `s10-bt-health`, SCO-over-HCI DT ([bluetooth-19.md](bluetooth-19.md), #381) | Pairing, audio, suspend (#19, #14) |
| ✅ | USB | PD sink `9 V`/`15 W`, OTG switch, PIPE3 LCPLL (`7.3.8`, #204, [usb3-216.md](usb3-216.md)) | Bench USB 3.x link (#216) |
| 🟡 | Mobile network | CP boot, SBD 12 ch, `s10modemd` `57/57` + MM `1.24` (`7.3.8`, #383) | Physical SIM / data (#9) |
| 🟡 | NFC | `nfc0` up, `26 MHz` `clkout1`, RF table, polling (`7.3.8`, #6, #369) | Physical tag read (#6) |
| 🟡 | GNSS | `BCM47752` `lhd`+`gpsd`+GeoClue NMEA, 1 SV indoors (`7.3.8`, #8, #380) | Outdoor 3D fix (#8) |

## 🔊 Media and sensors

| | Area | State | Open |
|---|---|---|---|
| 🟡 | Audio | `S10` + `S10Mic` capture, `extcon-madera` + `UAIF0` headphone path, `callaudiod` re-bind on `wireplumber` restart (`7.3.8`, #375, #412) | Audible playback, jack plug |
| 🟡 | Cameras | All 5 sensors (`192 MiB` CMA, `dma-direct` guard #44), AF, OIS/`f/1.5`, torch/strobe, SoftISP AWB/AF/metadata (#17, #373), `Megapixels` RAW10/`libdng 0.2.2`/`zbar` (#398), WirePlumber/GStreamer `PipeWire` caps guards (#411) | Daylight CAF & `.dcp` |
| ✅ | Video, JPEG codecs | `s5p-mfc` H.264/HEVC/VP8 4K (`10/10`), CPB/SysMMU teardown fix (`7.3.8-g5962e00788b4`) + explicit `sizeimage` CPB floor clamp (`7.3.8-g688f5a7911cc`, `12/12`, stock GStreamer `2016x1512`/`3840x2160` without `LD_PRELOAD`) + `exynos-smfc` JPEG (`#364`, #344) | None |
| 🟡 | Sensor hub | `ssp_bcm477x` 6 IIO devs, `iio-sensor-proxy` (`7.3.8`, [sensors-ssp-iio-8.md](sensors-ssp-iio-8.md), #343) | Physical rotation/prox |
| 🟡 | Prox, ALS, SAR, HRM, Hall | SSP ALS/prox, `sx9330` (#253), `max86915` (#250), Hall (#261) (`7.3.8` sysfs) | Physical magnet/finger tests |
| 🔴 | Fingerprint | Qualcomm QBT2000 isolated in TrustZone (#18) | No path planned |
| 🟡 | Battery, charger | `2850 mA` CC, status/cycle fix, `s2mps20` hwmon, P9320 UNO (#12, #273, #307) | Unplugged discharge, Qi RX |

## 🔗 Evidence

[Full measurements and limits](status-details.md) · [Bring-up evidence](bringup-evidence.md) · [Debian userspace](debian/) · [Build and release](build-and-release.md) · [Linux 7.3 rebase](kernel-7.3-rebase.md) · [Open issues](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues)

Reconciled on Linux `7.3.8` (`7.3.8-g688f5a7911cc`); some deep-dive soaks (`3 h` load, `6×` Wi-Fi soaks, `s2idle`) were measured on `7.2-rc2` before the `7.3.8` rebase. Firmware and calibration files are not in this repository.
