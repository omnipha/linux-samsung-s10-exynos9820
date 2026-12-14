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
| ✅ | Boot, storage | Linux `7.3.8` boots, `12 GiB` DRAM (#239), `ext4` + `zram0` swap (#353, #386), `pidfd` portal (#410) | Long-term reliability (#44) |
| 🟡 | Stability | `1829 s` + `1830 s` `7.3.8` soaks ([load-44-soak-20261213.md](load-44-soak-20261213.md), #44); `3 h` `7.2` soak; early WDT (#229) | Multi-hour `7.3.8` soak (#44), #229 |
| ✅ | Thermal, cpufreq | `12` zones, `18` trips, S2MPS19 rails, `MIF` devfreq, C2 idle, active `cpu0`/`4`/`6` throttling ([cpuidle-psci-rcu-idle.md](cpuidle-psci-rcu-idle.md), #21, #319, #366) | 10-min CPU+GPU load & `g3d` `88 °C` (#425) |
| 🟡 | microSD slot | `dwmmc2@13d00000` probes (`mmc0`), `2.8 V` rails ([microsd-dwmmc2-255.md](microsd-dwmmc2-255.md)) | Physical card R/W (#255) |
| 🟡 | Suspend, resume | `s2idle` `3–4 s` `rtcwake` ok on `7.2` ([typec-pd-204.md](typec-pd-204.md), [sensors-ssp-iio-8.md](sensors-ssp-iio-8.md)); disabled in `deck` on `7.3.8` | Full `s2idle` & wake (#14) |
| 🟡 | Battery gauge | `max170xx_battery` `12.88 Wh`, `4.34 V`, `97%`, `586` cycles, `29.5 °C` ([max17042-cycle-count-286.md](max17042-cycle-count-286.md), [charger-12.md](charger-12.md)) | Unplugged discharge curve |
| ✅ | Wired charger | `max77705-charger` `2850 mA` CC, `1650 mA` ICL, `9 V` PD (`7.3.8`, [charger-12.md](charger-12.md), [typec-pd-204.md](typec-pd-204.md)) | None |
| 🟡 | Wireless charger | `s10-mfc-charger` IDT P9320 standby + `wc-uno-vbus` `5 V` TX ([wireless-charger-273.md](wireless-charger-273.md)) | Qi pad RX charging (#424) |

## 🖥️ Display and input

| | Area | State | Open |
|---|---|---|---|
| ✅ | Display | Native DECON0 `DSI-1` `1440×3040@60`, SysMMU, DPMS, `deck`/`keel` ([display-decon-15.md](display-decon-15.md), #353) | Suspend (#14), visual check |
| ✅ | Brightness | `s10-panel` AOR `0..255`, `bl_power`, `GAMMA_LUT`, `deck` adaptive ([display-brightness.md](display-brightness.md), #15, #335) | Visual luminance check |
| ✅ | Touch | `s6sy761` `17` slots, `0..4096`, rotated hits ([phosh-display-touch.md](phosh-display-touch.md), #353) | Suspend (#14) |
| ✅ | Vibration | `max77693-haptic` 6-step PWM ladder + `feedbackd` theme ([haptics-13.md](haptics-13.md)) | Owner low-step check (#13) |
| ✅ | GPU | Mali-G76 Panfrost `156..702 MHz`, `g3d-pd` PM (`7.3.8` `10.0–13.3 ms`, `76.0 °C` `90 s` load, [g3d-pd-11.md](g3d-pd-11.md), #321, #366) | `g3d` `88 °C` (#425), suspend (#14) |

## 📡 Connectivity

| | Area | State | Open |
|---|---|---|---|
| ✅ | Wi-Fi | BCM4375 `DE`/5 GHz, AP→STA, `6×` 60-min soaks ([wlan-20.md](wlan-20.md), #359, #363) | Suspend (#14) |
| 🟡 | Bluetooth | `hci0` 2 Mbps patchram, `s10-bt-health`, `AlwaysPairable`, SCO-over-HCI DT ([bluetooth-19.md](bluetooth-19.md), [bt-dbus-resilience-237.md](bt-dbus-resilience-237.md), #381) | Pairing & suspend (#19, #14) |
| 🟡 | NFC | `nfc0` up, `26 MHz` `clkout1`, RF table, polling (`7.3.8`, [clkout-nfc-259.md](clkout-nfc-259.md), #369) | Physical tag read (#6) |
| 🟡 | GNSS | `BCM47752` `lhd`+`gpsd`+GeoClue NMEA, 1 SV indoors (`7.3.8`, [gnss-bcm4773.md](gnss-bcm4773.md), #380) | Outdoor 3D fix (#8) |
| 🟡 | Modem registration | CP boot, SBD 12 ch, `s10modemd` `57/57` + MM `1.24`, PLMN visible (`7.3.8`, #383) | Physical SIM (#419, #429) |
| ⚪ | Modem voice, SMS | AT/voice/SMS daemon unit-tested (`57/57`), no SIM on `mb007` ([status-details.md](status-details.md)) | Physical SIM call & SMS (#419) |
| ⚪ | Mobile data | PDP AT path unit-tested; MM stops at `sim-missing` ([status-details.md](status-details.md)) | Physical SIM PDN & ping (#429) |
| ✅ | USB-C power, PD | `max77705-typec` PD 3.0 `9 V`/`3 A` (`15 W` DT), role switch ([typec-pd-204.md](typec-pd-204.md)) | None |
| 🟡 | USB gadget, device | `dwc3` UDC `10c00000.usb` + `usb0` RNDIS/SSH on `7.2` ([status-details.md](status-details.md), #362) | Host `lsusb`, ADB, mass storage (#415) |
| ✅ | USB host (storage) | USB 2.0 `xhci-hcd` SSD `152d:0562` `17.4 MB/s` direct read on `7.2` ([usb-host-208.md](usb-host-208.md)) | USB 3.x link (#216) |
| ⚪ | USB host (mouse) | `xhci-hcd` host verified for storage ([usb-host-208.md](usb-host-208.md)); HID mouse untested | Mouse attach & pointer (#416) |
| 🟡 | USB 3.x SuperSpeed | PIPE3/USBDP LCPLL & CDR lock on `7.3.8` ([usb3-216.md](usb3-216.md)) | Bench USB 3.x peripheral (#216) |

## 🔊 Media and sensors

| | Area | State | Open |
|---|---|---|---|
| 🟡 | Loudspeaker | `S10` `cs35l41` PCM/amp route active, `callaudiod` `SelectMode`/`EnableSpeaker` (`7.3.8`, [audio-pdn-244.md](audio-pdn-244.md), #412) | Audible tone playback (#417) |
| 🟡 | Earpiece | `S10` receiver PCM & `callaudiod` `mb007-s10-earpiece` route (`7.3.8`, #375, #412) | Audible tone playback (#417) |
| ✅ | Microphone | `S10Mic` `cs47l93` DMIC `arecord` + `pw-record` `48 kHz` `S16_LE` capture (`7.3.8`, [audio-pdn-244.md](audio-pdn-244.md), [status-details.md](status-details.md)) | None |
| 🟡 | Wired headset | `extcon-madera` + `UAIF0` `mb007-s10-headphones` path & `deck#67` detection ([extcon-madera.md](extcon-madera.md), #375) | Jack plug playback & mic (#418) |
| ⚪ | Bluetooth audio | `hci0` SCO-over-HCI DT `01 02 00 01 01` ([bluetooth-19.md](bluetooth-19.md), #381); A2DP/HFP untested | BT pairing & audio (#19) |
| ✅ | Camera: rear wide (`s5k2l4`) | `4032×3024` RAW10/DNG/JPEG, SoftISP + `Megapixels` + `Snapshot` (`7.3.8`, [cameras-17.md](cameras-17.md), #398) | Daylight quality (#431) |
| ✅ | Camera: rear telephoto (`s5k3m3`) | `2016×1512` RAW10 + `4032×3024` SoftISP, `CSIS2` mux, `Megapixels` (`7.3.8`, [cameras-17.md](cameras-17.md), #398) | Daylight quality (#431) |
| ✅ | Camera: rear ultra-wide (`s5k3p9`) | `2304×1728` RAW10 + `4608×3456` SoftISP, `192 MiB` CMA, `Megapixels` (`7.3.8`, [cameras-17.md](cameras-17.md), #398) | Daylight quality (#431) |
| ✅ | Camera: front (`s5k3j1`) | `1824×1368` RAW10 + `3648×2736` SoftISP, `CSIS2` mux, `Megapixels` (`7.3.8`, [cameras-17.md](cameras-17.md), #398) | Daylight quality (#431) |
| ✅ | Camera: front depth (`s5k4ha`) | `768×576` (`124.7` vs `64.1` LSB) & `3104×2326` RAW10 (`351.2` LSB, `192 MiB` CMA) + SoftISP `3100×2326` (`7.3.8`, [camera-s5k4ha-224.md](camera-s5k4ha-224.md), #430) | None |
| 🟡 | Camera autofocus (`ak7374`) | 3 VCMs probe (`0x0e`), `s10-focus-sweep` + torch CAF `4.05 D` ([camera-autofocus-200.md](camera-autofocus-200.md), #373) | Physical near/far sweep (#432) |
| 🟡 | Camera OIS & aperture | `s10-ois-mcu` `hw=CDA1 fw=MA1M`, `f/1.5` `2.06×` flux, sine test on `7.2` ([ois-mcu-271.md](ois-mcu-271.md), #373) | Physical OIS/AF check (#432) |
| ✅ | Camera flash & torch | `s2mpb02` `white:torch` `0..10` (`845.7` LSB) + `strobe` (`996.0` LSB, [camera-flash-202.md](camera-flash-202.md), `7.3.8` write OK) | None |
| ✅ | Video, JPEG codecs | `s5p-mfc` H.264/HEVC/VP8 4K (`12/12`), GStreamer `4 MiB` CPB floor (#397), `exynos-smfc` JPEG (#344, [mfc-231.md](mfc-231.md)) | None |
| 🔴 | Fingerprint | Qualcomm QBT2000 isolated in TrustZone (#18) | No path planned |
| 🟡 | Accelerometer | `ssp-bcm477x-accel` sysfs + `iio-sensor-proxy` `face-up` ([sensors-ssp-iio-8.md](sensors-ssp-iio-8.md), #343) | 3-axis orient (#421), drift (#435) |
| 🟡 | Gyroscope | `ssp-bcm477x-gyro` `20 Hz` RPC/sysfs on `7.2`, IIO active on `7.3.8` ([sensors-ssp-iio-8.md](sensors-ssp-iio-8.md)) | 3-axis orient (#421), drift (#435) |
| ✅ | Magnetometer | `ssp-bcm477x-magn` sysfs `(-284, -717, 3268)` on `7.2`, IIO active on `7.3.8` ([sensors-ssp-iio-8.md](sensors-ssp-iio-8.md)) | None |
| ✅ | Barometer | `ssp-bcm477x-press` `103.27 kPa`, `30.8 °C` on `7.2`, IIO active on `7.3.8` ([sensors-ssp-iio-8.md](sensors-ssp-iio-8.md)) | None |
| 🟡 | Ambient light | `ssp-bcm477x-als` `43–50 lux`, `iio-sensor-proxy` (`7.3.8`, [sensors-ssp-iio-8.md](sensors-ssp-iio-8.md)) | Physical dark/light test (#422) |
| 🟡 | Proximity | `ssp-bcm477x-prox` (`near: 0`) + `sx9330` SAR ([sar-sx9330-253.md](sar-sx9330-253.md)) + `max86915` ([hrm-max86915-250.md](hrm-max86915-250.md)) on `7.3.8` | Physical near/far test (#422) |
| 🟡 | Hall sensor | `gpio-hall-effect-sensor` `SW_MACHINE_COVER` probes (`7.3.8`, [hall-sensors-261.md](hall-sensors-261.md)) | Magnet flip-cover test (#423) |

## 🔗 Evidence

[Full measurements and limits](status-details.md) · [Bring-up evidence](bringup-evidence.md) · [Debian userspace](debian/) · [Build and release](build-and-release.md) · [Linux 7.3 rebase](kernel-7.3-rebase.md) · [Open issues](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues)

Reconciled on Linux `7.3.8` (`7.3.8-g688f5a7911cc`); some deep-dive soaks (`3 h` load, `6×` Wi-Fi soaks, `s2idle`) were measured on `7.2-rc2` before the `7.3.8` rebase. Firmware and calibration files are not in this repository.
