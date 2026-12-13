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
| ✅ | Boot, storage | Release build boot-stable for 22 h | Heavy load run |
| ✅ | Crash log memory | `ramoops` region from common device tree | Crash test |

## 🖥️ Display and input

| | Area | State | Open |
|---|---|---|---|
| ✅ | Display | Framebuffer, deck session renders | Suspend |
| ✅ | Touch | Matrix follows rotation, tap accuracy measured | Full reboot check |

## 📡 Connectivity

| | Area | State | Details |
|---|---|---|---|
| ✅ | Wi-Fi | BCM4375, stall watchdog, 5/5 `rtcwake` and 2/2 suspend cycles reconnect | [wifi-stall.md](wifi-stall.md) |
| ✅ | Bluetooth | `hci0` up, patch firmware loads at boot | [bluetooth-firmware.md](bluetooth-firmware.md) |
| ✅ | USB | High-speed gadget networking | [bring-up](bringup-evidence.md) |
| ⚪ | Mobile network, NFC, GNSS | Not measured | |

## 🔊 Media and sensors

| | Area | State | Details |
|---|---|---|---|
| ✅ | Audio | Audible speaker playback, mic capture | [audio-mixer.md](audio-mixer.md) |
| 🟡 | Rear camera | S5K2L4 bring-up and capture | [camera-autofocus.md](camera-autofocus.md) |
| 🟡 | Front camera | S5K3J1 bring-up and capture | [bring-up](bringup-evidence.md) |
| ⚪ | GPU, battery, charger, vibration, sensors | Not measured | |

## 🔗 Evidence

[Bring-up evidence](bringup-evidence.md) · [Build and release](build-and-release.md) · [Prebuilt S10 kernels](https://github.com/omnipha/linux-samsung-s10-exynos9820/releases) · [Open issues](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues)

Uses `beyond2lte_defconfig` and `exynos9820-beyond1lte.dtb`. Firmware is not in this repository. Own an SM-G973F? Post results as issues, without serials, MACs, IPs or credentials.
