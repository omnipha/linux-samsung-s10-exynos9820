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
| ✅ | Boot, storage | `7.3.8-g096d34b20b7b` boots Debian trixie (`tainted=0`, up >2h44m, `ap2apm_mailbox` = `samsung,exynos850-mbox`); UFS `G_3 L_2` + `ramoops` (#54, #524, #354); ext4 `sda32` `112.21 GiB`/`33m16s` `0` errors (#371) | `systemd-networkd-wait-online` failed; UFS vreg DT warnings |
| 🟡 | Stability | `7.3.8-g0860dabd419c` (`3629caacc9e1`, `4335ac7b815fb` ancestors): 25 `reserved-memory` nodes, 14 `#44` regions reserved (`70.3 MiB`; 13 `no-map` + `ramoops` mapped-reserved), `0` Oops/soft lockup/EXT4-fs errors (`1` `irq 128` call trace, #238); prior `7.3.8-g096d34b20b7b` `112.21 GiB` ext4 write/meta load (`33m16s`, `0` errs, #371); `7.2` `c47ac9d5` hang closed (#377) | Multi-hour/build load (#44); offline `e2fsck -f /dev/sda32` |
| ✅ | Crash log memory | `ramoops@fd910000` inherited from common DT (#54); `7.3.8-g0860dabd419c`: `systemd-pstore` archived `console-ramoops-0` (`193 B`) and `pmsg-ramoops-0` (`771 B`) across clean reboot (`3662.8 s`, #377) | Crash test |

## 🖥️ Display and input

| | Area | State | Open |
|---|---|---|---|
| ✅ | Display | `7.3.8`: `simple-framebuffer` `1440x3040` `dpms=On`, `panfrost` `renderD128` (`156 MHz`), `greetd`/`keel`/`deck`/`rudder` running (#354); `deck-idle-blank` `timeout 300` (`PowerSaveMode` `3`/`0`, pre/post-reboot `18f6e26f` `10 s` blank `9.79`/`9.88 s`, `uinput` wake `1.68..1.69`/`1.94 s`, `10/10` tests, [deck-idle-blank.md](deck-idle-blank.md), #540) | Native DECON, suspend, real finger/power-key wake (#540) |
| ✅ | Brightness | `7.3.8-g0860dabd419c`: `s6e3ha9-beyond1` `128/255` (`raw`, `bl_power=0`); AOR writes + `s5k3j1` optical luminance `white` `0/10/128/255` = `65.574/66.455/109.766/130.066` DN vs `black` `64.103/64.101` DN (`44.8×` net, [evidence](bringup-evidence.md), #190) | Calibrated lux (no ALS IIO) |
| ✅ | Touch | `7.3.8`: `s6sy761` (`event1`, `seat0`, `363` IRQs); prior rotation matrix sync `<=0.11 px` ([phosh-display-touch.md](phosh-display-touch.md), #354) | Install udev rotation rule on Debian |

## 📡 Connectivity

| | Area | State | Open |
|---|---|---|---|
| 🟡 | Wi-Fi | `7.3.8-gaf166c87c4ac` (`ce641382`, `tainted=0`, `loader.conf` default; `k7.3.8-gc32285655943.conf` fallback) + official SM-G973F `G973FXXSGHWC1` FW `18.41.117` (`FWID 01-1b4772fd`, CLM `9.9.5_BY1LSI`, NVRAM untouched, `18.38.8.5` rollback archived): cold-boot soak `917.66 s` (`937.97 s` post-scan) `0` traps/`dcmd`/`escan`/`commonring`/scan errors, `0` watchdog steps (`phy0`), `wlp1s0` connected in `8.61 s`, `iw scan` `25` BSS, `ping 3/3` (`2.301/3.247/4.096 ms`), `watchdog0` active (`60 s`) (`#550`). Prior `18.38.8.5` (`fe18c6dd`): `3` deterministic NULL-write traps (`18.64`/`44.75`/`173.00 s`), `3/4 power_cycle` recovered (`287.6–288.9 s`, `#548`); `7.3.8-gc32285655943` (`e2657863`, `618.1 s` soak `0` errors, `#546`); `90-beyond1lte-wifi.conf` + `beyond1lte-wifi-watchdog` (`reload,pcie_reset,power_cycle,reload` -> reboot on 2nd failed reload, `450 s` budget; `loglevel=3`, [wifi-stall.md](wifi-stall.md), `#209`) | Multi-boot / `72 h` soak on `18.41.117` & 4-step live reboot verification on `cb96700b` (`#209`) |
| 🟡 | Bluetooth | `7.3.8-g0860dabd419c` cold boot (`656af77f`): `hci0` patched `build 0173` (`1.77 s`, `hci_revision=173`), `bluetoothd` active w/ `10-s10-dbus-resilience.conf`, `Powered: yes`, `Pairable: yes`; `systemctl restart dbus.service` recovered `bluetoothd` in `1.71 s` (`<30 s`); `libspa-0.2-bluetooth`/`wireplumber`/`pipewire-pulse` present (`Audio Source`/`Audio Sink`, `19` A2DP endpoints); `58` devices / `0` A2DP sinks in `10 s` scan ([bluetooth-firmware.md](bluetooth-firmware.md), #211, #237) | Physical A2DP sink pairing/playback (#237); `logind`/`resolved`/`networkd`/`mpris-proxy`/`deck`/`rudder` on `dbus` restart |
| 🟡 | USB | `7.3.8`: `dwc3`/`g1` `maximum_speed=super-speed-plus`, `usb0` present, `max77705-usbc` PD 3.0 (`5324` IRQs, unplugged, #354) | Connected SS host (#220) |
| ⚪ | Mobile network, NFC, GNSS | Not measured | |

## 🔊 Media and sensors

| | Area | State | Open |
|---|---|---|---|
| 🟡 | Audio | `S10`/`S10Mic` register on `7.3.8-g096d34b20b7b`; `mclk2` wired (`s2mps19_bt` `32768 Hz`, #524); prior `7.2` playback/DMIC ([audio-mixer.md](audio-mixer.md)) | `madera` IRQ 128 storm (`0x1800=0x0080`), `s2idle` WARN (#238) |
| 🟡 | Rear camera | `7.3.8-g0860dabd419c`: S5K2L4 + AK7374 VCM + `white:torch`; `bin=32` coarse sweep `ratio=2.40..2.51` (`norm_ratio=1.56..1.65`) pre/post-reboot, peak `0..32`, `bin=1` `1.25..1.26` ([camera-autofocus.md](camera-autofocus.md), #193) | Fine window `1.08..1.21` (<1.5); ISP/3A tuning |
| 🟡 | Front camera | S5K3J1 `1824×1368`/`3648×2736` raw capture (#191, PR #217) | Tuning, AF |
| 🟡 | GPU, battery, charger, sensors | `7.3.8`: `panfrost` bound (`156 MHz`), `max170xx_battery` + UPower (`59%`, `3.856 V`), `max77705-charger`/`usbc`, 6 thermal zones; `/sys/bus/iio/devices/` empty (#354) | GPU bench, charging test, `deck` UI, SSP IIO |

## 🔗 Evidence

[Bring-up evidence](bringup-evidence.md) · [Build and release](build-and-release.md) · [Prebuilt S10 kernels](https://github.com/omnipha/linux-samsung-s10-exynos9820/releases) · [Open issues](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues)

Measured on `7.2-rc2` kernels plus `7.3.8-g096d34b20b7b` verification (`#524`, `#354`, `#371`). Uses `beyond2lte_defconfig` and `exynos9820-beyond1lte.dtb`. Firmware is not in this repository. Own an SM-G973F? Post results as issues, without serials, MACs, IPs or credentials.
