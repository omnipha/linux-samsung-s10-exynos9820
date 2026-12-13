# Galaxy S10 (SM-G973F, `beyond1lte`)

Measured on one unit (`mb013`). Results from the S10+ do not apply here, and this unit does not prove other S10 units. Details and raw measurements: [bring-up evidence](bringup-evidence.md).

| Area | State | Details |
|---|---|---|
| Boot, storage | Boots the postmarketOS-based system with the repository kernel. A release build was boot-stable for 22 h. | [build and release](build-and-release.md) |
| Display, touch | Simple framebuffer, Phoc/Phosh render. Touch matrix follows display rotation (4 targets, measured Wayland tap accuracy). | [phosh-display-touch.md](phosh-display-touch.md) |
| Wi-Fi | BCM4375 over PCIe. A `scan ret=-12` stall is handled by a watchdog and a resume fix: 5/5 `rtcwake` and 2/2 `systemctl suspend` cycles reconnected. | [wifi-stall.md](wifi-stall.md) |
| Bluetooth | Controller on UART HCI, `hci0` up. Patch firmware loads at boot through a service. Firmware is not in this repository. | [bluetooth-firmware.md](bluetooth-firmware.md) |
| Audio | CS47L93 codec and CS35L40 amps register. Speaker playback confirmed audible by the owner, microphone capture measured after routing fixes. | [audio-mixer.md](audio-mixer.md) |
| USB | Peripheral mode, high speed, NCM gadget networking. | [bring-up evidence](bringup-evidence.md) |
| Crash log memory | `ramoops` reserved region inherited from the common device tree. | [bring-up evidence](bringup-evidence.md) |
| Cameras | Rear (S5K2L4) and front (S5K3J1) device tree bring-up and capture work documented, autofocus notes included. Image quality and the other cameras are not verified. | [camera-autofocus.md](camera-autofocus.md) |
| GPU, battery, charger, vibration, mobile network, sensors, GNSS, NFC | Not measured on this phone. | |

## Build

The S10 uses the shared Exynos 9820 code. There is no separate defconfig; releases use `beyond2lte_defconfig` and the `beyond1lte` device tree.

```sh
make O=out ARCH=arm64 LLVM=-17 beyond2lte_defconfig
make -j"$(nproc)" O=out ARCH=arm64 LLVM=-17 Image modules dtbs
# out/arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dtb
```

Prebuilt S10 kernels: [releases tagged `beyond1lte-kernel-*`](https://github.com/omnipha/linux-samsung-s10-exynos9820/releases). Full guide: [build-and-release.md](build-and-release.md).

## Help test

Own an SM-G973F? Post boot results and what worked as [issues](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues). Strip serials, MACs, IPs and credentials. Back up first: there is no tested recovery procedure for this model. Hardware revisions can differ.

S10+ results: [../beyond2lte/STATUS.md](../beyond2lte/STATUS.md).
