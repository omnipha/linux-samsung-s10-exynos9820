# Measured hardware status, full detail (S10+)

# 📱 Galaxy S10+ · `beyond2lte`

![Model](https://img.shields.io/badge/model-SM--G975F-1428A0)
![SoC](https://img.shields.io/badge/SoC-Exynos%209820-1428A0)
![State](https://img.shields.io/badge/state-boots%20%2B%20wide%20support-brightgreen)
![Units](https://img.shields.io/badge/measured%20on-1%20unit-lightgrey)

[⬅ Back to overview](../../README.md) · [🔬 Full measurements](status-details.md) · [🧾 Bring-up evidence](bringup-evidence.md) · [🛟 Recovery](recovery/)

</div>

✅ works · 🟡 partial · ⚪ not measured · 🔴 blocked

## 🧱 Core

| | Area | State | Open |
|---|---|---|---|
| ✅ | Boot, storage | Boots, root filesystem mounts | Long-term storage reliability |
| 🟡 | Stability | 3 h synthetic load, 0 fatal signals | One unit, one load profile |
| ✅ | Thermal, cpufreq | 6 thermal zones, 18 trips match sysfs | Throttling under load |

## 🖥️ Display and input

| | Area | State | Open |
|---|---|---|---|
| ✅ | Display | 1440×3040 framebuffer, deck session renders | Suspend |
| 🟡 | Brightness | Panel backlight driver probes, dry run | Real dimming |
| ✅ | Touch | 17 slots, correct hits incl. rotated | Suspend |
| ✅ | Vibration | Force-feedback rumble | Intensity steps |
| 🟡 | GPU | Mali-G76, Panfrost renders `kmscube` | Throttling, suspend |

## 📡 Connectivity

| | Area | State | Open |
|---|---|---|---|
| ✅ | Wi-Fi | BCM4375: scan, WPA2, DHCP, SSH | 5 GHz, throughput |
| 🟡 | Bluetooth | Powers on, finds 40 devices | Pairing, audio, suspend |
| ✅ | USB | Gadget networking, host/OTG role switch | OTG VBUS boost |
| 🟡 | Mobile network | SIM-free modem link, IMEI/CSQ/COPS | Needs SIM test |
| 🟡 | NFC | `nfc0` up, RF table loaded, polling starts | Physical tag test |
| 🟡 | GNSS | Sensor hub patched, live tracking indoors | Outdoor 3D fix |

## 🔊 Media and sensors

| | Area | State | Open |
|---|---|---|---|
| 🟡 | Audio | Speaker and mic cards, capture, tone | Audible playback, calls |
| 🟡 | Rear camera | S5K2L4 raw frames | Colour, focus, other cameras |
| 🟡 | Sensor hub | Accelerometer and gyro streams | IIO bridge |
| ⚪ | Proximity, ambient light | Hardware mapped | Driver |
| 🔴 | Fingerprint | Qualcomm ultrasonic, isolated in TrustZone | No path planned |
| 🟡 | Battery, charger | Drivers bind, 99 % read | Unplugged behaviour |

## 🔗 Evidence

[Full measurements and limits](status-details.md) · [Bring-up evidence](bringup-evidence.md) · [Build and release](build-and-release.md) · [Linux 7.3 rebase](kernel-7.3-rebase.md) · [Open issues](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues)

Measured on kernels 7.2-rc2 based. Firmware and calibration files are not in this repository.
