<div align="center">

# 🐧 Linux for the Samsung Galaxy S10

**Mainline Linux on Exynos 9820. Developed on the phone, for the phone.**

![Kernel](https://img.shields.io/badge/Linux-7.2--rc2-FCC624?logo=linux&logoColor=black)
![SoC](https://img.shields.io/badge/SoC-Exynos%209820-1428A0?logo=samsung&logoColor=white)
![Arch](https://img.shields.io/badge/arch-arm64-0091BD?logo=arm&logoColor=white)
![Status](https://img.shields.io/badge/status-experimental-orange)
![Dev](https://img.shields.io/badge/developed%20on-the%20phone-brightgreen)

[📱 Devices](#-devices) · [🧭 Why this repo](#-why-this-repo) · [🚀 Try it](#-try-it) · [🤖 Developed on the phone](#-developed-on-the-phone) · [🤝 Contribute](#-contribute)

</div>

---

## 🧭 Why this repo

You have a Galaxy S10 and want real Linux on it, not Android with a chroot. This is the kernel tree for that: **Linux 7.2-rc2 with Exynos 9820 support**, a device tree per phone and a defconfig that boots a postmarketOS-based system.

- 🧬 **One kernel per SoC.** The Exynos 9820 code lives once. Each phone adds only its own device tree. That is how S10, S10+ and later siblings share work.
- 🔬 **Honest status.** Every hardware result names the phone, the kernel commit and the evidence. Nothing is claimed that was not measured.
- 📦 **Source, not an installer.** You get a buildable kernel and the notes to run it. There is no one-click image yet.

## 📱 Devices

| | Device | Model | Codename | Status | Details |
|---|---|---|---|---|---|
| 🟢 | **Galaxy S10+** | SM-G975F | `beyond2lte` | Boots, partial hardware support | [Status](Documentation/beyond2lte/STATUS.md) |
| 🟡 | **Galaxy S10** | SM-G973F | `beyond1lte` | Device tree builds, not tested on hardware | [Status](Documentation/beyond1lte/STATUS.md) |
| ⚪ | Galaxy S10e | SM-G970F | `beyond0lte` | Not supported yet | |
| ⚪ | Galaxy S10 5G | SM-G977B | `beyondx` | Not supported yet | |

Snapdragon variants and the S10 Lite use different silicon and are out of scope.

A new phone with the same SoC mostly needs a new device tree, not a new kernel. Got an S10e or S10 5G? [Open an issue](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues) and help us test.

## ✅ What works on the S10+

Measured on one SM-G975F, postmarketOS-based system, custom boot setup. Per-component evidence is in the [S10+ status](Documentation/beyond2lte/STATUS.md).

| | Component | State |
|---|---|---|
| 🥾 | Boot, storage | Boots, root filesystem mounts |
| 🖥️ | Display, touch | Console and Phosh render, touch hits confirmed |
| 📶 | Wi-Fi | BCM4375: scan, WPA2, DHCP, SSH |
| 🔵 | Bluetooth | Powers on, discovers devices |
| 🎮 | GPU | Mali-G76 with Panfrost renders `kmscube` |
| 🔌 | USB | Gadget networking and SSH |
| 🔋 | Battery, charger, vibration | Drivers bind, vibration works |
| 🔊 | Audio | Speaker and mic cards register, capture passes |
| 💪 | Stability | 3 h synthetic load without fatal signals (one unit) |
| 📷 📡 🧭 | Cameras, mobile network, sensors, GPS, NFC | Not verified yet |

Wi-Fi and Bluetooth need device-specific firmware that this repository does not ship.

## 🤖 Developed on the phone

This tree is **actively developed directly on the S10+**. Coding agents (OpenCode and friends) run on the phone, build the kernel on the phone, and the freshly built kernel boots that same phone. The phone is the dev machine, the test bench and the target at once.

- 🔁 Edit, build, reboot, measure, all on the device
- 🧪 The 3 h load test above compiled and hammered the phone with the same workload agents produce
- 📝 Findings land in issues and in the [status docs](Documentation/beyond2lte/STATUS.md) as they happen

You can build on a PC too. Both paths are in [Build, share and use](Documentation/beyond2lte/build-and-release.md).

## 🚀 Try it

```sh
git clone https://github.com/omnipha/linux-samsung-s10-exynos9820.git
cd linux-samsung-s10-exynos9820
make O=out ARCH=arm64 LLVM=-17 beyond2lte_defconfig
make -j"$(nproc)" O=out ARCH=arm64 LLVM=-17 Image modules dtbs
```

Outputs: `out/arch/arm64/boot/Image` and `out/arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dtb`. Needs Clang/LLVM 17, LLD, flex, bison, bc, pahole, OpenSSL and libelf headers, kmod.

Prebuilt kernels are under [Releases](https://github.com/omnipha/linux-samsung-s10-exynos9820/releases). Check each release's test status. An Image, DTB and modules are not a complete installer.

> ⚠️ **No tested installer or recovery procedure yet.** Bootloader and storage changes can brick the phone or erase data. Confirm your exact model, backups and recovery path first. Recovery material: [Documentation/beyond2lte/recovery](Documentation/beyond2lte/recovery/).

## 🗺️ The wider Omnipha family

Same idea, other chips: one Linux tree per SoC, device trees per phone.

| SoC | Repo |
|---|---|
| Qualcomm SDM670 | [linux-sdm670](https://github.com/omnipha/linux-sdm670) |
| Qualcomm SM6125 / SM6115 | [linux-sm61x5](https://github.com/omnipha/linux-sm61x5) |
| Qualcomm SM7635 | [linux-sm7635](https://github.com/omnipha/linux-sm7635) |
| Image definitions | [images](https://github.com/omnipha/images) |

## 🤝 Contribute

- 🐛 Browse [open issues](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues)
- 📋 Report results with exact model, kernel commit, config and logs. Strip serials, MACs, IPs and credentials.
- 🔀 Pull requests welcome. Merging here does not merge anything upstream; the goal is mainline.

## 📚 Docs

- [S10+ hardware status](Documentation/beyond2lte/STATUS.md)
- [S10 hardware status](Documentation/beyond1lte/STATUS.md)
- [S10+ bring-up evidence](Documentation/beyond2lte/bringup-evidence.md)
- [Stability run](Documentation/beyond2lte/stability-3629caa.md)
- [Build, share and use](Documentation/beyond2lte/build-and-release.md)
- [Recovery material](Documentation/beyond2lte/recovery/)
- [General Linux kernel README](README)

## 🙏 Credits and license

Built on [chiffathefox/exynos-9820-mainline-linux](https://github.com/chiffathefox/exynos-9820-mainline-linux). Wi-Fi work used [LineageOS/android_kernel_samsung_exynos9820](https://github.com/LineageOS/android_kernel_samsung_exynos9820/tree/a412cfaf86b980ce35cae96a35f678c8ea551575) and [pulpoff/linux-beyond0lte](https://github.com/pulpoff/linux-beyond0lte/tree/3c142b4624f3caf9cb0ee90324ef7d62616d2a64) as references. Thanks to [butztill/s10-linux](https://github.com/butztill/s10-linux/tree/d8135b2465b3a9f1c0e7f1f6be71451ad185b303) for S10 bring-up work. Results from other devices do not establish support here. Authorship, SPDX identifiers and license terms are retained.

Kernel licensing: [COPYING](COPYING).
