<div align="center">

# 🐧 Linux for the Samsung Galaxy S10

**Mainline Linux on Exynos 9820. Developed on the phone, for the phone.**

![Kernel](https://img.shields.io/badge/Linux-7.3.8-FCC624?logo=linux&logoColor=black)
![SoC](https://img.shields.io/badge/SoC-Exynos%209820-1428A0?logo=samsung&logoColor=white)
![Arch](https://img.shields.io/badge/arch-arm64-0091BD?logo=arm&logoColor=white)
![Status](https://img.shields.io/badge/status-experimental-orange)
![Dev](https://img.shields.io/badge/developed%20on-the%20phone-brightgreen)

[📱 Devices](#-devices) · [🧭 What this is](#-what-this-is) · [🤖 On the phone](#-developed-on-the-phone) · [🚀 Try it](#-try-it) · [🤝 Join in](#-join-in)

</div>

---

## 🧭 What this is

A kernel tree that boots real Linux on the Exynos Galaxy S10 family: **Linux 7.3.8 with Exynos 9820 support**, one device tree per phone. It is not upstream Linux support yet. That is the goal. The previous Linux 7.2-rc2 baseline stays on branch `main-7.2` for rollback.

The kernel does not lock you into an operating system. **We run Debian on the phones**, with our own interface: [deck](https://github.com/omnipha/deck) (shell), [keel](https://github.com/omnipha/keel) (Wayland compositor) and [rudder](https://github.com/omnipha/rudder) (on-screen keyboard). That is our choice, not a requirement. Boot whatever you like on top of this kernel.

- 🧬 **One kernel per SoC.** The Exynos 9820 code lives once in the shared tree. Each phone only adds its own device tree and wiring, so most work carries over from phone to phone.
- 🔬 **Honest status.** Every result names the phone, the kernel build and the evidence. Nothing is claimed that was not measured.
- 📦 **Source, not an installer.** You get a buildable kernel, prebuilt [releases](https://github.com/omnipha/linux-samsung-s10-exynos9820/releases) and the notes to run them. There is no one-click image yet.

## 📱 Devices

| | Device | Model | SoC | Codename | Status | Details |
|---|---|---|---|---|---|---|
| 🟢 | **Galaxy S10+** | SM-G975F | Exynos 9820 | `beyond2lte` | Boots, wide hardware support | [S10+ status](Documentation/beyond2lte/STATUS.md) |
| 🟢 | **Galaxy S10** | SM-G973F | Exynos 9820 | `beyond1lte` | Boots, Wi-Fi, Bluetooth, audio, touch measured | [S10 status](Documentation/beyond1lte/STATUS.md) |
| ⚪ | Galaxy S10e | SM-G970F | Exynos 9820 | `beyond0lte` | Not supported yet | |
| ⚪ | Galaxy S10 5G | SM-G977B | Exynos 9820 | `beyondx` | Not supported yet | |
| ⚪ | **Galaxy Note 10** | SM-N970F | Exynos 9825 | `d1` | Planned. Same family as the 9820, no device tree yet | |

Snapdragon variants and the S10 Lite use different silicon and are out of scope.

A new phone on the same silicon mostly needs a device tree, not a new kernel. The Note 10 is the next one: its Exynos 9825 is a close relative of the 9820. Got an S10e, S10 5G or Note 10? [Open an issue](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues) and help us test.

## ✅ What works

Measured on one unit per model, Debian system, custom boot setup. Exact kernels, numbers and limits are in the per-device status pages. Results do not transfer between models.

| | Area | S10+ (`beyond2lte`) | S10 (`beyond1lte`) |
|---|---|---|---|
| 🥾 | Boot, storage | ✅ | ✅ |
| 🖥️ | Display, touch, interface | ✅ | ✅ with rotation sync |
| 📶 | Wi-Fi (BCM4375) | ✅ | ✅ with stall watchdog |
| 🔵 | Bluetooth | ✅ powers on, discovers | ✅ `hci0`, firmware loading at boot |
| 🔊 | Audio | ✅ capture, tone | ✅ audible playback, mic capture |
| 🔌 | USB | ✅ gadget, host mode | ✅ gadget networking |
| 🎮 | GPU (Mali-G76, Panfrost) | ✅ `kmscube` | not measured |
| 🔋 | Battery, charger, vibration | ✅ | not measured |
| 📷 | Cameras | 🟡 rear raw capture | 🟡 rear and front bring-up |
| 📡 | Mobile network, NFC, GNSS, sensor hub | 🟡 SIM-free modem link, NFC bring-up, GNSS tracking | not measured |

✅ measured, 🟡 partial. Wi-Fi and Bluetooth need device-specific firmware that this repository does not ship.

## 🤖 Developed on the phone

This kernel runs on the phones, and the phones develop it. Coding agents run on the S10, build the kernel on the S10, and the freshly built kernel boots that same S10. The phone is dev machine, test bench and target at once. Humans and agents work on it together.

- 🔁 Edit, build, reboot, measure, all on the device
- 🧪 Every change is booted as a one-shot entry first, with a rollback entry kept intact
- 📝 Findings go into issues and the status docs as they happen
- 🛠️ Kernel builds come from the phone itself, for example the [S10 release builds](https://github.com/omnipha/linux-samsung-s10-exynos9820/releases)

You can build on a PC too. Both paths: [S10+ build guide](Documentation/beyond2lte/build-and-release.md), [S10 build guide](Documentation/beyond1lte/build-and-release.md).

## 🚀 Try it

```sh
git clone https://github.com/omnipha/linux-samsung-s10-exynos9820.git
cd linux-samsung-s10-exynos9820
make O=out ARCH=arm64 LLVM=-17 beyond2lte_defconfig
make -j"$(nproc)" O=out ARCH=arm64 LLVM=-17 Image modules dtbs
```

Outputs: `out/arch/arm64/boot/Image` and the device tree for your phone in `out/arch/arm64/boot/dts/exynos/`: `exynos9820-beyond2lte.dtb` (S10+) or `exynos9820-beyond1lte.dtb` (S10). The S10 releases also use `beyond2lte_defconfig`. Needs Clang/LLVM, LLD, flex, bison, bc, pahole, OpenSSL and libelf headers, kmod.

Check each release's test status. An Image, DTB and modules are not a complete installer.

> ⚠️ **No tested installer or recovery procedure yet.** Bootloader and storage changes can brick the phone or erase data. Confirm your exact model, backups and recovery path first. Recovery material: [Documentation/beyond2lte/recovery](Documentation/beyond2lte/recovery/).

## 🤝 Join in

The fastest way to help is to use the thing. Install this kernel on your phone, install a coding agent on the phone, and clone this repo onto it. When something is missing, fix it right there on the device and open a pull request. The next person gets it for free.

- 🐛 [Open issues](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues)
- 📋 Report results with exact model, kernel build, config and logs. Strip serials, MACs, IPs and credentials.
- 🔀 Pull requests welcome. Merging here does not merge anything upstream.

## 📚 Docs

- [S10+ hardware status](Documentation/beyond2lte/STATUS.md) and [bring-up evidence](Documentation/beyond2lte/bringup-evidence.md)
- [S10 hardware status](Documentation/beyond1lte/STATUS.md) and [bring-up evidence](Documentation/beyond1lte/bringup-evidence.md)
- [Linux 7.3.8 rebase notes and rollback](Documentation/beyond2lte/kernel-7.3-rebase.md)
- [Recovery material](Documentation/beyond2lte/recovery/)
- [General Linux kernel README](README)

## 🙏 Credits and license

Built on [chiffathefox/exynos-9820-mainline-linux](https://github.com/chiffathefox/exynos-9820-mainline-linux). Wi-Fi work used [LineageOS/android_kernel_samsung_exynos9820](https://github.com/LineageOS/android_kernel_samsung_exynos9820/tree/a412cfaf86b980ce35cae96a35f678c8ea551575) and [pulpoff/linux-beyond0lte](https://github.com/pulpoff/linux-beyond0lte/tree/3c142b4624f3caf9cb0ee90324ef7d62616d2a64) as references. Thanks to [butztill/s10-linux](https://github.com/butztill/s10-linux/tree/d8135b2465b3a9f1c0e7f1f6be71451ad185b303) for S10 bring-up work. Authorship, SPDX identifiers and license terms are retained.

Kernel licensing: [COPYING](COPYING).
