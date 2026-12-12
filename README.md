# Linux for Samsung Exynos 9820

An experimental Linux kernel tree for the Exynos Galaxy S10 family, based on **Linux 7.3.8** (with the previous Linux 7.2-rc2 baseline preserved on branch `main-7.2` for rollback). This is kernel source, not a complete operating system or an installation image. The Exynos 9820 changes are not yet upstream Linux support.

Hardware results below come from **one Galaxy S10+ SM-G975F (`beyond2lte`)**, using a postmarketOS-based system and a custom boot setup. They were measured on development kernels; they do not prove that the current `main` commit or another phone has been boot-tested.

## Devices

| Device | Exynos model | Codename | Status |
|---|---|---|---|
| Galaxy S10e | SM-G970F | `beyond0lte` | Not supported by this tree yet |
| Galaxy S10 | SM-G973F | `beyond1lte` | Device tree present; not tested on hardware |
| Galaxy S10+ | SM-G975F | `beyond2lte` | Boots with a custom setup; partial support |
| Galaxy S10 5G | SM-G977B | `beyondx` | Not supported by this tree yet |

Snapdragon models and the Galaxy S10 Lite use different hardware and are not supported by this tree.

## S10+ hardware status

| Component | Observed on the test device |
|---|---|
| Boot and storage | Linux boots and mounts the root filesystem. Earlier ext4 corruption occurred; long-term storage reliability is not established. |
| Display and touch | Framebuffer console and Phosh display work; touch input was confirmed. Native display control, brightness and suspend remain unverified. |
| Wi-Fi | BCM4375 over PCIe: scan, WPA2, DHCP and SSH worked with device-specific firmware and calibration data. |
| Bluetooth | The controller powered on and discovered nearby devices. Pairing, audio and suspend remain unverified. |
| GPU | Mali-G76 with Panfrost rendered `kmscube`; thermal throttling and suspend remain unverified. |
| USB | Gadget networking and SSH worked; automatic data routing was verified on warm boots. Dual-role switching and host mode root hubs verified at high speed ([#16](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/16)); unpowered OTG requires MAX77705 VBUS boost. |
| Battery and vibration | Battery and charger drivers bound, and a vibration test worked. Charging and haptic behavior are not fully characterized. |
| Audio | Speaker and microphone cards registered; capture tests passed. Audible playback and call audio remain unverified. |
| Rear main camera (S5K2L4) | 2016×1512 raw frames were captured on 2026-11-29 on three runs over two kernels: `7.2.0-rc2-g4aab4640cab6` (mean 69.03 LSB at maximum exposure/gain, versus mean 64.01 black pedestal at minimum settings, [#4](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/4)) and the main-based `7.2.0-rc2-gcf43bd497a47` (means 72.47 and 70.90 LSB across two one-shot boots, [#63](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/63)). On the second one-shot boot the on-boot capture needed a module reload before it worked; see [bring-up evidence](Documentation/beyond2lte/bringup-evidence.md).  On the third one-shot boot of `7.2.0-rc2-g44bf8060a201` the on-boot capture worked without a manual reload (mean 69.93 LSB), confirming the initramfs firmware-table fix ([#66](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/66)). The fourth one-shot boot of the same kernel (2026-11-30) reproduced it (mean 70.59 LSB, same exposure/gain); the seventh one-shot boot (2026-11-30, `7.2.0-rc2-gac6496b086e6`) reproduced it again unattended (mean 71.97 LSB). Colour, focus and the other cameras are not verified. |
| Mobile network, sensors, GPS and NFC | Shannon s5000ap DT nodes and userspace scaffolding ported ([#9](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/9)); on the 2026-11-29 one-shot of the `origin/main` kernel the SIM-free CP boot passed the EL3 auth SMC after the MAIN size fix, brought the SBD link up and answered IMEI/CSQ/COPS/CREG queries with PLMN 26203 visible; without a SIM it stops at `sim-missing` ([#63](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/63)).  On 2026-11-29, a third one-shot boot of kernel `7.2.0-rc2-g44bf8060a201` ([#6](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/6)) reproduced the SIM-free CP link and added NFC: `/sys/class/nfc/nfc0` exists, `s3fwrn5_i2c` binds to `nfc@27` and `s10-nfc-clkout` programs the clock-request bit; in the fourth one-shot run (2026-11-30) the missing RF register table (stock `sec_s3nrn82_rfreg.bin` installed under the driver-expected name, device-private) made `rfreg configuration update: success` appear, and `NFC_CMD_DEV_UP` + `NFC_CMD_START_POLL` both succeed; a physical tag test is still pending. In the seventh one-shot run (2026-11-30, `origin/main` `ac6496b08`, PR #81) the bring-up service established the full CP link unattended (SBD, `ttyCP0`/`ttyCP1`, `s10modemd.py`) and ModemManager created the modem SIM-free, again stopping at `sim-missing`. Mobile data, sensors, GPS and NFC tag reading remain unverified. |
| Sensor hub / GNSS transport (BCM4773 / BCM47752) | Measured 2026-11-30 in the one-shot run of kernel `7.2.0-rc2-g2b8c4b98fc4b` ([PR #75](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/75)): SPI17 (USI16) probes with the `brcm,bcm47752`/`ssp,BCM4773` node, the DT GPIO phandles match the stock pin map (`gpg0-2` GPS power enable, `gpa1-7` host-req, `gpg4-1`/`gpg4-2` MCU req/resp, `gpa4-0` shub-int, `gpa0-5` batch-wake) at 25 MHz, `vdd_mcu_1p8` (LDO21M) is enabled at 1.8 V, `ssp_bcm477x` binds and creates `/dev/ttyBCM` with host-req IRQ 132, `gps_pwr_en=1` is accepted and an `mcu_req` pulse is answered (`mcu_resp=1`), and `host_req` stays silent and un-armed as a wakeup source ([#8](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/8)). A GNSS fix still needs the device-only proprietary `lhd`/`gpsd`/`bbd_patch` chain; see [gnss-bcm4773.md](Documentation/beyond2lte/gnss-bcm4773.md). **ROM-level SSI exchange measured 2026-11-30** in the one-shot run of `7.2.0-rc2-g0d95b91157c2` (PR #80): the firmware-free BBD probe got a SYNC, a reliable `GET_VERSION` ACK and RPC `0x03` with `asic_version 0x004775b0` / `rom_version 0x0004527c` over `/dev/ttyBCM` — the BCM4775 B0 ROM answers, the proprietary chain is still required for a fix. Re-confirmed in the seventh one-shot run of `7.2.0-rc2-gac6496b086e6` (`origin/main` `ac6496b08`) after repairing a broken probe install; the hook now refuses to exec a copy of itself. **Eighth one-shot run measured 2026-11-30** (`7.2.0-rc2-gf3be595e2a54`, PRs #89/#90/#91/#93/#94): the stock `lhd` daemon runs on mainline — the busy loop was `WaitForProperty("hwservicemanager.ready")` (no Android property service), fixed device-only with an `LD_PRELOAD` shim, and the BCM47752 firmware patch now downloads and verifies through mainline `/dev/bbd_patch` (hub answers with patched ROM `545126`, `FD_DONE bOk=1`, `esw_ready=1`). The post-patch `ESW:CRASHED` loop was resolved by eliminating `strace` perturbation during the 909 KB download, adding `/sys/bbd/` sysfs compatibility (`lk_enable`, `lk_timeout`, `bbd`, `pl`), `/dev/bbd_urgent_patch` (immediate EOF), and implementing hardware MCU reset delivery (`BBD:RESET_REQ`). Stock `gpsd` was successfully docked to `lhd` via named pipes (`/data/vendor/gps/.pipe.gpsd_to_lhd.{to_server,to_client}`) after providing APEX runtime libraries (`com.android.i18n`); both daemons run stably in steady state, `gpsd` writes hardware chip identification `Broadcom,BCM4775,545215`, and exchanges sensor RPCs over SPI without crashing (`rx_frames=2439`, `rx_sensor_rpcs=55`, 0 errors, `esw_ready=1`, `last_cmd=ESW:READY`). **Phase 9 measured 2026-11-30** (`7.2.0-rc2-g9d36288c3cee`): live 30 s GNSS navigation session via reverse-engineered binary HAL IPC (`s10-gnss-session.py`, `gpsd` with `lhd-libpropshim.so` + `SensorsEnable="false"`) delivered 29 1-Hz epochs / 370 NMEA sentences (+1114 SPI frames, 0 errors, 0 crashes) and tracked GLONASS slot 5 indoors at 32.5–33.4 dB-Hz; standalone BCM47752 SSP sensor client (`s10-ssp-sensor.py`, RPC `0x20`/`0x21`) verified `WHOAMI=0x55`, `FW_REV=22072000`, 34 sensors (`0x00050f773f07f6bf`), and live simultaneous 20 Hz Accelerometer (118 samples, `≈ -1.008 g` Z) + Gyroscope (102 samples) streams (+133 sensor RPCs, 0 errors). Open: outdoor 3D GNSS PVT fix (≥4 SVs) and in-kernel `/dev/bbd_shmd`/IIO sensor bridge. |

The Wi-Fi and Bluetooth tests required device-specific firmware or calibration files not supplied by this repository. Results can differ across hardware revisions. See [hardware status](Documentation/beyond2lte/STATUS.md) and [bring-up evidence](Documentation/beyond2lte/bringup-evidence.md) for exact configurations, measurements and limitations.

## Build

The documented cross-build uses Clang/LLVM 17, LLD, flex, bison, bc, pahole, development headers for OpenSSL and libelf, and kmod/depmod.

```sh
git clone https://github.com/omnipha/linux-samsung-s10-exynos9820.git
cd linux-samsung-s10-exynos9820
make O=out ARCH=arm64 LLVM=-17 beyond2lte_defconfig
make -j"$(nproc)" O=out ARCH=arm64 LLVM=-17 Image modules dtbs
```

The outputs include `out/arch/arm64/boot/Image` and `out/arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dtb`. The `beyond1lte` device tree is also built but has not been tested on that device. Building is not a boot or hardware test.

Build on a computer or on the phone itself. [Build, download and deployment instructions](Documentation/beyond2lte/build-and-release.md) cover both paths and publishing manually; [downloadable kernel builds](https://github.com/omnipha/linux-samsung-s10-exynos9820/releases) are under Releases. Check each release's device-test status: an Image, device tree and modules are not a complete installer.

There is no general-purpose installer or verified recovery procedure. Bootloader or storage changes can make the phone unbootable or erase data. Verify the exact model, backups and recovery path before changing a device.

## Documentation

- [Measured S10+ hardware status and build details](Documentation/beyond2lte/STATUS.md)
- [Linux 7.3.8 rebase notes and rollback](Documentation/beyond2lte/kernel-7.3-rebase.md)
- [S10+ bring-up evidence](Documentation/beyond2lte/bringup-evidence.md)
- [Device-specific recovery material](Documentation/beyond2lte/recovery/)
- [General Linux kernel README](README)

## Credits and license

The Exynos 9820 foundation builds on [chiffathefox/exynos-9820-mainline-linux](https://github.com/chiffathefox/exynos-9820-mainline-linux). Wi-Fi work used [LineageOS/android_kernel_samsung_exynos9820](https://github.com/LineageOS/android_kernel_samsung_exynos9820/tree/a412cfaf86b980ce35cae96a35f678c8ea551575) and [pulpoff/linux-beyond0lte](https://github.com/pulpoff/linux-beyond0lte/tree/3c142b4624f3caf9cb0ee90324ef7d62616d2a64) as references. Thanks to [butztill/s10-linux](https://github.com/butztill/s10-linux/tree/d8135b2465b3a9f1c0e7f1f6be71451ad185b303) for S10 bring-up work. Results from other devices do not establish S10+ support. Retain authorship, SPDX identifiers and applicable license terms when adapting code.

Kernel licensing information: [COPYING](COPYING).
