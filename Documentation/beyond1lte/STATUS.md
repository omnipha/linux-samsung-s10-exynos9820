# Galaxy S10 (SM-G973F, `beyond1lte`)

**Status: device tree builds, not tested on hardware.**

| Item | State |
|---|---|
| Device tree | `arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts` present, built with `dtbs` |
| Defconfig | No dedicated one. `beyond2lte_defconfig` is the closest starting point |
| Boot on a real S10 | Not tested |
| Wi-Fi | Device tree wiring present (`beyond1lte-wlan`, PR #35). Not tested on hardware |
| Everything else | Not verified |

The S10 shares the Exynos 9820 SoC with the S10+, so most SoC-level work carries over. Panel, battery, regulators and calibration data differ per phone and need their own verification.

## Build

```sh
make O=out ARCH=arm64 LLVM=-17 beyond2lte_defconfig
make -j"$(nproc)" O=out ARCH=arm64 LLVM=-17 dtbs
# out/arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dtb
```

## Help test

Own an SM-G973F? Boot results, `dmesg` and what worked are welcome as [issues](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues). Strip serials, MACs, IPs and credentials. Back up first: there is no tested recovery procedure for this model.

S10+ results are in [../beyond2lte/STATUS.md](../beyond2lte/STATUS.md). They do not apply to this phone.
