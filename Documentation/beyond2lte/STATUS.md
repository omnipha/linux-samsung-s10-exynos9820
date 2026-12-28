<div align="center">

# 📱 Galaxy S10+ · `beyond2lte`

![Model](https://img.shields.io/badge/model-SM--G975F-1428A0)
![SoC](https://img.shields.io/badge/SoC-Exynos%209820-1428A0)
![State](https://img.shields.io/badge/state-boots%20%2B%20wide%20support-brightgreen)
![Units](https://img.shields.io/badge/measured%20on-1%20unit-lightgrey)

[⬅ Back to overview](../../README.md) · [🔬 Full measurements](status-details.md) · [🧾 Bring-up evidence](bringup-evidence.md) · [🛠️ Build and release](build-and-release.md) · [🛟 Recovery](recovery/)

</div>

✅ works · 🟡 partial · ⚪ not measured · 🔴 blocked

## 📞 Calls and mobile data

| | Area | State | Open |
|---|---|---|---|
| 🟡 | Cellular registration | Modem boots, recovers from cold-boot `pin=None` race (`+S10SIM: 1` -> `2.97 s` `ModemManager` reprobe), enables once per boot when SIM present (`s10-modem-enable.service`) + registration-gated `s10-mobile` (`autoconnect=no`, `s10-modem-autoconnect.service`) + `+CREG`/`+CGREG`/`+CEREG` URCs (`<= 3` reg attempts, `0` attach loops on unprovisioned SIM; verified across `3` consecutive cold boots, `s10modemd`/`ModemManager` restarts, and `2 h 01 m` idle soak with `0` CPU drift, `#567`), detects SIM presence changes & re-reads AID-aware `05/05` EFs while avoiding unnecessary full reprobes via `mm_iface_modem_check_for_sim_swap()` (`618 s` live soak `0` spurious events; physical tray swap owner-measured), reads SIM ICCID/EFs via `AT+CRSM` (`05/05`, `0` `ModemManager` SIM identifier warnings), supports `ModemManager` `on <-> low` (`+CFUN=1`/`+CFUN=4`) power-state transitions (`50 ms` RF off / `3 ms` RF on), deadline-bounded idle loop, `s10cp` `shm`/`spare` map-before-deref & `AT+S10IPC=` request/trace fixes, `/dev/s10modem-evt` restore across `s10-cp-boot` reload ([9ce40dea](https://github.com/omnipha/linux-samsung-s10-exynos9820/commit/9ce40dea8ab35), [modemd-idle-518.md](modemd-idle-518.md), [sim-hot-insert-552.md](sim-hot-insert-552.md), [mobile-data-429.md](mobile-data-429.md), [mobile-data-429-auto.md](mobile-data-429-auto.md), [s10cp-modemd-fixes-557.md](s10cp-modemd-fixes-557.md), [s10-cp-bringup-evt-559.md](s10-cp-bringup-evt-559.md), [modem-power-state-561.md](modem-power-state-561.md), [modem-crsm-563.md](modem-crsm-563.md)) | [SIM call & SMS (#419)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/419) |
| ⚪ | Voice calls & SMS | Dialer stack unit-tested; inserted SIM rejected on network (`MM #2`) ([status-details.md](status-details.md)) | [SIM call & SMS (#419)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/419) |
| 🔴 | Mobile data | SIM unlocked & IMSI read; bounded auto-bringup active without retry storms ([mobile-data-429-auto.md](mobile-data-429-auto.md)); `87/87` `s10-modem` checks + LTE/GSM signal, 8-byte `08/02` `AT+COPS`, `dom=1`/`dom=3` `denied` mapping, and `0d/14` attach; over-the-air attach still blocked under bare `S5000AP` IPC isolation by `MM Reject #2` / `GMM #7` / `EMM #15` (`registration: denied`; SIM works in another phone per operator) ([mobile-data-429.md](mobile-data-429.md), [status-details.md](status-details.md)) | [SIM mobile data (#429)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/429) |

## 📷 Camera

| | Area | State | Open |
|---|---|---|---|
| ✅ | Rear wide camera | Takes `4032×3024` photos and video in Megapixels and Camera ([cameras-17.md](cameras-17.md)) | [Daylight photo quality (#431)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/431) |
| ✅ | Rear telephoto camera | Captures `2016×1512` raw and `4032×3024` processed frames ([cameras-17.md](cameras-17.md)) | [Daylight photo quality (#431)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/431) |
| ✅ | Rear ultra-wide camera | Captures `2304×1728` raw and `4608×3456` processed frames ([cameras-17.md](cameras-17.md)) | [Daylight photo quality (#431)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/431) |
| ✅ | Front camera | Captures `1824×1368` raw and `3648×2736` processed frames ([cameras-17.md](cameras-17.md)) | [Daylight photo quality (#431)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/431) |
| ✅ | Front depth camera | Captures `768×576` and `3104×2326` frames at up to `24 fps` ([camera-s5k4ha-224.md](camera-s5k4ha-224.md)) | None |
| 🟡 | Autofocus | Lens sweeps and torch-lit focus lock verified ([camera-autofocus-200.md](camera-autofocus-200.md)) | [Physical near/far sweep (#432)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/432) |
| 🟡 | Optical stabilization & f/1.5 aperture | Dual-aperture `2.06×` light ratio and stabilizer self-test pass ([ois-mcu-271.md](ois-mcu-271.md)) | [Physical OIS & AF check (#432)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/432) |
| ✅ | Rear flash & torch | 10-step torch and flash strobe verified by camera capture ([camera-flash-202.md](camera-flash-202.md)) | None |

## 🔊 Sound and vibration

| | Area | State | Open |
|---|---|---|---|
| 🟡 | Loudspeaker | Audio routing and call speaker switching work silently ([audio-pdn-244.md](audio-pdn-244.md)) | [Audible playback (#417)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/417) |
| 🟡 | Earpiece | Call earpiece routing switches cleanly across restarts ([c63d4303](https://github.com/omnipha/linux-samsung-s10-exynos9820/commit/c63d4303acbd3)) | [Audible playback (#417)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/417) |
| ✅ | Microphone | `48 kHz` stereo ambient recording works ([audio-pdn-244.md](audio-pdn-244.md)) | None |
| 🟡 | Wired headset | 3.5 mm jack detection and headset audio path wired ([extcon-madera.md](extcon-madera.md)) | [Headset playback & mic (#418)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/418) |
| ⚪ | Bluetooth audio | Controller voice path configured; no audio streamed yet ([bluetooth-19.md](bluetooth-19.md)) | [Bluetooth pairing & audio (#19)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/19) |
| ✅ | Vibration | 6-step vibration ladder and `$device` feedback theme (`theme='default'`, `28991`/`33568`/`38146` ns) verified ([haptics-13.md](haptics-13.md)) | [Owner low-step check (#13)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/13) |

## 🖥️ Display, keys and USB

| | Area | State | Open |
|---|---|---|---|
| ✅ | Display | `1440×3040` at `60 Hz` with screen blank/wake in desktop shell ([display-decon-15.md](display-decon-15.md)) | [Suspend & wake (#14)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14) |
| ✅ | Brightness | 256-step panel dimming, adaptive brightness and night light work ([display-brightness.md](display-brightness.md)) | None |
| ✅ | Touchscreen | 17-finger touch aligned across all 4 screen rotations ([phosh-display-touch.md](phosh-display-touch.md)) | [Suspend & wake (#14)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14) |
| ✅ | Graphics (GPU) | Mali-G76 OpenGL ES 3.1 at `702 MHz`, `106.2 fps`, `84 °C` over `10-min` load; runtime-PM-safe timeout coredump & GPU reset recovery ([g3d-pd-11.md](g3d-pd-11.md), [thermal-load-425.md](thermal-load-425.md), [panfrost-reset-500.md](panfrost-reset-500.md)) | [Suspend & wake (#14)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14) |
| ✅ | Hardware keys | Power key blanks/wakes screen; volume keys stay asleep ([phosh-idle-power.md](phosh-idle-power.md)) | None |
| 🔴 | Fingerprint sensor | Locked inside TrustZone secure enclave with no open spec ([bringup-evidence.md](bringup-evidence.md)) | None |
| ✅ | USB-C power delivery | Negotiates `9 V / 3 A` fast charging and role swap ([typec-pd-204.md](typec-pd-204.md)) | None |
| 🟡 | USB gadget (device mode) | USB networking and SSH worked on Linux `7.2` ([status-details.md](status-details.md)) | [PC enumerate, ADB & storage (#415)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/415) |
| ✅ | USB host (storage) | Reads external SSD at `17.4 MB/s` over USB 2.0 ([usb-host-208.md](usb-host-208.md)) | [USB 3.x SuperSpeed (#216)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/216) |
| ⚪ | USB host (mouse) | Storage works in host mode; USB mouse not tested yet ([usb-host-208.md](usb-host-208.md)) | [USB mouse input (#416)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/416) |
| 🟡 | USB 3.x SuperSpeed | High-speed link locks cleanly; SuperSpeed untested ([usb3-216.md](usb3-216.md)) | [USB 3.x SuperSpeed (#216)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/216) |

## 📡 Wi-Fi, Bluetooth, GPS and NFC

| | Area | State | Open |
|---|---|---|---|
| ✅ | Wi-Fi | `2.4`/`5 GHz`, hotspot→client switch, `6× 60-min` soaks, `mb007-s10.local` mDNS, zero-idle-poll watchdog ([wlan-20.md](wlan-20.md), [mdns-hostname-465.md](mdns-hostname-465.md), [wifi-watchdog-idle-516.md](wifi-watchdog-idle-516.md)) | [Suspend & wake (#14)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14) |
| 🟡 | Bluetooth | Controller up, always pairable, recovers from daemon restarts, non-blocking boot setup ([bt-dbus-resilience-237.md](bt-dbus-resilience-237.md), [bt-setup-fast-513.md](bt-setup-fast-513.md)) | [Pairing, audio & suspend (#19)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/19) |
| 🟡 | GPS / GNSS | Tracks 1 satellite indoors via GeoClue and gpsd, clean `LHD:STOP` shutdown, zero-idle-poll NMEA bridge ([gnss-bcm4773.md](gnss-bcm4773.md), [hwbinder-shim-482.md](hwbinder-shim-482.md), [sensorhub-shutdown-496.md](sensorhub-shutdown-496.md), [gnss-geoclue-idle-522.md](gnss-geoclue-idle-522.md)) | [Outdoor 3D fix (#8)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/8) |
| 🟡 | NFC | Calibration loaded and tag polling active ([clkout-nfc-259.md](clkout-nfc-259.md)) | [Physical tag read (#6)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/6) |

## 🩺 Health sensors

| | Area | State | Open |
|---|---|---|---|
| 🟡 | Accelerometer | Face-up orientation and `< 0.0005 m/s²/min` rest drift verified ([sensors-rest-drift-435.md](sensors-rest-drift-435.md)) | [3-axis orientation (#421)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/421) |
| ✅ | Gyroscope | Auto-calibrates to `< 0.02 °/s` rest bias and `<= 0.0011 °/s/min` drift ([sensors-rest-drift-435.md](sensors-rest-drift-435.md)) | None |
| ✅ | Compass | Reads 3-axis magnetic field samples on mainline ([sensors-ssp-iio-8.md](sensors-ssp-iio-8.md)) | None |
| ✅ | Barometer | Reads `103.27 kPa` air pressure and `30.8 °C` on mainline ([sensors-ssp-iio-8.md](sensors-ssp-iio-8.md)) | None |
| 🟡 | Light | Reads `43–50 lux` indoors and `0–278 lux` under display sweep (`SensorProxy` + `0x91` brightness synced) ([sensors-ssp-iio-8.md](sensors-ssp-iio-8.md)) | [Dark/light cover test (#422)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/422) |
| 🟡 | Proximity | Reports near/far and body grip sensors at idle ([sar-sx9330-253.md](sar-sx9330-253.md)) | [Physical near/far test (#422)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/422) |
| ✅ | Heart-rate | Optical 4-channel sensor streams at `91.8–99.1 Hz` on mainline with NULL-mask IRQ guard & `hsi2c20` bus recovery ([hrm-max86915-250.md](hrm-max86915-250.md)) | None |
| ✅ | Temperature | `6` board thermistors track `28.5–72.7 °C` across `10-min` load ([thermal-load-425.md](thermal-load-425.md)) | None |

## 💾 Storage

| | Area | State | Open |
|---|---|---|---|
| ✅ | Internal storage | Root filesystem and compressed swap survive `364 GiB` `3 h` write soak ([load-44-soak-20261213.md](load-44-soak-20261213.md)) | [Cross-unit stability (#44)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/44) |
| 🟡 | microSD card slot | Card controller and `2.8 V` power rail initialize cleanly ([microsd-dwmmc2-255.md](microsd-dwmmc2-255.md)) | [Physical card R/W (#255)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/255) |

## 🔋 Power, heat and charging

| | Area | State | Open |
|---|---|---|---|
| ✅ | Battery gauge | Reports `12.88 Wh`, `4.34 V`, `97%`, `586` cycles and `29.5 °C` ([charger-12.md](charger-12.md)) | None |
| ✅ | Wired charging | Charges up to `2.85 A` over `9 V` USB-C PD ([charger-12.md](charger-12.md)) | None |
| 🟡 | Wireless charging | Wireless receiver ready and reverse `5 V` boost verified ([wireless-charger-273.md](wireless-charger-273.md)) | [Qi pad charging (#424)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/424) |
| ✅ | Heat & CPU scaling | Peaks `89 °C` CPU / `84 °C` GPU over `10 min` with active CPU throttling ([thermal-load-425.md](thermal-load-425.md)) | None |
| 🟡 | Standby (suspend/resume) | Short `3–4 s` sleep tested on `7.2`; disabled in desktop shell ([typec-pd-204.md](typec-pd-204.md)) | [Full suspend & wake (#14)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14) |

## ⚙️ System base

| | Area | State | Open |
|---|---|---|---|
| ✅ | Boot & memory | Boots Linux `7.3.8` in `31.2–32.3 s` (`16.6 s` firmware + `5.3 s` loader + `4.9–5.1 s` kernel + `3.4 s` `graphical.target`; `1.4 s` modem CP bring-up + `1.5 s` `s10modemd` + non-blocking `1.9 s` BT setup deferred off `critical-chain`) with `12 GiB` RAM, `KASLR enabled` via Exynos TRNG SMC, `AppArmor` (`4.1.0-1` userspace + enforced device profiles) + `yama` + mainline hardening, clean `TAINT_CPU_OUT_OF_SPEC`-free Mongoose M4 CPU feature relaxation and in-tree `s10-cp-boot`/`s10-modem-tty` (`tainted=0`), initramfs `S3C2410` watchdog arm/handoff, `136/136` healthy boots (`20/20` `earlycon`+`initcall_debug` soak + clean default) behind the `0.14 s` early watchdog, `0` spurious boot warnings from WirePlumber/GeoClue/bubblewrap/G3D PMU/`cs35l41`/regulators/`ModemManager`/`iio-sensor-proxy`/`upower`/OOT taint/`gnome-keyring`/`gnome-software` (`#488`, `#492`, `#494`, `#503`), clean user-session & NetworkManager/GeoClue/BlueZ/`user@10000` shutdown (`0` leaked-proxy / `0` ssh-agent exit / `0` dispatcher/bluez/geoclue D-Bus refusals / `0` `user@10000` stop timeouts or `home-user.mount` unmount failures across whole-boot cycles, `#498`, `#503`, `#509`), and `3` clean loader entries (`176M` / `9%` `/boot` used) ([dram-12g-239.md](dram-12g-239.md), [early-watchdog-229.md](early-watchdog-229.md), [systemd-boot-timeout-447.md](systemd-boot-timeout-447.md), [boot-entries-476.md](boot-entries-476.md), [modem-boot-454.md](modem-boot-454.md), [cp-bringup-fast-507.md](cp-bringup-fast-507.md), [modemd-startup-fast-511.md](modemd-startup-fast-511.md), [bt-setup-fast-513.md](bt-setup-fast-513.md), [kaslr-seed-463.md](kaslr-seed-463.md), [apparmor-472.md](apparmor-472.md), [cpu-features-479.md](cpu-features-479.md), [warning-sweep-488.md](warning-sweep-488.md), [warning-sweep-492.md](warning-sweep-492.md), [s10-cp-boot-intree-494.md](s10-cp-boot-intree-494.md), [user-session-shutdown-498.md](user-session-shutdown-498.md), [boot-shutdown-polish-503.md](boot-shutdown-polish-503.md), [user-10000-stop-timeout-509.md](user-10000-stop-timeout-509.md)) | [Boot hang monitoring (#229)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/229) |
| ✅ | Stability under load | `3 h` full-system soak (`364 GiB` writes, `577` GPU/codec/cam cycles) and 10-tab browser soak pass ([load-44-soak-20261213.md](load-44-soak-20261213.md)) | [Cross-unit stability (#44)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/44) |
| 🟡 | Flip-cover Hall sensor | Dual magnetic cover-switch inputs register on boot ([hall-sensors-261.md](hall-sensors-261.md)) | [Magnet cover test (#423)](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/423) |
| ✅ | Video & JPEG codecs | Hardware `4K` H.264/HEVC, VP8 and JPEG encode/decode pass ([mfc-231.md](mfc-231.md)) | None |

## 🔗 Evidence

[Full measurements and limits](status-details.md) · [Bring-up evidence](bringup-evidence.md) · [Debian userspace](debian/) · [Build and release](build-and-release.md) · [Linux 7.3 rebase](kernel-7.3-rebase.md) · [Open issues](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues)

Reconciled on Linux `7.3.8` (`7.3.8-g5b658a70cfdc`); some deep-dive soaks (`6×` Wi-Fi soaks, `s2idle`) were measured on `7.2-rc2` before the `7.3.8` rebase. Firmware and calibration files are not in this repository.
