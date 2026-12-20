<div align="center">

# 📱 Galaxy S10 · `beyond1lte`

![Model](https://img.shields.io/badge/model-SM--G973F-1428A0)
![SoC](https://img.shields.io/badge/SoC-Exynos%209820-1428A0)
![State](https://img.shields.io/badge/state-boots%20%2B%20core%20hardware-brightgreen)
![Units](https://img.shields.io/badge/measured%20on-1%20unit-lightgrey)

[⬅ Back to overview](../../README.md) · [🧾 Bring-up evidence](bringup-evidence.md) · [🛠️ Build and release](build-and-release.md) · [🔬 S10+ status](../beyond2lte/STATUS.md)

</div>

✅ works · 🟡 partial · ⚪ not measured · 🔴 blocked

S10+ results do not apply here.

## 🧱 Core

| | Area | State | Open |
|---|---|---|---|
| ✅ | Boot, storage | `7.3.8-g096d34b20b7b` boots Debian trixie (`tainted=0`, `0` failed units); UFS + `ramoops` (#54, #524) | Full `7.3.8` sweep (#354), #44 stability (#371) |
| 🟡 | Stability | `7.2` `c47ac9d5` hung under build load (`#377`) | `#44` load run (#371), `7.3.8` (#354) |
| ✅ | Crash log memory | `ramoops@fd910000` inherited from common DT (#54) | Crash test |

## 🖥️ Display and input

| | Area | State | Open |
|---|---|---|---|
| ✅ | Display | `simpledrm` framebuffer, `deck`/Phosh session renders ([bringup-evidence.md](bringup-evidence.md)) | Native DECON, suspend |
| 🟡 | Brightness | `s6e3ha9-beyond1` probes, DSIM AOR writes verified (#190, PR #210) | Visible luminance (#190) |
| ✅ | Touch | `s6sy761` rotation matrix sync, `<=0.11 px` across 4 transforms ([phosh-display-touch.md](phosh-display-touch.md)) | Full reboot check |

## 📡 Connectivity

| | Area | State | Open |
|---|---|---|---|
| ✅ | Wi-Fi | `7.3.8-g096d34b20b7b` + `90-beyond1lte-wifi.conf`: `wlp1s0` `26` APs, DHCP, SSH, `3/3` ping, `0` errors ([wifi-stall.md](wifi-stall.md), #524) | Watchdog on Debian (`wlp1s0`) |
| ✅ | Bluetooth | `hci0` up, 2 Mbps initramfs/boot patch ([bluetooth-firmware.md](bluetooth-firmware.md), #211, #237) | Pairing, audio, suspend |
| 🟡 | USB | High-speed gadget networking; `maximum_speed=super-speed-plus` (#220, PR #221) | Connected SS host (#220) |
| ⚪ | Mobile network, NFC, GNSS | Not measured | |

## 🔊 Media and sensors

| | Area | State | Open |
|---|---|---|---|
| 🟡 | Audio | `S10`/`S10Mic` register on `7.3.8-g096d34b20b7b`; `mclk2` wired (`s2mps19_bt` `32768 Hz`, #524); prior `7.2` playback/DMIC ([audio-mixer.md](audio-mixer.md)) | `madera` IRQ 128 storm (`0x1800=0x0080`), `s2idle` WARN (#238) |
| 🟡 | Rear camera | S5K2L4 capture, AK7374 VCM, `white:torch`/`s2mpb02:strobe` ([camera-autofocus.md](camera-autofocus.md)) | Lens occluded (#193) |
| 🟡 | Front camera | S5K3J1 `1824×1368`/`3648×2736` raw capture (#191, PR #217) | Tuning, AF |
| ⚪ | GPU, battery, charger, vibration, sensors | Not measured | |

## 🔗 Evidence

[Bring-up evidence](bringup-evidence.md) · [Build and release](build-and-release.md) · [Prebuilt S10 kernels](https://github.com/omnipha/linux-samsung-s10-exynos9820/releases) · [Open issues](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues)

Measured on `7.2-rc2` kernels plus `7.3.8-g096d34b20b7b` boot/Wi-Fi verification (`#524`; full `7.3.8` verification #354 and `#44` load run #371 open). Uses `beyond2lte_defconfig` and `exynos9820-beyond1lte.dtb`. Firmware is not in this repository. Own an SM-G973F? Post results as issues, without serials, MACs, IPs or credentials.
