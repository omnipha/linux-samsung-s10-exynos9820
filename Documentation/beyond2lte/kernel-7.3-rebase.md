# Linux 7.3 rebase

Status: inventory (`#350`), `v7.3.8` commit classification (`#351`), `v7.3.8` replay (`#352`), `beyond2lte` measurement (`#353` + `#359`–`#364`), and promotion to `main` (`#355`) completed; `beyond1lte` hardware verification (`#354`) remains open pending physical `SM-G973F` device access. The previous `7.2-rc2` baseline is preserved on branch `main-7.2`.

## Measured baseline

- Current `origin/main`: `5c6bea6548663fc7d9890b915553d26e26256463` (`media: s5p-mfc: deliver deferred LAST buffer on empty dst_queue and fix OOT install (#349)`).
- Official upstream base contained by `main`: Linux `v7.2-rc2` (`8cdeaa50eae8dad34885515f62559ee83e7e8dda`).
- Repository delta above `v7.2-rc2`:
  - **Commits**: **458** ahead, 0 behind (**410** non-merge + **48** merge commits, verified via GitHub `compare/8cdeaa50...5c6bea654`).
  - **Files (fresh `git diff`)**: **520** changed files (**350** added `A`, **169** modified `M`, **1** renamed `R070`) via `git diff --name-status 8cdeaa50eae8dad34885515f62559ee83e7e8dda^{tree} origin/main^{tree}`.
  - **Note on 300 vs 520**: GitHub REST `/compare` truncates `.files` at 300 entries; direct `git diff` against the `v7.2-rc2` tree reports the complete set of 520 files. Note also that in a shallow clone whose `.git/shallow` cuts inside `origin/main`, `git rev-list --count $OLD..origin/main` reports only the shallow suffix (340 commits) until `--shallow-exclude=$OLD` is fetched.
- Rebase target: official Linux `v7.3.8` (`5c986616994475d0e5f56f22dfddd2fadcd2c07b`, released 2026-12-06). Linux 7.4 is still a release candidate.
- `test/rebase-7.3.5` is 285 commits behind current `main` and is not a starting point.

Verification commands:

```sh
git diff --name-status 8cdeaa50eae8dad34885515f62559ee83e7e8dda^{tree} origin/main^{tree} | wc -l
gh api repos/omnipha/linux-samsung-s10-exynos9820/compare/8cdeaa50eae8dad34885515f62559ee83e7e8dda...5c6bea6548663fc7d9890b915553d26e26256463 --jq '.ahead_by, .behind_by, (.commits | length)'
```

## Issues

| Step | Issue | Device | Status |
|---|---|---|---|
| Inventory | #350 | all S10 | Done (PR #356) |
| Drop upstream duplicates | #351 | all S10 | Done |
| Replay onto v7.3.8 | #352 | all S10 | Done (`rebase-7.3.8`) |
| Boot and measure | #353 | beyond2lte | Done (`7.3.8-00388-g76cb3ec3fd29`) |
| Verify shared result | #354 | beyond1lte | Open (DTB built; hardware unavailable) |
| Promote and document rollback | #355 | all S10 | Done (`main` -> `v7.3.8`, rollback `main-7.2`) |

## Rules

- Replay commits with `git rebase --onto` via `tools/rebase-to.sh`. Do not replace the tree by copying source.
- Keep commits separate. Drop a commit only when `v7.3.8` already provides its behavior.
- Do not force-push `main`. Keep the 7.2 line and boot entry as rollback.
- Record measurements before changing the default boot entry.
- Board-specific changes stay in the matching device tree (`exynos9820-beyond1lte.dts` vs `exynos9820-beyond2lte.dts`).

## Inventory summary (#350)

| Group | Total files | Added (`A`) | Modified (`M`) | Renamed (`R`) |
|---|---:|---:|---:|---:|
| Drivers, core kernel & configs | 201 | 57 | 144 | 0 |
| Device trees & DT bindings (DTS, headers, YAML schemas) | 34 | 19 | 14 | 1 |
| Userspace tools (`tools/`) | 146 | 140 | 6 | 0 |
| Documentation, firmware & metadata | 139 | 134 | 5 | 0 |
| **Total** | **520** | **350** | **169** | **1** |

## File inventory: Added vs Modified from mainline

### 1. Drivers, core kernel & configs (201: 57 A, 144 M)

#### `arch/arm64` (3: 1 added, 2 modified)

- **Modified / renamed from mainline:** `arch/arm64/configs/defconfig`, `arch/arm64/mm/init.c`
- **Added by repository:** `arch/arm64/configs/beyond2lte_defconfig`

#### `drivers/bluetooth` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/bluetooth/hci_bcm.c`

#### `drivers/clk` (9: 1 added, 8 modified)

- **Modified / renamed from mainline:** `drivers/clk/clk-s2mps11.c`, `drivers/clk/samsung/Makefile`, `drivers/clk/samsung/clk-acpm.c`, `drivers/clk/samsung/clk-exynos-arm64.c`, `drivers/clk/samsung/clk-exynos-clkout.c`, `drivers/clk/samsung/clk-pll.c`, `drivers/clk/samsung/clk-pll.h`, `drivers/clk/samsung/clk.c`
- **Added by repository:** `drivers/clk/samsung/clk-exynos9820.c`

#### `drivers/clocksource` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/clocksource/exynos_mct.c`

#### `drivers/cpufreq` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/cpufreq/cpufreq-dt.c`

#### `drivers/cpuidle` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/cpuidle/cpuidle-psci.c`

#### `drivers/devfreq` (3: 1 added, 2 modified)

- **Modified / renamed from mainline:** `drivers/devfreq/Kconfig`, `drivers/devfreq/Makefile`
- **Added by repository:** `drivers/devfreq/exynos9820-mif.c`

#### `drivers/dma` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/dma/pl330.c`

#### `drivers/extcon` (5: 3 added, 2 modified)

- **Modified / renamed from mainline:** `drivers/extcon/Kconfig`, `drivers/extcon/Makefile`
- **Added by repository:** `drivers/extcon/extcon-madera.c`, `drivers/extcon/extcon-madera.h`, `drivers/extcon/extcon-max77705.c`

#### `drivers/firmware` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/firmware/samsung/exynos-acpm.c`

#### `drivers/gpu` (12: 1 added, 11 modified)

- **Modified / renamed from mainline:** `drivers/gpu/drm/panfrost/panfrost_devfreq.c`, `drivers/gpu/drm/panfrost/panfrost_device.c`, `drivers/gpu/drm/panfrost/panfrost_device.h`, `drivers/gpu/drm/panfrost/panfrost_drv.c`, `drivers/gpu/drm/panfrost/panfrost_gpu.c`, `drivers/gpu/drm/panfrost/panfrost_mmu.c`, `drivers/gpu/drm/sysfb/drm_sysfb_helper.h`, `drivers/gpu/drm/sysfb/drm_sysfb_modeset.c`, `drivers/gpu/drm/sysfb/simpledrm.c`, `drivers/gpu/drm/tiny/Kconfig`, `drivers/gpu/drm/tiny/Makefile`
- **Added by repository:** `drivers/gpu/drm/tiny/exynos9820-decon.c`

#### `drivers/hwmon` (3: 1 added, 2 modified)

- **Modified / renamed from mainline:** `drivers/hwmon/Kconfig`, `drivers/hwmon/Makefile`
- **Added by repository:** `drivers/hwmon/s2mps20-hwmon.c`

#### `drivers/i2c` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/i2c/busses/i2c-exynos5.c`

#### `drivers/iio` (15: 6 added, 9 modified)

- **Modified / renamed from mainline:** `drivers/iio/adc/exynos_adc.c`, `drivers/iio/common/ssp_sensors/Kconfig`, `drivers/iio/common/ssp_sensors/Makefile`, `drivers/iio/common/ssp_sensors/ssp_dev.c`, `drivers/iio/common/ssp_sensors/ssp_spi.c`, `drivers/iio/health/Kconfig`, `drivers/iio/health/max30102.c`, `drivers/iio/proximity/Kconfig`, `drivers/iio/proximity/Makefile`
- **Added by repository:** `drivers/iio/common/ssp_sensors/ssp_bcm477x_core.c`, `drivers/iio/common/ssp_sensors/ssp_bcm477x_iio.c`, `drivers/iio/common/ssp_sensors/ssp_bcm477x_iio.h`, `drivers/iio/common/ssp_sensors/ssp_bcm477x_tl.h`, `drivers/iio/proximity/ssp_proximity_sensor.c`, `drivers/iio/proximity/sx9330.c`

#### `drivers/input` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/input/touchscreen/s6sy761.c`

#### `drivers/iommu` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/iommu/exynos-iommu.c`

#### `drivers/mailbox` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/mailbox/exynos-mailbox.c`

#### `drivers/media` (37: 26 added, 11 modified)

- **Modified / renamed from mainline:** `drivers/media/platform/samsung/Kconfig`, `drivers/media/platform/samsung/Makefile`, `drivers/media/platform/samsung/s5p-mfc/regs-mfc-v12.h`, `drivers/media/platform/samsung/s5p-mfc/s5p_mfc.c`, `drivers/media/platform/samsung/s5p-mfc/s5p_mfc_cmd_v6.c`, `drivers/media/platform/samsung/s5p-mfc/s5p_mfc_common.h`, `drivers/media/platform/samsung/s5p-mfc/s5p_mfc_ctrl.c`, `drivers/media/platform/samsung/s5p-mfc/s5p_mfc_ctrl.h`, `drivers/media/platform/samsung/s5p-mfc/s5p_mfc_dec.c`, `drivers/media/platform/samsung/s5p-mfc/s5p_mfc_enc.c`, `drivers/media/platform/samsung/s5p-mfc/s5p_mfc_opr_v6.c`
- **Added by repository:** `drivers/media/platform/samsung/exynos-smfc/Kconfig`, `drivers/media/platform/samsung/exynos-smfc/Makefile`, `drivers/media/platform/samsung/exynos-smfc/smfc-regs.c`, `drivers/media/platform/samsung/exynos-smfc/smfc-regs.h`, `drivers/media/platform/samsung/exynos-smfc/smfc-stream-parser.c`, `drivers/media/platform/samsung/exynos-smfc/smfc-v4l2-ioctls.c`, `drivers/media/platform/samsung/exynos-smfc/smfc.c`, `drivers/media/platform/samsung/exynos-smfc/smfc.h`, `drivers/media/platform/samsung/exynos9820-camera/Kconfig`, `drivers/media/platform/samsung/exynos9820-camera/Makefile`, `drivers/media/platform/samsung/exynos9820-camera/ak7374.c`, `drivers/media/platform/samsung/exynos9820-camera/exynos9820-csis-settle.h`, `drivers/media/platform/samsung/exynos9820-camera/exynos9820-csis.c`, `drivers/media/platform/samsung/exynos9820-camera/s10-cam-bus.c`, `drivers/media/platform/samsung/exynos9820-camera/s10-cam-bus.h`, `drivers/media/platform/samsung/exynos9820-camera/s10-cam-eeprom.c`, `drivers/media/platform/samsung/exynos9820-camera/s10-cis-clock.c`, `drivers/media/platform/samsung/exynos9820-camera/s10-isppre-clock.c`, `drivers/media/platform/samsung/exynos9820-camera/s10-isppre-hold.c`, `drivers/media/platform/samsung/exynos9820-camera/s10-ois-mcu.c`, `drivers/media/platform/samsung/exynos9820-camera/s10-s2mpb02.c`, `drivers/media/platform/samsung/exynos9820-camera/s10-s2mpb02.h`, `drivers/media/platform/samsung/exynos9820-camera/s10-s2mpb03.c`, `drivers/media/platform/samsung/exynos9820-camera/s5k-cis.c`, `drivers/media/platform/samsung/exynos9820-camera/s5k-fw-manifest.h`, `drivers/media/platform/samsung/exynos9820-camera/s5k-fw.h`

#### `drivers/mfd` (5: 0 added, 5 modified)

- **Modified / renamed from mainline:** `drivers/mfd/madera-core.c`, `drivers/mfd/max77705.c`, `drivers/mfd/sec-acpm.c`, `drivers/mfd/sec-common.c`, `drivers/mfd/sec-irq.c`

#### `drivers/net` (10: 0 added, 10 modified)

- **Modified / renamed from mainline:** `drivers/net/wireless/broadcom/brcm80211/brcmfmac/bus.h`, `drivers/net/wireless/broadcom/brcm80211/brcmfmac/cfg80211.c`, `drivers/net/wireless/broadcom/brcm80211/brcmfmac/chip.c`, `drivers/net/wireless/broadcom/brcm80211/brcmfmac/feature.c`, `drivers/net/wireless/broadcom/brcm80211/brcmfmac/feature.h`, `drivers/net/wireless/broadcom/brcm80211/brcmfmac/msgbuf.c`, `drivers/net/wireless/broadcom/brcm80211/brcmfmac/msgbuf.h`, `drivers/net/wireless/broadcom/brcm80211/brcmfmac/p2p.c`, `drivers/net/wireless/broadcom/brcm80211/brcmfmac/pcie.c`, `drivers/net/wireless/broadcom/brcm80211/include/brcm_hw_ids.h`

#### `drivers/nfc` (5: 0 added, 5 modified)

- **Modified / renamed from mainline:** `drivers/nfc/s3fwrn5/core.c`, `drivers/nfc/s3fwrn5/firmware.c`, `drivers/nfc/s3fwrn5/i2c.c`, `drivers/nfc/s3fwrn5/nci.c`, `drivers/nfc/s3fwrn5/phy_common.c`

#### `drivers/pci` (3: 1 added, 2 modified)

- **Modified / renamed from mainline:** `drivers/pci/controller/dwc/Kconfig`, `drivers/pci/controller/dwc/Makefile`
- **Added by repository:** `drivers/pci/controller/dwc/pcie-exynos9820.c`

#### `drivers/phy` (5: 1 added, 4 modified)

- **Modified / renamed from mainline:** `drivers/phy/samsung/Makefile`, `drivers/phy/samsung/phy-exynos5-usbdrd.c`, `drivers/phy/samsung/phy-samsung-ufs.c`, `drivers/phy/samsung/phy-samsung-ufs.h`
- **Added by repository:** `drivers/phy/samsung/phy-exynos9820-ufs.c`

#### `drivers/pinctrl` (4: 0 added, 4 modified)

- **Modified / renamed from mainline:** `drivers/pinctrl/samsung/pinctrl-exynos-arm64.c`, `drivers/pinctrl/samsung/pinctrl-exynos.c`, `drivers/pinctrl/samsung/pinctrl-samsung.c`, `drivers/pinctrl/samsung/pinctrl-samsung.h`

#### `drivers/pmdomain` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/pmdomain/samsung/exynos-pm-domains.c`

#### `drivers/power` (5: 1 added, 4 modified)

- **Modified / renamed from mainline:** `drivers/power/supply/Kconfig`, `drivers/power/supply/Makefile`, `drivers/power/supply/max17042_battery.c`, `drivers/power/supply/max77705_charger.c`
- **Added by repository:** `drivers/power/supply/s10-mfc-charger.c`

#### `drivers/regulator` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/regulator/s2mps11.c`

#### `drivers/rtc` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `drivers/rtc/rtc-s5m.c`

#### `drivers/soc` (9: 3 added, 6 modified)

- **Modified / renamed from mainline:** `drivers/soc/samsung/Kconfig`, `drivers/soc/samsung/Makefile`, `drivers/soc/samsung/exynos-chipid.c`, `drivers/soc/samsung/exynos-pmu.c`, `drivers/soc/samsung/exynos-pmu.h`, `drivers/soc/samsung/gs101-pmu.c`
- **Added by repository:** `drivers/soc/samsung/exynos850-pmu.c`, `drivers/soc/samsung/exynos9820-g3d.c`, `drivers/soc/samsung/exynos9820-pmu.c`

#### `drivers/thermal` (3: 1 added, 2 modified)

- **Modified / renamed from mainline:** `drivers/thermal/samsung/Kconfig`, `drivers/thermal/samsung/Makefile`
- **Added by repository:** `drivers/thermal/samsung/acpm-tmu.c`

#### `drivers/ufs` (2: 0 added, 2 modified)

- **Modified / renamed from mainline:** `drivers/ufs/host/ufs-exynos.c`, `drivers/ufs/host/ufs-exynos.h`

#### `drivers/usb` (3: 1 added, 2 modified)

- **Modified / renamed from mainline:** `drivers/usb/typec/Kconfig`, `drivers/usb/typec/Makefile`
- **Added by repository:** `drivers/usb/typec/max77705-typec.c`

#### `drivers/video` (5: 2 added, 3 modified)

- **Modified / renamed from mainline:** `drivers/video/backlight/Kconfig`, `drivers/video/backlight/Makefile`, `drivers/video/fbdev/core/fbcon.c`
- **Added by repository:** `drivers/video/backlight/s6e3ha9_beyond1_bl.c`, `drivers/video/backlight/s6e3ha9_beyond2_bl.c`

#### `drivers/watchdog` (2: 0 added, 2 modified)

- **Modified / renamed from mainline:** `drivers/watchdog/Kconfig`, `drivers/watchdog/s3c2410_wdt.c`

#### `fs/buffer.c` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `fs/buffer.c`

#### `fs/ext4` (2: 0 added, 2 modified)

- **Modified / renamed from mainline:** `fs/ext4/balloc.c`, `fs/ext4/mballoc.c`

#### `fs/jbd2` (2: 0 added, 2 modified)

- **Modified / renamed from mainline:** `fs/jbd2/commit.c`, `fs/jbd2/journal.c`

#### `fs/proc` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `fs/proc/page.c`

#### `include/linux` (14: 2 added, 12 modified)

- **Modified / renamed from mainline:** `include/linux/buffer_head.h`, `include/linux/cpuhotplug.h`, `include/linux/damon.h`, `include/linux/fs.h`, `include/linux/iio/common/ssp_sensors.h`, `include/linux/mfd/madera/core.h`, `include/linux/mfd/max77705-private.h`, `include/linux/mfd/samsung/core.h`, `include/linux/mfd/samsung/irq.h`, `include/linux/page_ext.h`, `include/linux/power/max77705_charger.h`, `include/linux/soc/samsung/exynos-regs-pmu.h`
- **Added by repository:** `include/linux/mfd/samsung/s2mps19.h`, `include/linux/mfd/samsung/s2mps20.h`

#### `include/trace` (1: 1 added, 0 modified)

- **Added by repository:** `include/trace/events/s10_decon.h`

#### `mm/compaction.c` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `mm/compaction.c`

#### `mm/damon` (2: 0 added, 2 modified)

- **Modified / renamed from mainline:** `mm/damon/ops-common.c`, `mm/damon/sysfs-schemes.c`

#### `mm/filemap.c` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `mm/filemap.c`

#### `mm/madvise.c` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `mm/madvise.c`

#### `mm/mincore.c` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `mm/mincore.c`

#### `mm/shrinker.c` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `mm/shrinker.c`

#### `mm/shrinker_debug.c` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `mm/shrinker_debug.c`

#### `mm/slub.c` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `mm/slub.c`

#### `net/bluetooth` (2: 0 added, 2 modified)

- **Modified / renamed from mainline:** `net/bluetooth/hci_core.c`, `net/bluetooth/hci_sync.c`

#### `net/nfc` (2: 0 added, 2 modified)

- **Modified / renamed from mainline:** `net/nfc/nci/ntf.c`, `net/nfc/nci/rsp.c`

#### `sound/soc` (6: 4 added, 2 modified)

- **Modified / renamed from mainline:** `sound/soc/samsung/Kconfig`, `sound/soc/samsung/Makefile`
- **Added by repository:** `sound/soc/samsung/s10-abox-session.c`, `sound/soc/samsung/s10-abox.h`, `sound/soc/samsung/snd-soc-s10-abox.c`, `sound/soc/samsung/snd-soc-s10-mic.c`

### 2. Device trees & DT bindings (34: 19 A, 14 M, 1 R)

Split across runtime DTS/headers (`14`: `11 A`, `3 M`) and YAML schema bindings (`20`: `8 A`, `11 M`, `1 R`).

#### `Documentation/devicetree/bindings` (20: 8 added, 11 modified, 1 renamed)

- **Modified / renamed from mainline:** `Documentation/devicetree/bindings/clock/samsung,s2mps11.yaml`, `Documentation/devicetree/bindings/gpu/arm,mali-bifrost.yaml`, `Documentation/devicetree/bindings/hwinfo/samsung,exynos-chipid.yaml`, `Documentation/devicetree/bindings/i2c/i2c-exynos5.yaml`, `Documentation/devicetree/bindings/iio/adc/samsung,exynos-adc.yaml`, `Documentation/devicetree/bindings/iio/health/maxim,max30102.yaml`, `Documentation/devicetree/bindings/media/samsung,s5p-mfc.yaml`, `Documentation/devicetree/bindings/net/bluetooth/brcm,bluetooth.yaml`, `Documentation/devicetree/bindings/phy/samsung,usb3-drd-phy.yaml`, `Documentation/devicetree/bindings/power/pd-samsung.yaml`, `Documentation/devicetree/bindings/soc/google/google,gs101-pmu-intr-gen.yaml -> Documentation/devicetree/bindings/soc/samsung/samsung,exynos850-pmu-intr-gen.yaml` (R070), `Documentation/devicetree/bindings/soc/samsung/exynos-pmu.yaml`
- **Added by repository:** `Documentation/devicetree/bindings/extcon/maxim,max77705-muic.yaml`, `Documentation/devicetree/bindings/iio/imu/brcm,bcm47752.yaml`, `Documentation/devicetree/bindings/iio/proximity/semtech,sx9330.yaml`, `Documentation/devicetree/bindings/leds/backlight/samsung,s6e3ha9-beyond1-aor-backlight.yaml`, `Documentation/devicetree/bindings/leds/backlight/samsung,s6e3ha9-beyond2-aor-backlight.yaml`, `Documentation/devicetree/bindings/pci/samsung,exynos9820-pcie.yaml`, `Documentation/devicetree/bindings/power/samsung,exynos9820-g3d-pd.yaml`, `Documentation/devicetree/bindings/thermal/google,gs101-tmu-top.yaml`

#### `arch/arm64/boot/dts/exynos` (10: 7 added, 3 modified)

- **Modified / renamed from mainline:** `arch/arm64/boot/dts/exynos/Makefile`, `arch/arm64/boot/dts/exynos/exynos850.dtsi`, `arch/arm64/boot/dts/exynos/google/gs101.dtsi`
- **Added by repository:** `arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts`, `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`, `arch/arm64/boot/dts/exynos/exynos9820-common.dtsi`, `arch/arm64/boot/dts/exynos/exynos9820-pinctrl.dtsi`, `arch/arm64/boot/dts/exynos/exynos9820-tmu.dtsi`, `arch/arm64/boot/dts/exynos/exynos9820.dtsi`, `arch/arm64/boot/dts/exynos/google/gs101-tmu.dtsi`

#### `include/dt-bindings` (4: 4 added, 0 modified)

- **Added by repository:** `include/dt-bindings/clock/exynos9820.h`, `include/dt-bindings/clock/samsung,exynos9820-acpm.h`, `include/dt-bindings/interrupt-controller/exynos9820.h`, `include/dt-bindings/thermal/samsung,exynos9820-tmu-top.h`

### 3. Userspace tools (146: 140 A, 6 M)

`tools/s10-*` holds 136 newly added companion helpers/services; `tools/include`, `tools/testing`, and `tools/virtio` hold 10 upstream/mm-selftest/virtio tool updates from early mainline/hotfix commits.

#### `tools/include` (1: 0 added, 1 modified)

- **Modified / renamed from mainline:** `tools/include/linux/overflow.h`

#### `tools/s10-bt` (18: 18 added, 0 modified)

- **Added by repository (18 files):** directory `tools/s10-bt/` (`tools/s10-bt/.gitignore` .. `tools/s10-bt/test-s10-bt-setup.py`)

#### `tools/s10-camera` (22: 22 added, 0 modified)

- **Added by repository (22 files):** directory `tools/s10-camera/` (`tools/s10-camera/Makefile` .. `tools/s10-camera/s5k4ha-capture.c`)

#### `tools/s10-dram-probe` (4: 4 added, 0 modified)

- **Added by repository:** `tools/s10-dram-probe/.gitignore`, `tools/s10-dram-probe/Makefile`, `tools/s10-dram-probe/s10-dram-probe.c`, `tools/s10-dram-probe/s10-ect-probe.c`

#### `tools/s10-g3d` (3: 3 added, 0 modified)

- **Added by repository:** `tools/s10-g3d/s10-g3d-pd-measure.service`, `tools/s10-g3d/s10-g3d-pd-measure.sh`, `tools/s10-g3d/s10-g3d-render.c`

#### `tools/s10-gnss` (22: 22 added, 0 modified)

- **Added by repository (22 files):** directory `tools/s10-gnss/` (`tools/s10-gnss/.gitignore` .. `tools/s10-gnss/test-phase9-clients.py`)

#### `tools/s10-haptics` (6: 6 added, 0 modified)

- **Added by repository:** `tools/s10-haptics/.gitignore`, `tools/s10-haptics/10-beyond2lte-haptic.conf`, `tools/s10-haptics/README.md`, `tools/s10-haptics/s10-haptic-check.sh`, `tools/s10-haptics/s10-haptic-measure.py`, `tools/s10-haptics/samsung,beyond2lte.json`

#### `tools/s10-mfc` (3: 3 added, 0 modified)

- **Added by repository:** `tools/s10-mfc/.gitignore`, `tools/s10-mfc/Makefile`, `tools/s10-mfc/s10-mfc-test.c`

#### `tools/s10-modem` (31: 31 added, 0 modified)

- **Added by repository (31 files):** directory `tools/s10-modem/` (`tools/s10-modem/.gitignore` .. `tools/s10-modem/voice.py`)

#### `tools/s10-nfc` (8: 8 added, 0 modified)

- **Added by repository:** `tools/s10-nfc/.gitignore`, `tools/s10-nfc/Makefile`, `tools/s10-nfc/README.md`, `tools/s10-nfc/mb007-nfc.service`, `tools/s10-nfc/s10-nfc-clkout.c`, `tools/s10-nfc/s10-nfc-power.service`, `tools/s10-nfc/s10-nfc-trigger.py`, `tools/s10-nfc/test-nfc-trigger.py`

#### `tools/s10-phosh` (16: 16 added, 0 modified)

- **Added by repository (16 files):** directory `tools/s10-phosh/` (`tools/s10-phosh/.gitignore` .. `tools/s10-phosh/test-phosh-rotation.py`)

#### `tools/s10-smfc` (3: 3 added, 0 modified)

- **Added by repository:** `tools/s10-smfc/.gitignore`, `tools/s10-smfc/Makefile`, `tools/s10-smfc/s10-smfc-test.c`

#### `tools/testing` (3: 0 added, 3 modified)

- **Modified / renamed from mainline:** `tools/testing/selftests/mm/hmm-tests.c`, `tools/testing/selftests/mm/ksft_process_madv.sh`, `tools/testing/selftests/mm/pagemap_ioctl.c`

#### `tools/virtio` (6: 4 added, 2 modified)

- **Modified / renamed from mainline:** `tools/virtio/linux/device.h`, `tools/virtio/linux/dma-mapping.h`
- **Added by repository:** `tools/virtio/asm/percpu_types.h`, `tools/virtio/linux/completion.h`, `tools/virtio/linux/mod_devicetable.h`, `tools/virtio/linux/virtio_features.h`

### 4. Documentation, firmware & metadata (139: 134 A, 5 M)

#### `Documentation/beyond1lte` (29: 29 added, 0 modified)

- **Added by repository (29 files):** directory `Documentation/beyond1lte/` (`Documentation/beyond1lte/20-beyond1lte-bt-firmware.files` .. `Documentation/beyond1lte/wifi-stall.md`)

#### `Documentation/beyond2lte` (98: 98 added, 0 modified)

- **Added by repository (98 files):** directory `Documentation/beyond2lte/` (`Documentation/beyond2lte/STATUS.md` .. `Documentation/beyond2lte/wlan-20.md`)

#### `Documentation/misc-and-README` (3: 1 added, 2 modified)

- **Modified / renamed from mainline:** `Documentation/process/embargoed-hardware-issues.rst`, `Documentation/translations/sp_SP/process/embargoed-hardware-issues.rst`
- **Added by repository:** `README.md`

#### `firmware/samsung/s10` (6: 6 added, 0 modified)

- **Added by repository:** `firmware/samsung/s10/README`, `firmware/samsung/s10/s5k2l4.s5k`, `firmware/samsung/s10/s5k3j1.s5k`, `firmware/samsung/s10/s5k3m3.s5k`, `firmware/samsung/s10/s5k3p9.s5k`, `firmware/samsung/s10/s5k4ha.s5k`

#### `root-metadata-and-samples` (3: 0 added, 3 modified)

- **Modified / renamed from mainline:** `.mailmap`, `MAINTAINERS`, `samples/damon/mtier.c`

## Commit groups & explicit rebase dependency order (458 commits)

The 458 commits (410 non-merge + 48 merge commits, `1`..`458` in `git rev-list --topo-order --reverse`) form the following layered dependency DAG. During `#351` each commit is verified against `v7.3.8`; during `#352` retained/adapted commits are replayed strictly bottom-up in this order so each layer's headers, clocks, power domains, DT nodes, and core helpers exist before dependent drivers apply:

1. **Layer 0 — Upstream `mm-hotfixes-stable` (`cead34ac1ce1`..`0e35b9b6ec0f`, commits 1–22, plus backported `mm`/`ext4`/`buffer_head`/`jbd2` hotfixes in commits 168–184):**
   - Pulled into the pre-fork base tree (`v7.2-rc2` + Linus `mm-hotfixes-stable-2026-07-06` and Nov 2026 MM/FS fixes). No downstream Exynos code depends on keeping redundant patches if `v7.3.8` already includes them; candidate `drop` set for `#351`.
2. **Layer 1 — Shared Exynos/GS101 upstream foundation (`459d4ea701ec`..`62fdd500d8ca`, commits 23–75):**
   - Clock infrastructure (`clk-pll` `pll_1018x`/`pll_0817x`, `clk-exynos9820.c`, `clk-acpm.c` SoC data + Alexey Klimov commits 34), Exynos850/GS101/Exynos9820 PMU & CPU hotplug/idle (`exynos-pmu.c`, `exynos850-pmu.c`, `exynos9820-pmu.c` — Alexey Klimov commits 36–44 + chiffathefox 45), ACPM TMU (`acpm-tmu.c`, `gs101-tmu.dtsi`, `exynos9820-tmu.dtsi` — Tudor Ambarus commits 48–51 + chiffathefox 52/54), `pinctrl-exynos9820`, `phy-exynos9820-ufs.c` + `ufs-exynos.c`, `exynos-pm-domains.c`, and `max77705` rev2 MFD.
   - *Dependency*: Prerequisite for every Layer 2–7 driver and DT node; also contains upstream-submitted patches by Alexey Klimov and Tudor Ambarus to check against `v7.3.8` in `#351`.
3. **Layer 2 — Core S10 DTs, PCIe/Wi-Fi, GPU, touch, USB extcon, Bluetooth & Audio base (`c8f858fb65cb`..`4a5dc8ddc147`, commits 76–193 excluding Layer 0 backports):**
   - `exynos9820*.dts*` & `beyond2lte_defconfig`, `pcie-exynos9820.c` + `brcmfmac` BCM4375 (`#2`), Panfrost non-coherent GPU (`#12`), `s6sy761` touch power-cycle (`#13`), `extcon-max77705.c` (`#14`), BCM Bluetooth UART (`#23`), ramoops & `beyond2lte` audio (`s10-abox`, `cs47l93`/`madera` `#17`, `#40`, `#41`), `beyond1lte` initial Wi-Fi/GPU split (`#35`), UFS/OPP stability (`#45`), and `debug_snapshot`/`ect` reserved memory (`#49`).
   - *Dependency*: Depends on Layer 1 (`clk`, `pinctrl`, `pmu`, `pd-samsung`, `max77705` MFD).
4. **Layer 3 — Connectivity, power/PMIC, USB-PD/USBDP & boot infrastructure (commits 194–311 & 353–440 across connectivity/power):**
   - USB DWC3 OTG + `max77705-typec.c` PD + `phy-exynos5-usbdrd.c` Exynos9820 USBDP Gen2 PIPE3 (`#60`, `#204`..), Shannon modem `s5000ap` DT + `tools/s10-modem` (`#61`, `#81`..`#83`, `#294`, `#341`), `s3fwrn5` NFC + `clk-exynos-clkout.c` (`#70`..), `ssp_bcm477x_*` GNSS/SSP sensorhub IIO & `/dev/bbd_*` (`#87`..`#94`, `#201`, `#202`, `#346`), `s6e3ha9_beyond2_bl` & `s2dos05`, `s2mps20` slave PMIC (`mfd/regulator/hwmon`), `s2mps19-clk`, `exynos_adc` CMGP ADC v3, `s3c2410_wdt` early watchdog + C2 reboot barrier, `arm64/mm/init.c` 12 GiB DRAM SRAM restore, `max17042`/`max77705_charger`/`s10-mfc-charger`, `max30102` (MAX86915), `sx9330`, `pl330` DMA, ChipID & TRNG, `pinctrl-samsung` hardening.
   - *Dependency*: Depends on Layers 1–2 (`max77705` MFD, `clk-exynos9820`, `exynos-pm-domains`, `exynos9820-common.dtsi`).
5. **Layer 4 — GPU power domain & Display DECON takeover (`exynos9820-g3d` commits 312–339; `exynos9820-decon` + `fbcon` commits 347, 415, 444–447):**
   - `exynos9820-g3d.c` PM domain sequence fixes (`#11`), `exynos9820-decon.c` simpledrm-to-DECON0 takeover (`GAMMA_LUT`, `FRAME_DONE`, shadow serialization `#336`–`#338`), and `fbcon.c` metadata-only `KD_FONT_OP_GET` fix.
   - *Dependency*: `exynos9820-g3d` depends on Layer 1 `exynos-pm-domains`/`exynos-pmu` and Layer 2 `panfrost`; `exynos9820-decon` depends on Layer 2 `simpledrm`/DT/backlight.
6. **Layer 5 — Camera ISP, Media MFCv13 & SMFC JPEG (commits 158, 197, 213–214, 288–289, 303, 307–308, 344–345, 350–352, 372, 378–380, 398–400, 418, 427–428, 441–442, 451, 453, 457–458):**
   - `exynos9820-camera/*` (`exynos9820-csis`, `s5k-cis`, `s5k2l4`/`s5k3j1`/`s5k3p9`/`s5k3m3`/`s5k4ha`, `ak7374`, `s10-ois-mcu`, `s10-s2mpb02` strobe, `s10-s2mpb03`, `s10-cam-eeprom`, `s10-isppre-*`), `s5p-mfc` MFCv13 IOVA/timestamps/LAST-buffer (`#348`, `#349`), and `exynos-smfc` (`#344`).
   - *Dependency*: Depends on Layer 1–3 clocks, dynamic PM domains (`pd_isppre`, `pd_mfc`, `pd_g2d`), `exynos-iommu` init order, 12 GiB DRAM & 192 MiB CMA config.
7. **Layer 6 — Thermal TMU, MIF DEVFREQ & Defconfig/Security tuning (`acpm-tmu`, `exynos9820-mif.c` commits 432–438, `CPU cache hierarchy`, `beyond2lte_defconfig` crypto/Landlock/ftrace/overlayfs):**
   - *Dependency*: `exynos9820-mif` depends on Layer 2 `panfrost`/cpufreq and Layer 3 `ect` reserved-memory.
8. **Layer 7 — `beyond1lte` board isolation (commits 172–173, 194–200, 209–210, 238, 252–254, 296, 303, 341, 354–370, 382, 388):**
   - `exynos9820-beyond1lte.dts`, `s6e3ha9_beyond1_bl.c`, and `Documentation/beyond1lte/*`. Kept isolated from shared Exynos9820 changes for `#354` verification.
9. **Layer 8 — Userspace companion tools (`tools/s10-*`, interleaved across Layers 2–6 and standalone commits 414, 423, 430, 448–450, 454, 456):**
   - Purely under `tools/s10-*`; can be replayed cleanly with minimal merge conflicts once kernel UAPI headers/drivers settle.
10. **Layer 9 — Documentation & bring-up evidence (`Documentation/beyond2lte/*`, `Documentation/beyond1lte/*`, `README.md`):**
    - Replay cleanly after code/DT layers; preserve measurement history without rewriting historical results.

## Upstream v7.3.8 classification (#351)

Measured against official Linux `v7.3.8` (`5c986616994475d0e5f56f22dfddd2fadcd2c07b`) and `v7.2-rc2` (`8cdeaa50eae8dad34885515f62559ee83e7e8dda`) using `git ls-tree`, `git diff-tree`, `git merge-file` 3-way merges, and direct inspection of `v7.3.8` source blobs.

### File-level comparison (`524` changed files in `v7.2-rc2..origin/main` incl. PR #356)

| Category | Count | Meaning for `v7.3.8` rebase |
|---|---:|---|
| Byte-identical in `v7.3.8` (`origin/main == v7.3.8`) | 12 | Already landed verbatim upstream (`Documentation/process/embargoed-hardware-issues.rst`, `Documentation/translations/sp_SP/process/embargoed-hardware-issues.rst`, `fs/ext4/balloc.c`, `mm/shrinker_debug.c`, `tools/include/linux/overflow.h`, `tools/testing/selftests/mm/ksft_process_madv.sh`, 6 `tools/virtio/*` headers) -> **drop** |
| Added downstream only (not in `v7.3.8`) | 350 | New `exynos9820` / `beyond2lte` / `beyond1lte` drivers, DTs, bindings, `tools/s10-*`, firmware, docs -> **retain** (note `exynos9820.dtsi` adapts `ap2apm_mailbox` compatible to `samsung,exynos850-mbox`) |
| Modified downstream only (`v7.2-rc2 == v7.3.8`) | 89 | Untouched upstream in `v7.3.8` -> **retain** |
| Modified both downstream & `v7.3.8`: `DROP_EQ_UPSTREAM` | 14 | 3-way `git merge-file` onto `v7.3.8` yields byte-identical `v7.3.8` (`.mailmap`, `include/linux/fs.h`, `include/linux/page_ext.h`, `mm/compaction.c`, `mm/damon/ops-common.c`, `mm/damon/sysfs-schemes.c`, `mm/filemap.c`, `mm/madvise.c`, `mm/mincore.c`, `mm/shrinker.c`, `samples/damon/mtier.c`, `tools/testing/selftests/mm/hmm-tests.c`, `tools/testing/selftests/mm/pagemap_ioctl.c`, plus `fs/buffer.c` UAF fix hunk) -> **drop** |
| Modified both: `CLEAN_MERGE` | 47 | Merges cleanly onto `v7.3.8`; `MAINTAINERS` (`cead34ac`, `1cb6cf6f`, `45a9591e`) & `fs/buffer.c` (`55dcebdc`) dropped as already upstream, `drivers/mailbox/exynos-mailbox.c` dropped (superseded by upstream `samsung,exynos850-mbox`), remaining 43 files retained |
| Modified both: `CONFLICT` | 12 | 3 files already upstream (`fs/proc/page.c` -> `folio_test_ksm()`, `include/linux/damon.h` -> `damon_nr_samples_per_aggr()` + doc, `mm/slub.c` -> `__slab_try_return_freelist()` + `free_to_pcs_bulk()` -> **drop**); 9 files require manual adaptation (`drivers/clk/clk-s2mps11.c`, `drivers/clk/samsung/clk-acpm.c`, `drivers/gpu/drm/panfrost/panfrost_mmu.c`, `drivers/iio/health/max30102.c`, `drivers/input/touchscreen/s6sy761.c`, `drivers/mailbox/exynos-mailbox.c` dropped in favor of DT, `drivers/nfc/s3fwrn5/i2c.c`, `drivers/phy/samsung/phy-exynos5-usbdrd.c`, `drivers/soc/samsung/exynos-pmu.c`) -> **adapt** |
| **Total** | **524** | `520` baseline (`#349`) + `4` from PR `#356` (`AGENTS.md`, `Documentation/beyond2lte/kernel-7.3-rebase.md`, `README.md`, `tools/rebase-to.sh`) |

### Commit classification summary (`461` commits in topological order)

- **Drop (`30` commits)**:
  - Layer 0 `mm-hotfixes-stable-2026-07-06-17-49` (`22` commits: `#1`–`#22`, all fixes present in `v7.3.8`).
  - Layer 1 upstream `exynos-pmu` fixes (`2` commits: `#37` `17afc10617f9` `__free(device_node)`, `#38` `21d9ef88a42b` `destroy_cpuhp_and_cpuidle()`).
  - Post-fork `mm/slub.c`, `fs/ext4/balloc.c`, and `fs/buffer.c` backports (`6` commits: `#174`–`#179`).
- **Adapt (`23` commits)**:
  - `drivers/firmware/samsung/exynos-acpm.c` / drop `exynos-mailbox.c` hack (`#28`), `exynos9820.dtsi` `ap2apm_mailbox` compatible (`#76`), `clk-acpm.c` (`#34`, `#35`, `#46`, `#47`), `exynos-pmu.c` & `cpuidle-psci.c` (`#36`, `#41`, `#42`, `#45`, `#360`, `#375`), `phy-exynos5-usbdrd.c` (`#26`, `#361`, `#365`, `#371`, `#422`), `panfrost_mmu.c` (`#96`), `s3fwrn5/i2c.c` (`#215`, `#216`), `s6sy761.c` (`#342`), `max30102.c` (`#389`), `clk-s2mps11.c` (`#397`).
- **Retain (`408` commits)**:
  - `405` downstream baseline commits (`#23`–`#458` not in `drop`/`adapt`) + `3` PR `#356` rebase-prep commits (`#459`–`#461`).

### Complete commit classification (`1`–`461`)

| # | Commit | Layer | Decision | Subject | Upstream v7.3.8 Evidence |
|---:|---|---|---|---|---|
| 1 | `cead34ac1ce1` | L0 (mm-hotfixes) | **drop** | MAINTAINERS: update ndesaulniers | Upstream v7.3.8: .mailmap & embargoed-hardware-issues.rst byte-identical; MAINTAINERS has ndesaulniers@google.com. |
| 2 | `4b0363cb1f3e` | L0 (mm-hotfixes) | **drop** | selftests/mm: fix ksft_process_madv.sh test category | Upstream v7.3.8: tools/testing/selftests/mm/ksft_process_madv.sh byte-identical. |
| 3 | `65476d31d805` | L0 (mm-hotfixes) | **drop** | mm: shrinker: fix shrinker_info teardown race with expansion | Upstream v7.3.8: mm/shrinker.c contains shrinker_info teardown fix (3-way merge == v7.3.8). |
| 4 | `e30453c61e18` | L0 (mm-hotfixes) | **drop** | mm: shrinker: fix NULL pointer dereference in debugfs | Upstream v7.3.8: mm/shrinker_debug.c byte-identical. |
| 5 | `d58fdbe37a82` | L0 (mm-hotfixes) | **drop** | mm/damon/sysfs-schemes: fix dir put orders in access_pattern_add_dirs() | Upstream v7.3.8: mm/damon/sysfs-schemes.c contains access_pattern_add_dirs() fix (3-way merge == v7.3.8). |
| 6 | `05ea83ee88ca` | L0 (mm-hotfixes) | **drop** | mm/damon/sysfs-schemes: put stats for scheme_add_dirs() internal error | Upstream v7.3.8: mm/damon/sysfs-schemes.c contains scheme_add_dirs() fix (3-way merge == v7.3.8). |
| 7 | `7da7d599b8a8` | L0 (mm-hotfixes) | **drop** | mm/compaction: handle free_pages_prepare() properly in compaction_free() | Upstream v7.3.8: mm/compaction.c contains compaction_free() fix (3-way merge == v7.3.8). |
| 8 | `1cb6cf6f2b38` | L0 (mm-hotfixes) | **drop** | MAINTAINERS: add Lance as an rmap reviewer | Upstream v7.3.8: MAINTAINERS already lists Lance Yang as rmap reviewer. |
| 9 | `35d4a3cf70a8` | L0 (mm-hotfixes) | **drop** | mm/damon/ops-common: handle extreme intervals in damon_hot_score() | Upstream v7.3.8: mm/damon/ops-common.c merges identically; include/linux/damon.h damon_nr_samples_per_aggr() has zero-div guards. |
| 10 | `ffd017237cfe` | L0 (mm-hotfixes) | **drop** | mm: page_ext: add count limit to page_ext_iter_next to prevent invalid PFN access | Upstream v7.3.8: include/linux/page_ext.h contains page_ext_iter_next count limit (3-way merge == v7.3.8). |
| 11 | `81401cebfc15` | L0 (mm-hotfixes) | **drop** | fs/proc: fix KPF_KSM reported for all anonymous pages | Upstream v7.3.8: fs/proc/page.c replaces KPF_KSM mapping bit check with folio_test_ksm(folio). |
| 12 | `dccf636bf1e6` | L0 (mm-hotfixes) | **drop** | selftests/mm: pagemap_ioctl: use the correct page size for transact_test() | Upstream v7.3.8: tools/testing/selftests/mm/pagemap_ioctl.c contains fix (3-way merge == v7.3.8). |
| 13 | `fd5295afae91` | L0 (mm-hotfixes) | **drop** | selftests/mm: hmm-tests: include linux/mman.h to access MADV_COLLAPSE | Upstream v7.3.8: tools/testing/selftests/mm/hmm-tests.c contains linux/mman.h include (3-way merge == v7.3.8). |
| 14 | `b9faea04ac04` | L0 (mm-hotfixes) | **drop** | mailmap: add entries for Radu Rendec | Upstream v7.3.8: .mailmap contains Radu Rendec entries (3-way merge == v7.3.8). |
| 15 | `48a926cb6788` | L0 (mm-hotfixes) | **drop** | mm/damon: add a kernel-doc comment for damon_ctx->probes | Upstream v7.3.8: include/linux/damon.h restructured damon_ctx kernel-doc. |
| 16 | `968a672b9938` | L0 (mm-hotfixes) | **drop** | mm/damon: add a kernel-doc comment for damon_ctx->rnd_state | Upstream v7.3.8: include/linux/damon.h includes inline @rnd_state doc on damon_ctx. |
| 17 | `45a9591ec5c2` | L0 (mm-hotfixes) | **drop** | mm: a second pagecache maintainer | Upstream v7.3.8: MAINTAINERS already lists Jan Kara as pagecache maintainer. |
| 18 | `7746d72c6405` | L0 (mm-hotfixes) | **drop** | samples/damon/mtier: fail early if address range parameters are invalid | Upstream v7.3.8: samples/damon/mtier.c contains param validation (3-way merge == v7.3.8). |
| 19 | `e187bc02f8fa` | L0 (mm-hotfixes) | **drop** | mm: do file ownership checks with the proper mount idmap | Upstream v7.3.8: include/linux/fs.h and mm/{filemap,madvise,mincore}.c contain file_owner_or_capable() (3-way merge == v7.3.8). |
| 20 | `74a21a2db6ae` | L0 (mm-hotfixes) | **drop** | tools/virtio: add missing compat definitions for vhost_net_test | Upstream v7.3.8: all 6 tools/virtio/* headers are byte-identical. |
| 21 | `039892c35f9d` | L0 (mm-hotfixes) | **drop** | tools/include: include stdint.h for SIZE_MAX in overflow.h | Upstream v7.3.8: tools/include/linux/overflow.h byte-identical. |
| 22 | `0e35b9b6ec0f` | L0 (mm-hotfixes) | **drop** | Merge tag 'mm-hotfixes-stable-2026-07-06-17-49' of git://git.kernel.org/pub/scm/linux/kernel/git/akpm/mm | Upstream v7.3.8: merge commit for mm-hotfixes-stable-2026-07-06-17-49 (all 21 commits upstream). |
| 23 | `459d4ea701ec` | L1 (Exynos base) | **retain** | clk: samsung-exynos: add pll_1018x and pll_0817x | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 24 | `4cebd6914f20` | L1 (Exynos base) | **retain** | clk: add exynos9820 clock driver | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 25 | `4a92863f3073` | L1 (Exynos base) | **retain** | ufs: exynos: exynos9820 phy and ufs driver | Not in v7.3.8 (6 file(s): downstream driver/DT/tools/docs). |
| 26 | `53040cbb820b` | L1 (Exynos base) | **adapt** | dirty: usb: phy: mess around with tunes | Reconcile exynos990_tunes_utmi_postinit in phy-exynos5-usbdrd.c with v7.3.8 HSPPARACON_TXRES addition. |
| 27 | `09c0afb696aa` | L1 (Exynos base) | **retain** | pinctrl: exynos9820 support | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 28 | `2262cf248a29` | L1 (Exynos base) | **adapt** | dirty: acpm: wip | Retain exynos-acpm.c (ACPM_EXYNOS9820_INITDATA_BASE); drop exynos-mailbox.c hack (v7.3.8 adds samsung,exynos850-mbox). |
| 29 | `eed2af664f1c` | L1 (Exynos base) | **retain** | mfd: sec-acpm: make regmap_cfg_meter optional | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 30 | `132784eab25c` | L1 (Exynos base) | **retain** | mfd: sec: s2mps19 PMIC support | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 31 | `e34a6c9936c2` | L1 (Exynos base) | **retain** | clk: samsung: exynos9820: add PERIS block | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 32 | `12bae45d6429` | L1 (Exynos base) | **retain** | clk: samsung: exynos9820: early init PERIS and TOP blocks | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 33 | `0aeca03f7acd` | L1 (Exynos base) | **retain** | dirty: touchscreen: fix event count mask and log info/err events from IC | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 34 | `b916928d483b` | L1 (Exynos base) | **adapt** | clk: samsung: acpm: introduce driver data for SoC-specific clocks | Adapt clk-acpm.c driver data over v7.3.8 clk_determine_rate_noop and designated .name in acpm_clk_id[]. |
| 35 | `b0305692b047` | L1 (Exynos base) | **adapt** | clk: samsung: add exynos9820 ACPM clock driver | Adapt exynos9820-acpm-clk entry in clk-acpm.c to v7.3.8 clk_determine_rate_noop / acpm_clk_id[]. |
| 36 | `bfab8153f87c` | L1 (Exynos base) | **adapt** | soc: samsung: exynos-pmu: use target cpu ID in hotplug callbacks | Reconcile target cpu ID in exynos-pmu.c hotplug callbacks with v7.3.8 setup_cpuhp_and_cpuidle() refactor. |
| 37 | `17afc10617f9` | L1 (Exynos base) | **drop** | soc: samsung: exynos-pmu: fix use-after-free of interrupt generator node | Upstream v7.3.8: drivers/soc/samsung/exynos-pmu.c uses __free(device_node) on intr_gen_node. |
| 38 | `21d9ef88a42b` | L1 (Exynos base) | **drop** | soc: samsung: exynos-pmu: fix error paths in cpuhotplug/idle states setup | Upstream v7.3.8: drivers/soc/samsung/exynos-pmu.c has cpuhp_prepare_state/cpuhp_online_state tracking and destroy_cpuhp_and_cpuidle(). |
| 39 | `475e554db198` | L1 (Exynos base) | **retain** | dt-bindings: soc: move,rename google,gs101-pmu-intr-gen and add exynos850 | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 40 | `52ac0d661b80` | L1 (Exynos base) | **retain** | dt-bindings: soc: samsung: exynos-pmu: Require pmu-intr-gen-syscon for Exynos850 | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 41 | `38197d0c2b07` | L1 (Exynos base) | **adapt** | soc: samsung: exynos-pmu: generalise gs101-specific cpu{idle,hotplug} for Exynos SoCs | Adapt generalised exynos-pmu.c cpu{idle,hotplug} callbacks onto v7.3.8 __free(device_node) and destroy_cpuhp_and_cpuidle(). |
| 42 | `547461c22795` | L1 (Exynos base) | **adapt** | soc: samsung: exynos-pmu: add Exynos850 CPU hotplug support | Adapt exynos850-pmu wiring in exynos-pmu.c onto v7.3.8 probe/cleanup paths. |
| 43 | `97e37db4547d` | L1 (Exynos base) | **retain** | MAINTAINERS: add Exynos850 PMU entry | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 44 | `e941d59283a4` | L1 (Exynos base) | **retain** | arm64: dts: exynos850: add PMU interrupt generation node | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 45 | `dfa4dd1cafee` | L1 (Exynos base) | **adapt** | dirty: pmu: exynos9820 support | Adapt exynos9820-pmu wiring in exynos-pmu.c onto v7.3.8 setup_cpuhp_and_cpuidle(). |
| 46 | `8e3359f850fc` | L1 (Exynos base) | **adapt** | clk: samsung: acpm: add clk_ops to driver data | Adapt per-SoC clk_ops in clk-acpm.c over v7.3.8 acpm_clk_ops. |
| 47 | `a99ebaaab01f` | L1 (Exynos base) | **adapt** | clk: samsung: acpm: exynos9820 support | Adapt exynos9820_clk_ops in clk-acpm.c (use clk_determine_rate_noop). |
| 48 | `f833ade3a5b6` | L1 (Exynos base) | **retain** | dt-bindings: thermal: Add Google GS101 TMU | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 49 | `f95b614d855a` | L1 (Exynos base) | **retain** | thermal: samsung: Add Exynos ACPM TMU driver GS101 | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 50 | `ec130684fb53` | L1 (Exynos base) | **retain** | MAINTAINERS: Add entry for Samsung Exynos ACPM thermal driver | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 51 | `6579e621a812` | L1 (Exynos base) | **retain** | arm64: dts: exynos: gs101: Add thermal management unit | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 52 | `9a65e077abf5` | L1 (Exynos base) | **retain** | thermal: samsung: tmu support for exynos9820 | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 53 | `a4eb8034f524` | L1 (Exynos base) | **retain** | clk: exynos9820: cleanup PERIS block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 54 | `011b63e82360` | L1 (Exynos base) | **retain** | thermal: samsung: support multiple clocks | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 55 | `bfdf59a19a15` | L1 (Exynos base) | **retain** | clk: exynos9820: cleanup PERIS block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 56 | `2b215e0290da` | L1 (Exynos base) | **retain** | clk: exynos9820: refine TOP block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 57 | `7afc0eee8754` | L1 (Exynos base) | **retain** | clk: exynos9820: refine FSYS1 block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 58 | `c38133160a61` | L1 (Exynos base) | **retain** | clk: exynos9820: refine FSYS0A block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 59 | `b98216f8e4a5` | L1 (Exynos base) | **retain** | clk: exynos9820: refine PERIC0 block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 60 | `c78477469a21` | L1 (Exynos base) | **retain** | clk: exynos9820: mark chipid clocks as CLK_IGNORE_UNUSED | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 61 | `8e5009e9660d` | L1 (Exynos base) | **retain** | clk: esynos9820: use automatic clock gating | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 62 | `1c351049b2d7` | L1 (Exynos base) | **retain** | clk: exynos9820: add comments to the PERIS block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 63 | `937cfdebb348` | L1 (Exynos base) | **retain** | clk: exynos9820: refine APM block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 64 | `437e380afe19` | L1 (Exynos base) | **retain** | clk: exynos9820: add BUSC block | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 65 | `390407966c9b` | L1 (Exynos base) | **retain** | clk: exynos9820: add an empty CORE block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 66 | `703845557a17` | L1 (Exynos base) | **retain** | clk: exynos9820: add an empty MIF block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 67 | `de309076a5e1` | L1 (Exynos base) | **retain** | clk: exynos9820: add an empty CPUCL0 block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 68 | `8d10fa2bac0d` | L1 (Exynos base) | **retain** | clk: exynos9820: add an empty CPUCL2 block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 69 | `b380fa655e9c` | L1 (Exynos base) | **retain** | clk: exynos9820: add an empty PERIC1 block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 70 | `83bbb28cb9cb` | L1 (Exynos base) | **retain** | clk: exynos9820: add an empty FSYS0 block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 71 | `cf662a05d9bc` | L1 (Exynos base) | **retain** | clk: exynos9820: add an empty G3D block | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 72 | `7ce0a1600e04` | L1 (Exynos base) | **retain** | clk: exynos9820: implement DPU block | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 73 | `69f7c7a7947a` | L1 (Exynos base) | **retain** | clk: exynos9820: implement CMGP block | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 74 | `84565683f09d` | L1 (Exynos base) | **retain** | soc: samsung: add support for Exynos 9820 power domains | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 75 | `62fdd500d8ca` | L1 (Exynos base) | **retain** | mfd: samsung: mark max77705 revision 2 as supported | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 76 | `c8f858fb65cb` | L7 (beyond1lte) | **adapt** | exynos9820: add beyond1lte/beyond2lte device trees from U-Boot dec4927 | Adapt ap2apm_mailbox compatible in exynos9820.dtsi from google,gs101-mbox to samsung,exynos850-mbox for v7.3.8 exynos-mailbox.c. |
| 77 | `839d24f7e0f2` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | dt-bindings: pci: add Samsung Exynos 9820 PCIe host controller binding | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 78 | `970eca612204` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: dts: exynos: describe Exynos9820 PCIe Wi-Fi root complex | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 79 | `d29da59e9f1e` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: dts: exynos: enable PCIe Wi-Fi on beyond2lte | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 80 | `c7e3cc3b3013` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | PCI: dwc: exynos9820: support Wi-Fi Gen2 root complex | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 81 | `f798eca91580` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | brcmfmac: pcie: support BCM4375 as used on Exynos9820 Galaxy S10 phones | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 82 | `cf8ce7d89624` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: defconfig: enable Exynos9820 PCIe and brcmfmac PCIe support | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 83 | `d5e3297a0ecb` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: dts: exynos: configure USB2 peripheral mode on beyond2lte | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 84 | `160cc32e597f` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: defconfig: enable CONFIG_NLS_ASCII | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 85 | `ed6cfc6fc626` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #2 from omnipha/issue-1-bcm4375-pcie | Merge commit (10 files); replay/preserve downstream topic. |
| 86 | `2211174de5d8` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: add Exynos 9820 project hub README | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 87 | `2bac21e2642b` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: rename README to README.md for GitHub rendering | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 88 | `2953a4a48223` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: make README explicit about untested parts and merge scope | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 89 | `8515edc90d65` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: remove duplicate upstream README copy | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 90 | `7f96e86120ce` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: update links after rename to linux-samsung-s10-exynos9820 | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 91 | `9267a2137168` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: fix last old repo name in build snippet | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 92 | `b97f9de6ab93` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: add beyond2lte defconfig with built-in display and touch | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 93 | `fe69e20d27af` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #7 from omnipha/issue-6-unified-kernel | Merge commit (2 files); replay/preserve downstream topic. |
| 94 | `034058ac68e8` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: record measured unified-kernel boot results and touch caveat | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 95 | `2c3b65a4c07d` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: enable Mali-G76 (panfrost) on Exynos 9820 beyond2lte | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 96 | `f31200d85813` | L2 (Core/DT/Audio/GPU/WLAN) | **adapt** | drm/panfrost: support the non-coherent Exynos 9820 Mali-G76 | Adapt panfrost_mmu_init() in panfrost_mmu.c around v7.3.8 panfrost_mmu_enable_interrupts() and panfrost_device.c lock init move. |
| 97 | `84ebdadef008` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: record measured Mali-G76 panfrost result on beyond2lte | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 98 | `bfc005d6cf41` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #12 from omnipha/issue-8-mali-g76 | Merge commit (11 files); replay/preserve downstream topic. |
| 99 | `bddb73611a09` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Input: s6sy761 - power-cycle supplies before probe | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 100 | `99d80f2911ba` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: record measured s6sy761 warm-boot touch result | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 101 | `808bdc041d16` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #13 from omnipha/issue-10-s6sy761-warmboot | Merge commit (0 files); replay/preserve downstream topic. |
| 102 | `bd38316687d6` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | extcon: max77705 - route USB data lines and report cable state | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 103 | `6742f729fed2` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: record measured MAX77705 USB routing result | Downstream commit (no upstream v7.3.8 equivalent). |
| 104 | `a260b60c67d9` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #14 from omnipha/issue-11-max77705-extcon | Merge commit (0 files); replay/preserve downstream topic. |
| 105 | `0ccbf320939f` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: credit butztill/s10-linux | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 106 | `0d5351809939` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: exynos9820: enable beyond2lte Bluetooth UART | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 107 | `689641443477` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #23 from omnipha/issue-15-bcm4375-bluetooth | Merge commit (7 files); replay/preserve downstream topic. |
| 108 | `b74704a41343` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: publish beyond2lte hardware bring-up evidence | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 109 | `217baed51aa6` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: beyond2lte NFC pins from board revision 26 | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 110 | `61958ff60b42` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: record CS47L92/CS47L93 codec-name mismatch | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 111 | `c4a9bb6bbced` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: record S10+ pin states and stock probe IDs | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 112 | `995585039b8a` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: correct S10+ codec name and amplifier silicon ID | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 113 | `b9de895b3eea` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: remove contradictory S10+ codec and GPS-power notes | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 114 | `192956c5b0ff` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: record dtbo_idx 9 for S10+ | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 115 | `e3d6faaf70af` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: record S10+ rear-camera supplies and power order | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 116 | `ae9c92da964d` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: dts: exynos9820: reserve beyond2lte crash log | Downstream commit (no upstream v7.3.8 equivalent). |
| 117 | `420c1c0bd6b4` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: beyond2lte USB host scripts, console font, initramfs xz note | Downstream commit (no upstream v7.3.8 equivalent). |
| 118 | `94205af9b975` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #24 from omnipha/beyond2lte-ramoops-usb | Merge commit (14 files); replay/preserve downstream topic. |
| 119 | `34aa060bbcfb` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: credit butztill/s10-linux as reference for Bluetooth, camera and peripherals | Downstream commit (no upstream v7.3.8 equivalent). |
| 120 | `dd15fa821a7c` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: thank and credit the s10-linux project | Downstream commit (no upstream v7.3.8 equivalent). |
| 121 | `1fe2347589a9` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #20 from omnipha/docs-credit-s10-linux | Merge commit (0 files); replay/preserve downstream topic. |
| 122 | `2860f98cfa4e` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: move measured S10+ status out of the README | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 123 | `643600bc78e3` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | README: short landing page for the Exynos 9820 series | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 124 | `201e3e052caa` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | README: correct non-Exynos and Note10 notes | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 125 | `468257e12140` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: fix links after moving the status page | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 126 | `1beb86a9e4db` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: record battery, vibration, thermal and Wi-Fi regulatory measurements | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 127 | `00edb376e8de` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | clk: exynos9820: add the USI17 I2C clock path | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 128 | `510b0055411b` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: dts: exynos9820: describe beyond2lte audio | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 129 | `178ad83882a5` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | ASoC: samsung: port the S10 ABOX session, speaker and microphone cards | Not in v7.3.8 (6 file(s): downstream driver/DT/tools/docs). |
| 130 | `9743d7eca992` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: beyond2lte audio mixer route service and self-test | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 131 | `4f10dc67e080` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | ASoC: samsung: export readiness in S10_ABOX namespace and fix inmode length | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 132 | `a2de025639ea` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: configs: enable beyond2lte ABOX audio | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 133 | `6882ccf13539` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | beyond2lte: fix negative mixer gain option parsing | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 134 | `a515b8b38b3d` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | beyond2lte: zero the shared amplifier ASP TX sources before playback | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 135 | `01e57d5a0cb3` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: dts: exynos9820: pin beyond2lte I2C bus numbers | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 136 | `c642178b174c` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: skip the userspace MUIC route when the kernel driver is bound | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 137 | `19c8f391bc00` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: gate the userspace MUIC route on a bound kernel driver | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 138 | `6b6c0ffec541` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: keep ALSA error text in the audio self-test | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 139 | `848bae898d82` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Revert "Documentation: keep ALSA error text in the audio self-test" | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 140 | `fcc2a52380e8` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: record measured beyond2lte audio results and open limits | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 141 | `4d5c3749d0de` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: correct beyond2lte audio evidence wording | Downstream commit (no upstream v7.3.8 equivalent). |
| 142 | `72c5a04d33f8` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | ASoC: samsung: serialize beyond2lte ABOX QCH updates | Downstream commit (no upstream v7.3.8 equivalent). |
| 143 | `a4a43b7073f4` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: state that the QCH change is rebuilt but not booted | Downstream commit (no upstream v7.3.8 equivalent). |
| 144 | `11a31b864e2a` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: make the beyond2lte audio self-test silent by default | Downstream commit (no upstream v7.3.8 equivalent). |
| 145 | `79089006f375` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: record the untested beyond2lte normal-entry rollback | Downstream commit (no upstream v7.3.8 equivalent). |
| 146 | `b7ae5084a626` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: record the booted beyond2lte QCH audio kernel | Downstream commit (no upstream v7.3.8 equivalent). |
| 147 | `2a1789d299a2` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: note the off-device rollback manifest names | Downstream commit (no upstream v7.3.8 equivalent). |
| 148 | `7f58fe95d838` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | ASoC: samsung: drop the beyond2lte microphone codec register attribute | Downstream commit (no upstream v7.3.8 equivalent). |
| 149 | `ea5374abd36b` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: record the beyond2lte audio stress results | Downstream commit (no upstream v7.3.8 equivalent). |
| 150 | `46676cd761f2` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: clarify beyond2lte audio stress coverage | Downstream commit (no upstream v7.3.8 equivalent). |
| 151 | `4669650c7fab` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Audio on beyond2lte: CS47L93 codec and speaker path (#17) | Merge commit (23 files); replay/preserve downstream topic. |
| 152 | `cc9fd8fdffff` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | beyond2lte: map the Phosh volume slider to the CS35L41 digital gain | Downstream commit (no upstream v7.3.8 equivalent). |
| 153 | `7cb1aef33cdf` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | beyond2lte: give both CS35L41 amplifiers the same Phosh volume | Downstream commit (no upstream v7.3.8 equivalent). |
| 154 | `6f43512041fa` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #40 from omnipha/audio-phosh-volume | Merge commit (8 files); replay/preserve downstream topic. |
| 155 | `eaabb2284fae` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | beyond2lte: record that Phosh volume keys move both amplifiers | Downstream commit (no upstream v7.3.8 equivalent). |
| 156 | `04476e768f5d` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | beyond2lte: state that volume persistence after reboot is unmeasured | Downstream commit (no upstream v7.3.8 equivalent). |
| 157 | `7f0a5e541733` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #41 from omnipha/audio-volume-keys | Merge commit (1 files); replay/preserve downstream topic. |
| 158 | `20f49477da7a` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | beyond2lte: publish GPL-licensed S5K2L4 camera tables | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 159 | `f0cb33648023` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: point historical issue links at the preserved fork | Downstream commit (no upstream v7.3.8 equivalent). |
| 160 | `959dc96ad76f` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #1 from omnipha/fix/legacy-issue-links | Merge commit (3 files); replay/preserve downstream topic. |
| 161 | `4c4f022207ec` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: rewrite the S10 README around measured status | Downstream commit (no upstream v7.3.8 equivalent). |
| 162 | `16cc2899437d` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #24 from omnipha/docs/readme-current | Merge commit (1 files); replay/preserve downstream topic. |
| 163 | `4debea4f7a67` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: point active S10 issue links at the current repository | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 164 | `19280e9e9131` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: document S10 kernel builds and releases | Downstream commit (no upstream v7.3.8 equivalent). |
| 165 | `17b6bd505428` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #26 from omnipha/docs/s10-releases | Merge commit (2 files); replay/preserve downstream topic. |
| 166 | `fe24ff379e5e` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | docs: derive the staged S10 kernel release | Downstream commit (no upstream v7.3.8 equivalent). |
| 167 | `1d059707940e` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #27 from omnipha/docs/s10-release-fixes | Merge commit (1 files); replay/preserve downstream topic. |
| 168 | `351f3b3ad279` | L0b (MM/FS fixes) | **retain** | ext4: mballoc: don't BUG() on an inconsistent normalized request | Downstream commit (no upstream v7.3.8 equivalent). |
| 169 | `03be1c9768d0` | L0b (MM/FS fixes) | **retain** | Merge pull request #31 from omnipha/issue-25-ext4-writeback | Merge commit (1 files); replay/preserve downstream topic. |
| 170 | `a2582f115277` | L0b (MM/FS fixes) | **retain** | ext4: mballoc: fix format type of blocks_per_group in the fallback log | Downstream commit (no upstream v7.3.8 equivalent). |
| 171 | `c47ac9d5b6a9` | L0b (MM/FS fixes) | **retain** | Merge pull request #32 from omnipha/issue-25-ext4-writeback | Merge commit (1 files); replay/preserve downstream topic. |
| 172 | `b2b7a525bf1f` | L0b (MM/FS fixes) | **retain** | arm64: dts: exynos: enable PCIe Wi-Fi and GPU on beyond1lte | Downstream commit (no upstream v7.3.8 equivalent). |
| 173 | `4bd80f5eb938` | L0b (MM/FS fixes) | **retain** | Merge pull request #35 from omnipha/beyond1lte-wlan | Merge commit (1 files); replay/preserve downstream topic. |
| 174 | `cd3fa1c1862e` | L0b (MM/FS fixes) | **drop** | mm/slab: take n->list_lock in __slab_try_return_freelist() to avoid race | Upstream v7.3.8: mm/slub.c __slab_try_return_freelist() already takes n->list_lock. |
| 175 | `77f47af5e23f` | L0b (MM/FS fixes) | **drop** | mm/slub: fix lost local objects when bulk remote free batch fills | Upstream v7.3.8: mm/slub.c free_to_pcs_bulk() partitions remote objects and loops __free_to_pcs_batch(). |
| 176 | `ee6153c19db1` | L0b (MM/FS fixes) | **drop** | ext4: guard against NULL s_group_info in ext4_get_group_info | Upstream v7.3.8: fs/ext4/balloc.c byte-identical. |
| 177 | `a317bac5b9c2` | L0b (MM/FS fixes) | **drop** | ext4: fix out-of-bounds read in ext4_get_group_info() | Upstream v7.3.8: fs/ext4/balloc.c byte-identical. |
| 178 | `661fad8de452` | L0b (MM/FS fixes) | **drop** | Merge pull request #41 from omnipha/issue-33-slab-aba-fix | Upstream v7.3.8: merge commit for PR #41 (mm/slub.c and fs/ext4/balloc.c fixes already in v7.3.8). |
| 179 | `55dcebdc0fbe` | L0b (MM/FS fixes) | **drop** | fs: Fix possible UAF in mark_buffer_write_io_error() | Upstream v7.3.8: fs/buffer.c mark_buffer_write_io_error() already uses RCU READ_ONCE(bh->b_mmb). |
| 180 | `e51ececfc7a8` | L0b (MM/FS fixes) | **retain** | buffer_head: Remove b_page | Downstream commit (no upstream v7.3.8 equivalent). |
| 181 | `64a564648ad4` | L0b (MM/FS fixes) | **retain** | buffer: allow a buffer_head to point at memory outside the page cache | Downstream commit (no upstream v7.3.8 equivalent). |
| 182 | `ef600c80051d` | L0b (MM/FS fixes) | **retain** | jbd2: point the shadow buffer at the frozen data directly | Downstream commit (no upstream v7.3.8 equivalent). |
| 183 | `805e96e9fe91` | L0b (MM/FS fixes) | **retain** | buffer: read the folio's mapping directly in buffer_set_crypto_ctx() | Downstream commit (no upstream v7.3.8 equivalent). |
| 184 | `22fb7c620f89` | L0b (MM/FS fixes) | **retain** | Merge pull request #43 from omnipha/issue-42-buffer-head-main | Merge commit (4 files); replay/preserve downstream topic. |
| 185 | `3629caacc9e1` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | exynos9820: stabilize UFS/Mali supplies, CPU OPP and defconfig for #44 | Downstream commit (no upstream v7.3.8 equivalent). |
| 186 | `926325940ae7` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #45 from omnipha/issue-44-stable-power | Merge commit (6 files); replay/preserve downstream topic. |
| 187 | `1d41492e04a9` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: record S10+ stability status for kernel 3629caa (#44) | Downstream commit (no upstream v7.3.8 equivalent). |
| 188 | `b3ff519d61ac` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: state that the 63 min run had light load only | Downstream commit (no upstream v7.3.8 equivalent). |
| 189 | `3808905b5233` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #46 from omnipha/docs-44-status-3629caa | Merge commit (2 files); replay/preserve downstream topic. |
| 190 | `4335ac7b815f` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | arm64: dts: exynos9820: reserve debug_snapshot and ect memory regions (#44) | Downstream commit (no upstream v7.3.8 equivalent). |
| 191 | `e725b9a77c68` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #49 from omnipha/issue-44-reserved-memory | Merge commit (3 files); replay/preserve downstream topic. |
| 192 | `97eaebb0c0f9` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Documentation: record 4335ac7b815f 3 h load result and default change (#44) | Downstream commit (no upstream v7.3.8 equivalent). |
| 193 | `4a5dc8ddc147` | L2 (Core/DT/Audio/GPU/WLAN) | **retain** | Merge pull request #50 from omnipha/docs-44-4335ac7b | Merge commit (2 files); replay/preserve downstream topic. |
| 194 | `0e8e5ff9b69c` | L7 (beyond1lte) | **retain** | arm64: dts: exynos: configure USB dwc3 peripheral on beyond1lte (#53) | Downstream commit (no upstream v7.3.8 equivalent). |
| 195 | `a98526fa795f` | L7 (beyond1lte) | **retain** | Documentation/beyond1lte: fix indentation in DTS code blocks | Downstream commit (no upstream v7.3.8 equivalent). |
| 196 | `4d978e0c36d6` | L7 (beyond1lte) | **retain** | Merge pull request #57 from omnipha/issue-53-beyond1lte-usb | Merge commit (2 files); replay/preserve downstream topic. |
| 197 | `6ee0b73f8ea4` | L5 (Camera / Media) | **retain** | S10+ camera: S5K2L4 raw capture bring-up (issue #4, draft) (#47) | Not in v7.3.8 (29 file(s): downstream driver/DT/tools/docs). |
| 198 | `f7fac9aceead` | L7 (beyond1lte) | **retain** | Documentation/beyond1lte: record ramoops/pstore reserved-memory evidence (#54) | Downstream commit (no upstream v7.3.8 equivalent). |
| 199 | `fc0b4cc7b837` | L7 (beyond1lte) | **retain** | Merge pull request #58 from omnipha/issue-54-beyond1lte | Merge commit (1 files); replay/preserve downstream topic. |
| 200 | `47bcb4ab6a0e` | L7 (beyond1lte) | **retain** | beyond1lte: enable BCM Bluetooth UART and controller (#52) (#59) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 201 | `49804d861e21` | L3 (Connectivity / Power / Boot) | **retain** | extcon: max77705: support USB host mode and role switching (#16) | Downstream commit (no upstream v7.3.8 equivalent). |
| 202 | `5757f9add89f` | L3 (Connectivity / Power / Boot) | **retain** | arm64: dts: exynos: configure USB dwc3 OTG and role switch on beyond2lte (#16) | Downstream commit (no upstream v7.3.8 equivalent). |
| 203 | `129f5a4e72a3` | L9 (Docs) | **retain** | docs: record beyond2lte USB host/OTG and Type-C role bringup evidence (#16) | Downstream commit (no upstream v7.3.8 equivalent). |
| 204 | `5d3931ffb361` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #60 from omnipha/issue-16-usb-otg | Merge commit (5 files); replay/preserve downstream topic. |
| 205 | `d4bd79cfdcb5` | L3 (Connectivity / Power / Boot) | **retain** | arm64: dts: exynos: port Shannon modem (s5000ap) DT nodes and reserved memory (#9) | Downstream commit (no upstream v7.3.8 equivalent). |
| 206 | `bfc3c9ef15f7` | L3 (Connectivity / Power / Boot) | **retain** | tools: s10-modem: add userspace scaffolding, boot/tty helpers, and tests (#9) | Downstream commit (no upstream v7.3.8 equivalent). |
| 207 | `3dae0b95a969` | L9 (Docs) | **retain** | docs: record beyond2lte Shannon modem bringup evidence and status (#9) | Downstream commit (no upstream v7.3.8 equivalent). |
| 208 | `26fa831e055e` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #61 from omnipha/issue-9-mobile-data | Merge commit (35 files); replay/preserve downstream topic. |
| 209 | `cf43bd497a47` | L7 (beyond1lte) | **retain** | beyond1lte: audio (CS47L93 codec, CS35L40 amps, ABOX cards) (#55) (#62) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 210 | `2ead8365df16` | L7 (beyond1lte) | **retain** | docs(beyond1lte): build, package and release guide for #56 (#64) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 211 | `180108ed628a` | L9 (Docs) | **retain** | docs: record main-based one-shot kernel evidence and fix boot2 sizes override (#63) (#65) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 212 | `b867473b1cf6` | L5 (Camera / Media) | **retain** | docs: record second one-shot run (camera, USB, SIM-free CP link) and add imslink stand-in (#63) (#67) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 213 | `b3ea81d3a227` | L5 (Camera / Media) | **retain** | camera: pack the S5K2L4 runtime table into the initramfs (#66) (#69) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 214 | `8cd4b3af1cb5` | L5 (Camera / Media) | **retain** | camera: reload s5k-cis when the sensor did not probe (#66) (#68) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 215 | `17f554874bb8` | L6 (MIF / Thermal / Config) | **adapt** | nfc: s3fwrn5: add HSI2C20 DT, S3FWRN5 driver adaptations, clkout helper, and defconfig (#6) | Adapt of_s3fwrn5_i2c_match[] in drivers/nfc/s3fwrn5/i2c.c (v7.3.8 dropped __maybe_unused). |
| 216 | `44bf8060a201` | L3 (Connectivity / Power / Boot) | **adapt** | Merge pull request #70 from omnipha/issue-6-nfc | Merge PR #70 carrying of_s3fwrn5_i2c_match[] adaptation in drivers/nfc/s3fwrn5/i2c.c. |
| 217 | `bbc381d9aa86` | L5 (Camera / Media) | **retain** | docs: record third one-shot run on the NFC kernel (camera, USB, SIM-free CP, NFC) (#71) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 218 | `30d56d9816d9` | L3 (Connectivity / Power / Boot) | **retain** | nfc: verify clkout polarity, add module_exit, and introduce mb007-nfc.service (#6) (#72) | Not in v7.3.8 (9 file(s): downstream driver/DT/tools/docs). |
| 219 | `6b1848fe5172` | L9 (Docs) | **retain** | docs: record fourth one-shot run on the NFC kernel (#6, #63) (#73) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 220 | `aadde5f99fd1` | L3 (Connectivity / Power / Boot) | **retain** | sensors: document hardware topology, fingerprint blocker, and port IIO proximity driver (#18) (#74) | Not in v7.3.8 (9 file(s): downstream driver/DT/tools/docs). |
| 221 | `2b8c4b98fc4b` | L3 (Connectivity / Power / Boot) | **retain** | gnss/sensorhub: add SPI17/USI16 clocks, BCM47752 DT, SSI transport driver, and GNSS docs (#8, #5) (#75) | Not in v7.3.8 (14 file(s): downstream driver/DT/tools/docs). |
| 222 | `a91a3ec9c7ce` | L8 (Userspace tools) | **retain** | tools/s10-modem: boot-link: complete SBD/tty/daemon link when CP is already powered (#76) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 223 | `a8193dbf3829` | L3 (Connectivity / Power / Boot) | **retain** | GNSS one-shot evidence (5th run, 2b8c4b98f) + modem boot-link restart-safe fix (#77) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 224 | `0d95b91157c2` | L3 (Connectivity / Power / Boot) | **retain** | beyond2lte: Phosh rotation, touch mapping udev/hwdb rules, persistence helper, and docs (#10) (#78) | Not in v7.3.8 (12 file(s): downstream driver/DT/tools/docs). |
| 225 | `6059361bfa3a` | L3 (Connectivity / Power / Boot) | **retain** | tools: s10-gnss: unattended measurement + return scripts for the one-shot boot (#8, #5) (#79) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 226 | `d39cb4820a0d` | L3 (Connectivity / Power / Boot) | **retain** | gnss/sensorhub: firmware-free BBD/SSI ROM probe, PTY mock tests, and one-shot hook (#8, #5) (#80) | Not in v7.3.8 (9 file(s): downstream driver/DT/tools/docs). |
| 227 | `d524adbe9086` | L8 (Userspace tools) | **retain** | tools/s10-modem: complete the CP link in the bring-up service (#63) | Downstream commit (no upstream v7.3.8 equivalent). |
| 228 | `cb86199a18a6` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #81 from omnipha/issue-63-modem-link-bringup | Merge commit (4 files); replay/preserve downstream topic. |
| 229 | `ad6f33105319` | L5 (Camera / Media) | **retain** | docs(beyond2lte): sixth one-shot run — BBD ROM GetVersion, camera, USB, modem link gap (#63, #8) | Downstream commit (no upstream v7.3.8 equivalent). |
| 230 | `b40f1ffec7c7` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #82 from omnipha/issue-63-sixth-run | Merge commit (3 files); replay/preserve downstream topic. |
| 231 | `a17540c888b5` | L8 (Userspace tools) | **retain** | tools/s10-modem: build out-of-tree modules against out/ (#9, #63) | Downstream commit (no upstream v7.3.8 equivalent). |
| 232 | `ac6496b086e6` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #83 from omnipha/issue-9-modem-makefile | Merge commit (1 files); replay/preserve downstream topic. |
| 233 | `5384df9d8089` | L9 (Docs) | **retain** | docs/tools(beyond2lte): seventh one-shot run + probe recursion guard (#63, #8) (#84) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 234 | `57c40b9057b7` | L9 (Docs) | **retain** | docs/tools(beyond2lte): BBD framing documentation and install hardening (#8) (#85) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 235 | `58bd9f75532d` | L9 (Docs) | **retain** | docs(beyond2lte): stock lhd/gpsd harness — busy-loop blocker before /dev/ttyBCM (#8) (#86) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 236 | `b010b3a6f410` | L3 (Connectivity / Power / Boot) | **retain** | iio: ssp_bcm477x: add stock-compatible /dev/bbd_* char devices and TL shim (#8) | Downstream commit (no upstream v7.3.8 equivalent). |
| 237 | `f3be595e2a54` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #87 from omnipha/issue-8-bbd-chardev | Merge commit (9 files); replay/preserve downstream topic. |
| 238 | `888d46f8e908` | L7 (beyond1lte) | **retain** | docs(beyond1lte): record boot test, actual boot path and verified scope (#56) (#88) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 239 | `8b12b8f4306a` | L9 (Docs) | **retain** | docs(beyond2lte): lhd reaches patch download+verify on mainline BBD nodes (#8) | Downstream commit (no upstream v7.3.8 equivalent). |
| 240 | `6bc5ba216bde` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #89 from omnipha/issue-8-lhd-patch-verify | Merge commit (1 files); replay/preserve downstream topic. |
| 241 | `c61f60ca9e64` | L9 (Docs) | **retain** | docs(beyond2lte): eighth one-shot run evidence (BBD patch verify) (#8, #63) | Downstream commit (no upstream v7.3.8 equivalent). |
| 242 | `cbbb5dde930a` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #90 from omnipha/issue-8-eighth-oneshot-evidence | Merge commit (1 files); replay/preserve downstream topic. |
| 243 | `43d989e71d83` | L9 (Docs) | **retain** | docs(beyond2lte): STATUS.md — lhd patch download+verify on mainline (#8) | Downstream commit (no upstream v7.3.8 equivalent). |
| 244 | `d2451622d167` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #91 from omnipha/issue-8-status-lhd-patch | Merge commit (1 files); replay/preserve downstream topic. |
| 245 | `77647644e212` | L9 (Docs) | **retain** | docs(beyond2lte): README — lhd patch download+verify on mainline (#8) | Downstream commit (no upstream v7.3.8 equivalent). |
| 246 | `7a89a2385cef` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #92 from omnipha/issue-8-readme-lhd-patch | Merge commit (1 files); replay/preserve downstream topic. |
| 247 | `1ddc5d7cecd0` | L3 (Connectivity / Power / Boot) | **retain** | iio: ssp_bcm477x: add stock /sys/bbd sysfs interface and resolve ESW crash (#8) | Downstream commit (no upstream v7.3.8 equivalent). |
| 248 | `2cab96e0cf71` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #93 from omnipha/issue-8-lhd-esw-crash | Merge commit (3 files); replay/preserve downstream topic. |
| 249 | `1bd0757dfd26` | L3 (Connectivity / Power / Boot) | **retain** | iio: ssp_bcm477x: add /dev/bbd_urgent_patch and ESW:CRASHED reset recovery (#8) | Downstream commit (no upstream v7.3.8 equivalent). |
| 250 | `4fb3eee7eb04` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #94 from omnipha/issue-8-lhd-esw-crash | Merge commit (3 files); replay/preserve downstream topic. |
| 251 | `9d36288c3cee` | L9 (Docs) | **retain** | docs(beyond2lte): document Phase 8 gpsd client docking and steady-state (#8) (#95) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 252 | `5087c018d5e1` | L7 (beyond1lte) | **retain** | docs(beyond1lte): load BCM Bluetooth patch firmware at boot (#96) (#98) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 253 | `e70e173dd954` | L7 (beyond1lte) | **retain** | docs(beyond1lte): configure audio mixer defaults, test capture, and investigate MCLK2 (#97) | Downstream commit (no upstream v7.3.8 equivalent). |
| 254 | `a83e641405a9` | L7 (beyond1lte) | **retain** | Merge pull request #99 from omnipha/issue-97-beyond1lte | Merge commit (7 files); replay/preserve downstream topic. |
| 255 | `063307f7c1b8` | L8 (Userspace tools) | **retain** | tools/docs(beyond2lte): Phase 9 live GNSS session & BCM47752 SSP sensor stream (#8) (#100) | Not in v7.3.8 (8 file(s): downstream driver/DT/tools/docs). |
| 256 | `843ca4375ae1` | L3 (Connectivity / Power / Boot) | **retain** | arm64: configs: beyond2lte: enable NF_TABLES for host firewall (#29) (#101) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 257 | `b3c763bc892c` | L3 (Connectivity / Power / Boot) | **retain** | wifi: brcmfmac: fix BCM4375 ROAM_TRIGGER -52, p2p-dev timeout and PS default (#30) (#102) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 258 | `7f9ff0168690` | L8 (Userspace tools) | **retain** | tools/docs(beyond2lte): add Phosh no-suspend idle-power helper, analysis, and staged backlight follow-up (#28) (#103) | Not in v7.3.8 (10 file(s): downstream driver/DT/tools/docs). |
| 259 | `83ad30099a8d` | L4 (GPU PD / Display) | **retain** | display(beyond2lte): S6E3HA9 modular AOR backlight + simpledrm software Gamma-LUT (#7) (#104) | Not in v7.3.8 (12 file(s): downstream driver/DT/tools/docs). |
| 260 | `8f9b0d4369ad` | L3 (Connectivity / Power / Boot) | **retain** | arm64: dts: exynos: add S2MPS19 PMIC CPU cluster supplies for beyond2lte (#48) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 261 | `1ec0e6a94d3b` | L9 (Docs) | **retain** | docs(beyond2lte): record Issue #7/#44 read-only boot-check on 7.2.0-rc2-g8f9b0d4369ad (#105) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 262 | `0f7dd95057aa` | L9 (Docs) | **retain** | docs(beyond2lte): verify native agy on CPUs 0-5 and document wrapper restore (#51) (#106) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 263 | `efc78d20d46a` | L9 (Docs) | **retain** | docs(beyond2lte): add thermal/cpufreq/load protocol on 7.2.0-rc2-g8f9b0d4369ad (#21, #44) | Downstream commit (no upstream v7.3.8 equivalent). |
| 264 | `8982a89a9823` | L3 (Connectivity / Power / Boot) | **retain** | Merge pull request #107 from omnipha/issue-21-thermo | Merge commit (2 files); replay/preserve downstream topic. |
| 265 | `e97e23f1b232` | L3 (Connectivity / Power / Boot) | **retain** | arm64: dts: exynos: fix panfrost -EINVAL and cpucl2 big-hotplug bind (#108) (#109) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 266 | `14529cb6dccb` | L9 (Docs) | **retain** | docs(beyond2lte): record Issue #108 Panfrost & cpucl2 boot-check on 7.2.0-rc2-ge97e23f1b232 (#110) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 267 | `d9c6ecb15c04` | L3 (Connectivity / Power / Boot) | **retain** | arm64: dts: exynos: wire beyond2lte UFS VCC rail and document #44/#21 measurements (#111) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 268 | `59dd2d66b887` | L9 (Docs) | **retain** | docs(beyond2lte): record #44 boot-check on 7.2.0-rc2-gd9c6ecb15c04 incl. pinctrl-debugfs panic (#112) (#113) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 269 | `9e4be273171c` | L3 (Connectivity / Power / Boot) | **retain** | pinctrl: samsung: harden bank lookup/debugfs, add get_direction, disable unpowered exynos9820 pinctrl_vts (#112) (#114) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 270 | `e0642fa273ad` | L9 (Docs) | **retain** | docs(beyond2lte): record #112 boot-check on 7.2.0-rc2-g9e4be273171c (Part C6) (#115) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 271 | `84a2f73956ee` | L3 (Connectivity / Power / Boot) | **retain** | arm64: dts: exynos: unlock upper cpucl1/cpucl2 OPPs and update big_hotplug state (#21) (#116) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 272 | `c16f9df18f78` | L9 (Docs) | **retain** | docs(beyond2lte): record #21 Phase 2 boot-check on 7.2.0-rc2-g84a2f73956ee (Part D2) (#117) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 273 | `d924a4a783e0` | L9 (Docs) | **retain** | docs(beyond2lte): record #21 Phase 3 boot-check with lifted CPU caps on 7.2.0-rc2-g84a2f73956ee (Part D3) (#118) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 274 | `4ecd89676ee7` | L9 (Docs) | **retain** | docs(beyond2lte): record #21 Phase 4 30-min soak & big_hotplug check (Part D4) (#119) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 275 | `80622aabbb5e` | L9 (Docs) | **retain** | docs(beyond2lte): record #21 Phase 5 GPU OPP decision & effective trips (Part D5) (#120) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 276 | `b55ffb25b9a1` | L9 (Docs) | **retain** | docs(beyond2lte): record #21 Phase 6 combined CPU+GPU soak (Part D6) (#121) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 277 | `636bc0326836` | L9 (Docs) | **retain** | docs(beyond2lte): record #20 WLAN regulatory root cause and 5 GHz iperf3 measurements (#122) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 278 | `f37d33baec90` | L9 (Docs) | **retain** | docs(beyond2lte): record production default boot validation for 7.2.0-rc2-g84a2f73956ee (#44) (#123) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 279 | `67ca503091e4` | L3 (Connectivity / Power / Boot) | **retain** | wifi: brcmfmac: enable ISO-3166 fallback and regulatory_hint() for BCM4375 (#124) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 280 | `41b8efbbaf82` | L7 (beyond1lte) | **retain** | docs(beyond1lte): record post-reboot Bluetooth firmware boot verification (#96) (#125) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 281 | `548d3232e53e` | L7 (beyond1lte) | **retain** | docs(beyond1lte): record post-reboot audio playback and capture verification (#97) (#128) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 282 | `936fcda04c5f` | L9 (Docs) | **retain** | docs(beyond2lte): record #20 WLAN boot check on production kernel 7.2.0-rc2-g84a2f73956ee (#127) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 283 | `d8ade6599560` | L9 (Docs) | **retain** | docs(beyond2lte): record #20 Phase 3 DE regulatory check & 60-min WLAN soak on 7.2.0-rc2-g936fcda04c5f (#129) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 284 | `9655a1cd8375` | L3 (Connectivity / Power / Boot) | **retain** | Bluetooth: beyond2lte BD_ADDR support (hci_bcm DT + s10-bt-setup) (#19 Phase 1) (#130) | Not in v7.3.8 (11 file(s): downstream driver/DT/tools/docs). |
| 285 | `077eb16ae20c` | L3 (Connectivity / Power / Boot) | **retain** | Bluetooth: s10-bt-setup retry across BCM4375B1 post-patchram power cycle (#19) (#131) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 286 | `980fed9b910c` | L9 (Docs) | **retain** | docs(beyond2lte): record #19 unattended boot failure, root cause and PR #131 fix (#132) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 287 | `adab0d5332a2` | L9 (Docs) | **retain** | docs(beyond2lte): record #20 confirmation soak on 7.2.0-rc2-g9655a1cd8375 (#133) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 288 | `36359ca078e2` | L5 (Camera / Media) | **retain** | media: samsung: exynos9820-camera: add S5K3J1 front sensor tables and PERIC1 CAM2 clock (#134) | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 289 | `38b0e16cdc9c` | L5 (Camera / Media) | **retain** | beyond2lte: S5K3J1 front camera DT wiring, S2MPB02 secondary rails, capture helper and docs (#17 Part 2) (#135) | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 290 | `998a2f85480c` | L9 (Docs) | **retain** | docs(beyond2lte): record #20 WLAN boot check on production kernel 7.2.0-rc2-g84a2f73956ee (#136) | Downstream commit (no upstream v7.3.8 equivalent). |
| 291 | `dee1beb0e063` | L3 (Connectivity / Power / Boot) | **retain** | bluetooth: raise beyond2lte-bt-setup TimeoutStartSec to 600s for the 3-attempt retry path (#19) (#137) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 292 | `079b0ddec965` | L9 (Docs) | **retain** | docs(beyond2lte): record #19 unattended boot timeout fix and MGMT recovery (#19) (#138) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 293 | `599fe8d2204a` | L8 (Userspace tools) | **retain** | tools/docs(beyond2lte): extend s10-phosh-idle restore verification, install docs, and #28 evidence (#139) | Not in v7.3.8 (6 file(s): downstream driver/DT/tools/docs). |
| 294 | `0905d6ab7c41` | L3 (Connectivity / Power / Boot) | **retain** | bluetooth(beyond2lte): add one-shot serdev rebind fallback for stuck MGMT index (#19 Phase 2) (#140) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 295 | `0995f2bdfe63` | L9 (Docs) | **retain** | docs(beyond2lte): record #20 third confirmation soak on 7.2.0-rc2-g38b0e16cdc9c (#141) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 296 | `fbbfb9ea1b1a` | L3 (Connectivity / Power / Boot) | **retain** | dt-bindings: pci: samsung,exynos9820-pcie: require reset-gpios (#3) (#142) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 297 | `4b3dd2b0a7e9` | L8 (Userspace tools) | **retain** | tools/docs(beyond2lte): measure haptic magnitude ladder and add feedbackd profile (#13) (#143) | Not in v7.3.8 (8 file(s): downstream driver/DT/tools/docs). |
| 298 | `33f0e0de79ea` | L8 (Userspace tools) | **retain** | tools/bluetooth(beyond2lte): bounded boot retry for transient MGMT failures (#19) (#144) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 299 | `58bc3dcea29f` | L8 (Userspace tools) | **retain** | tools/bluetooth(beyond2lte): add non-audio pairing & reconnect persistence checker (#19 Phase 3) (#145) | Not in v7.3.8 (6 file(s): downstream driver/DT/tools/docs). |
| 300 | `5d2f7ac6e18d` | L9 (Docs) | **retain** | docs(beyond2lte): record #20 fourth confirmation soak on 7.2.0-rc2-g4b3dd2b0a7e9 (#146) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 301 | `02e9d84f4e5f` | L9 (Docs) | **retain** | docs(beyond2lte): record #44 30-min production load protocol on 7.2.0-rc2-g84a2f73956ee (#147) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 302 | `bb7ea91c82d0` | L8 (Userspace tools) | **retain** | tools/bluetooth(beyond2lte): add periodic systemd retry timer and Phase 4 boot evidence (#19) (#148) | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 303 | `948c89809d2e` | L7 (beyond1lte) | **retain** | arm64: dts: exynos9820-beyond1lte: wire rear main camera (S5K2L4) (#126) (#149) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 304 | `a98772cb383b` | L8 (Userspace tools) | **retain** | tools/bluetooth(beyond2lte): add read-only recovery health check, persistence guard, and Phase 5 evidence (#19) (#150) | Not in v7.3.8 (8 file(s): downstream driver/DT/tools/docs). |
| 305 | `f8ae7c6a926c` | L9 (Docs) | **retain** | docs(beyond2lte): record #20 fifth confirmation soak on 7.2.0-rc2-g5d2f7ac6e18d (#20) (#151) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 306 | `2abbb08141d9` | L5 (Camera / Media) | **retain** | docs(beyond2lte): record first S5K3J1 front-camera raw frames (#17) (#152) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 307 | `4b1096ac3a6a` | L5 (Camera / Media) | **retain** | beyond2lte: S5K3P9 ultra-wide camera tables, PERIC1 CAM1 clock, DT wiring, capture helper and docs (#17 Part 3) (#153) | Not in v7.3.8 (11 file(s): downstream driver/DT/tools/docs). |
| 308 | `333aac8ad3be` | L5 (Camera / Media) | **retain** | camera: measure first S5K3P9 ultra-wide frames, bind s5k2l4-capture to CSIS0 (#154) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 309 | `277feec66dca` | L8 (Userspace tools) | **retain** | tools/docs(beyond2lte): harden s10-phosh-idle against D-Bus activation timeouts and add 2026-12-02 #28 evidence (#155) | Not in v7.3.8 (8 file(s): downstream driver/DT/tools/docs). |
| 310 | `65c7db5cb294` | L3 (Connectivity / Power / Boot) | **retain** | power: supply: max77705_charger: apply battery CC limit, fix limit encoding, and document #12 audit (#156) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 311 | `3969846cdc65` | L9 (Docs) | **retain** | docs(beyond2lte): record #20 sixth confirmation soak on 7.2.0-rc2-g4b1096ac3a6a (#20) (#157) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 312 | `22a55868e6db` | L4 (GPU PD / Display) | **retain** | soc: samsung: add Exynos 9820 G3D power domain genpd driver and DT wiring (#11) (#158) | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 313 | `8e21a9fd6754` | L4 (GPU PD / Display) | **retain** | tools(s10-g3d): add offscreen EGL renderer and G3D runtime-PM measurement script (#11) (#159) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 314 | `ee53d5767cb2` | L4 (GPU PD / Display) | **retain** | docs(beyond2lte): record #11 G3D power-domain one-shot verdict FAILED (power-off -110, GPU dead) (#160) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 315 | `1b80c7fc7c02` | L4 (GPU PD / Display) | **retain** | soc: samsung: exynos9820-g3d: save/park CMU_G3D on power-off and roll back PMU timeouts (#162) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 316 | `f44edaa5b729` | L9 (Docs) | **retain** | docs(beyond2lte): record #20 seventh confirmation soak on 7.2.0-rc2-g22a55868e6db (#20) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 317 | `da4d0be10d69` | L4 (GPU PD / Display) | **retain** | docs(beyond2lte): record #11 G3D round-1 fix one-shot verdict (power-off fixed, wake path dead) (#163) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 318 | `3b5501756761` | L4 (GPU PD / Display) | **retain** | soc: samsung: exynos9820-g3d: restore saved CMU mux/option state and wait for PLL_G3D lock on wake (#11) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 319 | `6a7b766683cc` | L4 (GPU PD / Display) | **retain** | docs(beyond2lte): record #11 G3D round-2 one-shot verdict (wake path fixed, power-off still times out) (#165) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 320 | `a34bd8862cdd` | L4 (GPU PD / Display) | **retain** | soc: samsung: exynos9820-g3d: defer post-wake power-off settle and bound retries (#11) (#166) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 321 | `a6cb856fb67c` | L4 (GPU PD / Display) | **retain** | docs(beyond2lte): record #11 G3D round-3 one-shot verdict (GPU functional, retry bound defers, power gating still open) (#167) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 322 | `9a78b743d98e` | L4 (GPU PD / Display) | **retain** | soc: samsung: exynos9820-g3d: clear EMBEDDED_G3D_OUT and disable PLL_G3D on power-off (#11) (#168) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 323 | `0eb13e447e8a` | L4 (GPU PD / Display) | **retain** | docs(beyond2lte): record #11 G3D round-4 one-shot verdict (GPU functional, single warn-and-pin, runtime power-off still open) (#169) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 324 | `8c5ade8a0f14` | L4 (GPU PD / Display) | **retain** | soc: samsung: exynos9820-g3d: restore full CMU QCH/PCH and SYSREG_G3D state (#11) (#170) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 325 | `f5fbb5121f07` | L4 (GPU PD / Display) | **retain** | Revert "soc: samsung: exynos9820-g3d: restore full CMU QCH/PCH and SYSREG_G3D state (#11) (#170)" (#171) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 326 | `6a45c213b3d8` | L4 (GPU PD / Display) | **retain** | docs(beyond2lte): record #11 G3D round-5 boot regression and revert (#11) (#172) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 327 | `e1fdcf0ae928` | L4 (GPU PD / Display) | **retain** | soc: samsung: exynos9820-g3d: save/restore SYSREG_G3D DRCG and mux state inside gates-open window (#11) (#173) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 328 | `071d1d8760c7` | L4 (GPU PD / Display) | **retain** | tools(s10-g3d): bound the G3D measurement renderer and keep the unit disabled (#174) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 329 | `202a9491aa24` | L4 (GPU PD / Display) | **retain** | docs(beyond2lte): record #11 G3D round-6 one-shot verdict (GPU functional over 36h one-shot, runtime power-off still open) (#175) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 330 | `299b8056301c` | L4 (GPU PD / Display) | **retain** | soc: samsung: exynos9820-g3d: add read-only PMU handshake telemetry to power-off (#11) (#176) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 331 | `a2973d99e285` | L9 (Docs) | **retain** | docs(beyond2lte): record #11 round-8 PMU telemetry verdict (stalling input identified) (#11) (#177) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 332 | `d2eb6a0e73a0` | L4 (GPU PD / Display) | **retain** | soc: samsung: exynos9820-g3d: capture first-wake and post-wake entry PMU telemetry (#11) (#178) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 333 | `9b7e70a72685` | L9 (Docs) | **retain** | docs(beyond2lte): record #11 round-9 post-wake entry telemetry verdict (#11) (#179) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 334 | `8d99e90bd860` | L9 (Docs) | **retain** | docs(beyond2lte): record #11 round-10 blocked verdict and upstream reference (#11) (#180) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 335 | `8836e9c6b631` | L4 (GPU PD / Display) | **retain** | soc: samsung: exynos9820-g3d: port upstream off-sequence ordering (#11) (#181) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 336 | `8e0835c2e8e6` | L9 (Docs) | **retain** | docs(beyond2lte): record #11 round-11 upstream-ordering verdict (stall unchanged) (#183) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 337 | `dfa7bfd61c56` | L7 (beyond1lte) | **retain** | docs(beyond1lte): sync s6sy761 libinput matrix with Phoc display rotation (#182) (#184) | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 338 | `1439f92d0556` | L4 (GPU PD / Display) | **retain** | soc: samsung: exynos9820-g3d: restore embedded CMU options/QCHs and DTZPC save (#11) (#185) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 339 | `12b96423c694` | L4 (GPU PD / Display) | **retain** | docs(beyond2lte): record #11 round-12 G3D runtime-PM fix and close (#11) (#186) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 340 | `944a55ad4793` | L3 (Connectivity / Power / Boot) | **retain** | ASoC: samsung: s10-abox-session: allow system suspend when pd_aud is ALWAYS_ON (#14) (#188) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 341 | `9259a470ce60` | L7 (beyond1lte) | **retain** | arm64: dts: exynos9820-beyond1lte: drop PDN pinconf on alive/CMGP audio IRQs (#187) (#189) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 342 | `5f0e162decfe` | L3 (Connectivity / Power / Boot) | **adapt** | ufs: exynos9820 & s6sy761 + brcmfmac D3: system suspend/resume fixes (#14) (#192) | Reconcile s6sy761_resume() in drivers/input/touchscreen/s6sy761.c with v7.3.8 guard(mutex) + S6SY761_SENSE_ON. |
| 343 | `633469dac59f` | L3 (Connectivity / Power / Boot) | **retain** | Bluetooth: fix MGMT SET_PUBLIC_ADDRESS wedge during HCI_AUTO_OFF (#19) (#194) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 344 | `2d80a4624a74` | L5 (Camera / Media) | **retain** | media: samsung: exynos9820-camera: wire S5K3M3 telephoto camera (#17) | Not in v7.3.8 (12 file(s): downstream driver/DT/tools/docs). |
| 345 | `eef9f0f4a953` | L5 (Camera / Media) | **retain** | media: samsung: exynos9820-camera: power S5K4HA shared I/O rail for S5K3M3 (#17) (#195) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 346 | `ecc21e7e951c` | L3 (Connectivity / Power / Boot) | **retain** | power: supply: max17042/max77705: fix near-full status flapping & disabled status (#12) (#196) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 347 | `5104bb2d7823` | L4 (GPU PD / Display) | **retain** | drm/tiny: add Exynos9820 DECON0 takeover driver for beyond2lte (#15) (#197) | Not in v7.3.8 (9 file(s): downstream driver/DT/tools/docs). |
| 348 | `8e456bb16886` | L3 (Connectivity / Power / Boot) | **retain** | iio: ssp_sensors: add in-kernel BCM477x SSP IIO sensor bridge (#8) (#198) | Not in v7.3.8 (6 file(s): downstream driver/DT/tools/docs). |
| 349 | `ea995e231a2a` | L3 (Connectivity / Power / Boot) | **retain** | iio: ssp_sensors: add in-kernel BCM47752 SSP IIO sensor bridge (#8) (#199) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 350 | `2d01d47520f0` | L5 (Camera / Media) | **retain** | media: samsung: exynos9820-camera: add AK7374 autofocus support (#200) (#201) | Not in v7.3.8 (14 file(s): downstream driver/DT/tools/docs). |
| 351 | `fcf391aeba6a` | L5 (Camera / Media) | **retain** | media: samsung: s10-s2mpb02: expose rear flash and torch LEDs (#202) (#203) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 352 | `9fafb4c08980` | L5 (Camera / Media) | **retain** | pmdomain: samsung: keep ISPPRE always-on while s10-isppre-hold is enabled (#14) (#205) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 353 | `9a2f32123ede` | L3 (Connectivity / Power / Boot) | **retain** | usb: typec: add MAX77705 Type-C port class, USB-PD sink, and OTG VBUS boost (#204) (#206) | Not in v7.3.8 (10 file(s): downstream driver/DT/tools/docs). |
| 354 | `2357922d9c22` | L7 (beyond1lte) | **retain** | backlight: s6e3ha9-beyond1: add DSIM AOR backlight for beyond1lte (#190) | Downstream commit (no upstream v7.3.8 equivalent). |
| 355 | `d128a003a5e2` | L7 (beyond1lte) | **retain** | Merge pull request #210 from omnipha/issue-190-beyond1lte | Merge commit (6 files); replay/preserve downstream topic. |
| 356 | `0dc8b15b5bc7` | L7 (beyond1lte) | **retain** | docs(beyond1lte): mitigate brcmfmac scan ret=-12 firmware stall (#209) | Downstream commit (no upstream v7.3.8 equivalent). |
| 357 | `7e33b0806d1b` | L7 (beyond1lte) | **retain** | Merge pull request #212 from omnipha/issue-209-beyond1lte | Merge commit (6 files); replay/preserve downstream topic. |
| 358 | `9ac0e148362f` | L7 (beyond1lte) | **retain** | beyond1lte: speed up BT UART patchram and support early initramfs load (#211) | Downstream commit (no upstream v7.3.8 equivalent). |
| 359 | `0911d59078ee` | L7 (beyond1lte) | **retain** | Merge pull request #213 from omnipha/issue-211-beyond1lte | Merge commit (7 files); replay/preserve downstream topic. |
| 360 | `95dcdcb4d629` | L3 (Connectivity / Power / Boot) | **adapt** | soc: samsung: enable Exynos 9820 hardware watchdog and 8-core CPU C2 idle (#207) (#214) | Adapt exynos-pmu.c and cpuidle-psci.c (v7.3.8 uses platform_device in cpuidle-psci.c; exynos-pmu.c merges over v7.3.8). |
| 361 | `eebef6870e8b` | L3 (Connectivity / Power / Boot) | **adapt** | usb: exynos9820: fix DWC3 host refclk, UTMI PHY role mode, and boot PD data role (#208) (#215) | Adapt exynos850_usbdrd_utmi_set_role() in phy-exynos5-usbdrd.c over v7.3.8 driver context. |
| 362 | `25c226f235e1` | L7 (beyond1lte) | **retain** | arm64: dts: exynos9820-beyond1lte: wire front camera S5K3J1 (#191) | Downstream commit (no upstream v7.3.8 equivalent). |
| 363 | `d41d111a987f` | L7 (beyond1lte) | **retain** | docs(beyond1lte): record S5K3J1 light proof and non-black capture (#191) | Downstream commit (no upstream v7.3.8 equivalent). |
| 364 | `346e5b2cdd06` | L7 (beyond1lte) | **retain** | Merge pull request #217 from omnipha/issue-191-beyond1lte | Merge commit (3 files); replay/preserve downstream topic. |
| 365 | `dd178dead30a` | L3 (Connectivity / Power / Boot) | **adapt** | phy: samsung: usbdrd: add Exynos9820 USBDP Gen2 SuperSpeed PIPE3 and Type-C orientation (#216) (#218) | Adapt Exynos9820 PIPE3/orientation support in phy-exynos5-usbdrd.c over v7.3.8 probe/tunes. |
| 366 | `aae4c9a2d32b` | L7 (beyond1lte) | **retain** | beyond1lte: wire rear AK7374 autofocus actuator and add AE sweep tools (#193) | Downstream commit (no upstream v7.3.8 equivalent). |
| 367 | `949d9a088669` | L7 (beyond1lte) | **retain** | docs(beyond1lte): record AK7374, torch, and regmap measurements (Refs #193) | Downstream commit (no upstream v7.3.8 equivalent). |
| 368 | `5132de3d28c6` | L7 (beyond1lte) | **retain** | Merge pull request #219 from omnipha/issue-193-beyond1lte | Merge commit (8 files); replay/preserve downstream topic. |
| 369 | `57d1286d4e58` | L7 (beyond1lte) | **retain** | arm64: dts: exynos9820-beyond1lte: enable SuperSpeed USBDP PHY and Type-C orientation | Downstream commit (no upstream v7.3.8 equivalent). |
| 370 | `699d967b95c5` | L7 (beyond1lte) | **retain** | Merge pull request #221 from omnipha/issue-220-beyond1lte | Merge commit (1 files); replay/preserve downstream topic. |
| 371 | `46590485489c` | L3 (Connectivity / Power / Boot) | **adapt** | phy: samsung: usbdrd: fix Exynos9820 USBDP PIPE3 lifecycle, FORCE_RXELECIDLE, and s2idle/rebind lock (#216) (#223) | Adapt Exynos9820 USBDP PIPE3 lifecycle in phy-exynos5-usbdrd.c over v7.3.8. |
| 372 | `20250e94dcef` | L5 (Camera / Media) | **retain** | media: exynos9820-camera: wire 5th sensor S5K4HA on CSIS4 and split 2-lane PHY (#224) (#226) | Not in v7.3.8 (12 file(s): downstream driver/DT/tools/docs). |
| 373 | `5457faf81097` | L3 (Connectivity / Power / Boot) | **retain** | iio: adc: exynos_adc: add Exynos 9820 CMGP ADC v3 and beyond2lte board thermistors (#227) (#228) | Not in v7.3.8 (6 file(s): downstream driver/DT/tools/docs). |
| 374 | `de18fa7f16f9` | L3 (Connectivity / Power / Boot) | **retain** | watchdog: s3c2410_wdt: support max_hw_heartbeat_ms, sysfs, and armed reboot guard (#225) (#230) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 375 | `0c9923d53b2d` | L3 (Connectivity / Power / Boot) | **adapt** | soc: samsung: wake C2 CPUs on reboot and enforce Dekker barrier for ank-perf (#232) (#233) | Adapt kick_all_cpus_sync() reboot notifier in exynos-pmu.c over v7.3.8. |
| 376 | `85e2aa4893a9` | L3 (Connectivity / Power / Boot) | **retain** | watchdog: s3c2410_wdt: probe at fs_initcall and arm early boot watchdog (#229) (#235) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 377 | `b1f015d51102` | L9 (Docs) | **retain** | docs: beyond2lte: record combined CPU/UFS/GPU/C2 soak on 940ecd7b4 (#44) (#236) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 378 | `2151361d006c` | L5 (Camera / Media) | **retain** | media: s5p-mfc: enable Exynos9820 MFCv13 power domain, CMU_MFC, and DT (#231) | Not in v7.3.8 (16 file(s): downstream driver/DT/tools/docs). |
| 379 | `9da6f15c40a2` | L3 (Connectivity / Power / Boot) | **retain** | arm64: mm: restore 12 GiB DRAM from BL2 SRAM and reserve UH earlymem on Exynos9820 (#239) (#240) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 380 | `9eced5dd6e30` | L5 (Camera / Media) | **retain** | media: s5p-mfc: constrain MFCv13 IOVA range for firmware pool and VB2 buffers (#231) (#241) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 381 | `e267eb9b7f6d` | L9 (Docs) | **retain** | docs: beyond2lte: record 12 GiB + MFCv13 combined soak on e24d43f1a (#44) (#242) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 382 | `fd8f69f63377` | L7 (beyond1lte) | **retain** | wifi: beyond1lte: reset BCM4375 on D3 resume and harden watchdog/resume hook (#234) (#243) | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 383 | `3259fa6de0d6` | L3 (Connectivity / Power / Boot) | **retain** | arm64: dts: exynos9820: drop PDN pinconf on alive/CMGP audio IRQs (#244) (#245) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 384 | `163f3d6c8194` | L8 (Userspace tools) | **retain** | tools/bt: add bluetoothd D-Bus restart resilience and AlwaysPairable config (#237) (#246) | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 385 | `ecd6cf94e5ed` | L5 (Camera / Media) | **retain** | arm64: configs: beyond2lte: raise CMA pool to 192 MiB for full-resolution camera (#17) (#247) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 386 | `861096d2aa27` | L3 (Connectivity / Power / Boot) | **retain** | power: supply: max77705_charger: fix prequalification health, OVP check, and regmap error handling (#12) (#248) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 387 | `8b087c9055d1` | L5 (Camera / Media) | **retain** | docs: beyond2lte: record 12 GiB + CMA camera + MFCv13 soak on d0f1fa2c3 (#44) (#249) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 388 | `6c0c1ad2742b` | L7 (beyond1lte) | **retain** | beyond1lte: install BlueZ D-Bus resilience drop-in and AlwaysPairable config (#237) (#251) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 389 | `f8b282c3ebf6` | L3 (Connectivity / Power / Boot) | **adapt** | iio: health: max30102: add MAX86915 support and wire beyond2lte (#250) (#252) | Reconcile max30102_interrupt_handler() in max30102.c with v7.3.8 early max30102_fifo_count() check. |
| 390 | `1ee80779904d` | L3 (Connectivity / Power / Boot) | **retain** | iio: proximity: add Semtech SX9330 SAR driver and wire beyond2lte (#253) (#254) | Not in v7.3.8 (10 file(s): downstream driver/DT/tools/docs). |
| 391 | `2ae98638710d` | L3 (Connectivity / Power / Boot) | **retain** | arm64: dts: exynos9820: wire beyond2lte microSD host controller mmc2 (#255) (#256) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 392 | `8f59af156f29` | L3 (Connectivity / Power / Boot) | **retain** | arm64: dts: exynos9820: wire S2DOS05 display PMIC on hsi2c44 (#257) (#258) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 393 | `fd68a19c4eb9` | L3 (Connectivity / Power / Boot) | **retain** | clk: samsung: clkout: add Exynos 9820 CLKOUT0/CLKOUT1 and wire NFC clock (#259) (#260) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 394 | `f41dc5c1813d` | L3 (Connectivity / Power / Boot) | **retain** | arm64: dts: exynos9820: wire beyond2lte Hall-effect sensors (#261) (#262) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 395 | `54bc4e90b254` | L3 (Connectivity / Power / Boot) | **retain** | beyond2lte: fix max77705 MFD/usb_type, cold-boot NFC DEV_UP, and BT BNEP (#263, #6) (#264) | Not in v7.3.8 (6 file(s): downstream driver/DT/tools/docs). |
| 396 | `fe1206f11b61` | L8 (Userspace tools) | **retain** | tools/s10-phosh: exclude sx9330 SAR grip sensor from iio-sensor-proxy (#265) (#266) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 397 | `b57dcbc524e1` | L3 (Connectivity / Power / Boot) | **adapt** | beyond2lte: add s2mps19-clk (MCLK2 for cs47l93) and fix cmu_fsys0a bus clock (#267) (#268) | Adapt s2mps19-clk entry in clk-s2mps11.c to v7.3.8 designated initializers and of_clk_add_hw_provider() error handling. |
| 398 | `5f74de0ba778` | L5 (Camera / Media) | **retain** | beyond2lte: wire camera calibration EEPROMs and shared bus pinctrl (#269) (#270) | Not in v7.3.8 (10 file(s): downstream driver/DT/tools/docs). |
| 399 | `660fe261ae8c` | L5 (Camera / Media) | **retain** | media: s10-camera: wire STM32 OIS & variable aperture MCU (#271) | Not in v7.3.8 (9 file(s): downstream driver/DT/tools/docs). |
| 400 | `5534f460011c` | L5 (Camera / Media) | **retain** | beyond2lte: wire camera OIS MCU (mcu@51 on hsi2c37) and rear variable aperture (#271) (#272) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 401 | `dd61ceee6abc` | L3 (Connectivity / Power / Boot) | **retain** | beyond2lte: wire IDT P9320 wireless charger and MAX77705 UNO boost (#273) (#274) | Not in v7.3.8 (10 file(s): downstream driver/DT/tools/docs). |
| 402 | `aafe1e9e1eaf` | L3 (Connectivity / Power / Boot) | **retain** | beyond2lte: enable Exynos9820 hardware TRNG (#275) (#276) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 403 | `f7960ba26bea` | L3 (Connectivity / Power / Boot) | **retain** | exynos9820: enable Exynos ChipID controller (#277) (#278) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 404 | `0882ce7555c5` | L3 (Connectivity / Power / Boot) | **retain** | beyond2lte: enable Exynos9820 PL330 DMA controller pdma0 (#279) (#280) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 405 | `ba4f1f22e418` | L9 (Docs) | **retain** | docs: beyond2lte: record 503s combined load soak on 4e0308ff144a (#44) (#281) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 406 | `fb3f7cf1ee4b` | L3 (Connectivity / Power / Boot) | **retain** | power: supply: s10-mfc-charger: set no_thermal on wireless psy (#282) (#283) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 407 | `1b202406d600` | L6 (MIF / Thermal / Config) | **retain** | arm64: dts: exynos9820: add CPU cache hierarchy for cacheinfo (#284) (#285) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 408 | `93cb556530af` | L3 (Connectivity / Power / Boot) | **retain** | power: supply: max17042: scale 1%-unit Cycles register to full cycles (#286) (#287) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 409 | `f02e06558e57` | L3 (Connectivity / Power / Boot) | **retain** | drm/panfrost: skip regulator setup for ACPM-managed Exynos9820 GPU (#288) (#289) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 410 | `f367b75c4c15` | L3 (Connectivity / Power / Boot) | **retain** | input: touchscreen: s6sy761: check ABS_X/ABS_Y after input_mt_init_slots() (#290) (#291) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 411 | `46060e5883b0` | L6 (MIF / Thermal / Config) | **retain** | arm64: configs: beyond2lte: enable ARMv8 CE AES-GCM/CCM and crypto selftests (#292) (#293) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 412 | `87b71008afd8` | L3 (Connectivity / Power / Boot) | **retain** | clk: samsung: skip sysreg DRCG setup when drcg_offset and memclk_offset are unset (#294) (#295) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 413 | `36fe6b590ce9` | L3 (Connectivity / Power / Boot) | **retain** | arm64: configs: beyond2lte: enable autofs, overlayfs, squashfs, bridge, and 802.1Q VLAN (#296) (#297) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 414 | `ea8aac452053` | L8 (Userspace tools) | **retain** | tools/s10-modem: load s10-modem-tty and s10-cp-boot via modprobe first (#298) (#299) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 415 | `8ed52ab59113` | L4 (GPU PD / Display) | **retain** | fbcon: allow metadata-only KD_FONT_OP_GET on tall fonts (#300) (#302) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 416 | `af7dc498e881` | L6 (MIF / Thermal / Config) | **retain** | arm64: configs: beyond2lte: enable CONFIG_FUNCTION_TRACER for BPF LSM trampolines (#303) (#304) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 417 | `ca5e3e062924` | L6 (MIF / Thermal / Config) | **retain** | docs: beyond2lte: verify CONFIG_FUNCTION_TRACER and bpf-restrict-fs on e7f5520f9 (#303) (#305) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 418 | `3d5f1e878044` | L3 (Connectivity / Power / Boot) | **retain** | arm64: dts: exynos9820: unpin pd_mfc via sysreg_mfc and wire USB PHY rails (#306) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 419 | `076a91abb229` | L3 (Connectivity / Power / Boot) | **retain** | mfd/regulator/hwmon: add Samsung S2MPS20 slave PMIC and ADC powermeter support (#307) | Not in v7.3.8 (13 file(s): downstream driver/DT/tools/docs). |
| 420 | `453a2504f67f` | L3 (Connectivity / Power / Boot) | **retain** | extcon: madera: add 3.5mm jack detection and CS47L93 MICBIAS/accdet DT wiring (#308) | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 421 | `12abcab8f841` | L3 (Connectivity / Power / Boot) | **retain** | extcon/mfd: madera: preserve CS47L93 AoD on runtime resume and gate HPDET IRQ (#308) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 422 | `f50530ed2338` | L3 (Connectivity / Power / Boot) | **adapt** | phy: samsung: usbdrd: drop vbus/vbus-boost dummy supplies on exynos9820 and fix MICBIAS ext-cap DT bool (#309) | Adapt n_regulators > 0 guard in exynos5_usbdrd_phy_probe() over v7.3.8 devm_kcalloc() probe layout. |
| 423 | `c1ca085831ca` | L8 (Userspace tools) | **retain** | tools/s10-gnss: add persistent s10-sensorhub service for BCM47752 SSP IIO (#8) (#310) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 424 | `938b44e22670` | L3 (Connectivity / Power / Boot) | **retain** | beyond2lte: Exynos9820 boot cleanup (IOMMU init order, pinctrl IRQ eff_affinity, SSP SPI IDs, drop ILI9163) (#311) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 425 | `410112237e7a` | L3 (Connectivity / Power / Boot) | **retain** | bluetooth: hci_bcm: treat vbat/vddio as optional; mfd: max77705: set DMA mask for children | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 426 | `973b5c30d806` | L3 (Connectivity / Power / Boot) | **retain** | nfc: s3fwrn5: quiet missing fw log, enable vdd, harden i2c retry & fix trigger stop_poll (#6) (#312) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 427 | `a271e841a850` | L5 (Camera / Media) | **retain** | media: s5p-mfc: avoid probe-time fw errors and downgrade dec EOS log (#313) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 428 | `4aaa0e04ed9c` | L5 (Camera / Media) | **retain** | beyond2lte: enable S5K3P9 16 MP full-resolution (4608x3456 @ 30 fps) capture (#314) (#315) | Not in v7.3.8 (9 file(s): downstream driver/DT/tools/docs). |
| 429 | `0b86d8a6405c` | L9 (Docs) | **retain** | docs(beyond2lte): record 519s combined load soak on 56d3e88b6 (#44) (#316) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 430 | `1f56e9bd203b` | L8 (Userspace tools) | **retain** | tools/s10-modem: detect device model from DT compatible (#9) (#317) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 431 | `7824643c5fc0` | L3 (Connectivity / Power / Boot) | **retain** | beyond2lte: modular hci_uart + 2 Mbps BT cold-boot patchram (#19) (#318) | Not in v7.3.8 (8 file(s): downstream driver/DT/tools/docs). |
| 432 | `0d138c34191b` | L6 (MIF / Thermal / Config) | **retain** | devfreq: add Exynos9820 MIF DEVFREQ driver with CPU/GPU floor constraints (#44) (#319) | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 433 | `cfd43536cb8a` | L6 (MIF / Thermal / Config) | **retain** | devfreq: exynos9820-mif: fix dev_pm_qos_mtx deadlock in GPU/CPU callbacks (#44) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 434 | `2706dc188518` | L4 (GPU PD / Display) | **retain** | arm64: dts: exynos9820: unlock 572/650/702 MHz G3D OPPs and tighten cooling polling (#320) (#321) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 435 | `2e064827eaaf` | L6 (MIF / Thermal / Config) | **retain** | diag(mif): add s10-ect-probe and diagnostic min_floor_khz param (#44) (#322) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 436 | `3c2fb33a05af` | L6 (MIF / Thermal / Config) | **retain** | diag(mif): add ppc_mask/ppc_two_loop params and runtime-suspend GPU floor guard (#44) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 437 | `317fee56ef64` | L6 (MIF / Thermal / Config) | **retain** | diag(mif): add one-shot ppc_dump param for per-PPC counter inspection (#44) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 438 | `3d22c99a1dd0` | L3 (Connectivity / Power / Boot) | **retain** | clk: samsung: exynos9820: disable global auto clock gating on CMU_CORE (#44) (#323) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 439 | `b1d1b789eb2e` | L9 (Docs) | **retain** | docs(beyond2lte): record 300s idle and 500s soak on 997eaa158 (#44) (#324) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 440 | `a3cce9864eb8` | L3 (Connectivity / Power / Boot) | **retain** | arm64: configs: beyond2lte: bump WATCHDOG_OPEN_TIMEOUT to 180s (#229) (#325) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 441 | `ef169664c840` | L5 (Camera / Media) | **retain** | media: s10-s2mpb03: allow registering warm-boot active camera LDOs (#326) (#327) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 442 | `30a22189a373` | L5 (Camera / Media) | **retain** | pmdomain/media: exynos9820: dynamic ISPPRE power domain (#328) (#329) | Not in v7.3.8 (14 file(s): downstream driver/DT/tools/docs). |
| 443 | `2eb7f647a120` | L9 (Docs) | **retain** | docs(beyond2lte): record 1881s full-system soak on c08cce262 (#44) (#330) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 444 | `e2a9ddf70211` | L4 (GPU PD / Display) | **retain** | beyond2lte: enable Landlock, DECON GAMMA_LUT, and disable RT_GROUP_SCHED (#332, #333, #334) (#335) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 445 | `fd08f09fbd48` | L4 (GPU PD / Display) | **retain** | drm/tiny: exynos9820-decon: sync disable to FRAME_DONE and toggle backlight power (#336) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 446 | `3f67e7e635a9` | L4 (GPU PD / Display) | **retain** | drm/tiny: exynos9820-decon: restore boot fb on plane disable, flush pending flip event, add regs debugfs (#337) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 447 | `129434c1c5d6` | L4 (GPU PD / Display) | **retain** | drm/tiny: exynos9820-decon: serialize shadow updates, mask HW trigger, complete disable flip event (#338) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 448 | `6d88acdcfdd5` | L8 (Userspace tools) | **retain** | tools/s10-gnss: add open-source lhd-libpropshim.c for install-sensorhub (Refs #8) (#339) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 449 | `575469128f8b` | L8 (Userspace tools) | **retain** | tools/s10-gnss,s10-nfc: add Debian gpsd/GeoClue NMEA bridge and NFC install target (Refs #8, #6) (#340) | Not in v7.3.8 (9 file(s): downstream driver/DT/tools/docs). |
| 450 | `687449ee0b63` | L8 (Userspace tools) | **retain** | tools/s10-modem: support Debian ModemManager 1.24 and FHS install (#341) | Not in v7.3.8 (13 file(s): downstream driver/DT/tools/docs). |
| 451 | `e08f69561802` | L5 (Camera / Media) | **retain** | media: samsung: s10-s2mpb02: register s2mpb02:strobe as LED flash class (#342) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 452 | `935b6ef3a518` | L3 (Connectivity / Power / Boot) | **retain** | arm64: dts: exynos9820-beyond2lte: fix sensorhub accelerometer mount-matrix (#343) | Not in v7.3.8 (1 file(s): downstream driver/DT/tools/docs). |
| 453 | `4f4133b2922a` | L5 (Camera / Media) | **retain** | media: exynos-smfc: enable dynamic pd_g2d, CMU_G2D, sysmmu_g2d2 & SMFC JPEG codec (#331) (#344) | Not in v7.3.8 (18 file(s): downstream driver/DT/tools/docs). |
| 454 | `f74dfc4fa0a2` | L8 (Userspace tools) | **retain** | tools/s10-gnss: hold GNSS stop grace and fix GeoClue systemd recovery (Refs #8) (#345) | Not in v7.3.8 (5 file(s): downstream driver/DT/tools/docs). |
| 455 | `6feabd22145b` | L3 (Connectivity / Power / Boot) | **retain** | iio: ssp_bcm477x,s10-gnss: drain full-duplex TX RX bytes and disable RILD (Refs #8) (#346) | Not in v7.3.8 (4 file(s): downstream driver/DT/tools/docs). |
| 456 | `e514fe9d9226` | L5 (Camera / Media) | **retain** | tools/s10-camera: add s10-install-kernel.sh and normalize initramfs module perms (#347) | Not in v7.3.8 (2 file(s): downstream driver/DT/tools/docs). |
| 457 | `bf4065c650ed` | L5 (Camera / Media) | **retain** | media: s5p-mfc: copy encoder timestamps, set field NONE, and clean probe logs (#348) | Not in v7.3.8 (3 file(s): downstream driver/DT/tools/docs). |
| 458 | `5c6bea654866` | L5 (Camera / Media) | **retain** | media: s5p-mfc: deliver deferred LAST buffer on empty dst_queue and fix OOT install (#349) | Not in v7.3.8 (7 file(s): downstream driver/DT/tools/docs). |
| 459 | `4f27f9dd73ee` | L9 (Docs) | **retain** | docs: prepare Linux 7.3.8 rebase | Downstream commit (no upstream v7.3.8 equivalent). |
| 460 | `841bfbd32f84` | L9 (Docs) | **retain** | docs: complete 7.3 rebase inventory (#350), update rebase-to.sh, add AGENTS.md | Downstream commit (no upstream v7.3.8 equivalent). |
| 461 | `00872b8ddf37` | L9 (Rebase prep) | **retain** | Merge pull request #356 from omnipha/rebase-7.3 | Merge commit (3 files); replay/preserve downstream topic. |

## Replay and build onto Linux v7.3.8 (#352)

### Rebase procedure
- Base commit: official Linux `v7.3.8` (`5c986616994475d0e5f56f22dfddd2fadcd2c07b`), prepared via `tools/rebase-to.sh v7.3.8` and replayed with `git rebase -i --onto` from `0e35b9b6ec0f..main` (`3f011ec44fdc80`).
- Dropped the 30 classified upstream-equivalent commits (22 Layer 0 `mm-hotfixes-stable-2026-07-06-17-49` commits `#1`–`#22`, 2 `exynos-pmu.c` fixes `#37`/`#38`, and 6 post-fork `mm/slub.c`, `fs/ext4/balloc.c`, and `fs/buffer.c` backports `#174`–`#179`).
- Preserved `main` untouched on Linux 7.2 (`3f011ec44fdc80`) as the rollback line.

### Conflict and adaptation summary
- **`drivers/firmware/samsung/exynos-acpm.c` / `arch/arm64/boot/dts/exynos/exynos9820.dtsi` (`2262cf248a29` + commit `730c3c3357c6`)**: Kept `ACPM_EXYNOS9820_INITDATA_BASE` in `exynos-acpm.c`, dropped the downstream `drivers/mailbox/exynos-mailbox.c` offset override in favor of upstream `v7.3.8` `samsung,exynos850-mbox` (`INTGR0=0x8`, shift 16, `INTMR1=0x24`), and updated `ap2apm_mailbox` (`mailbox@15900000`) compatible in `exynos9820.dtsi` from `google,gs101-mbox` to `samsung,exynos850-mbox`.
- **`drivers/clk/samsung/clk-acpm.c` (`b916928d483b`, `b0305692b047`)**: Reconciled `acpm_clk_id[]` with `v7.3.8` designated `.name`/`.driver_data` initializers while preserving `acpm_clk_exynos9820` and `v7.3.8` `clk_determine_rate_noop`.
- **`drivers/soc/samsung/exynos-pmu.c` (`38197d0c2b07`, `dfa4dd1cafee`, `95dcdcb4d629`)**: Preserved `v7.3.8` `__free(device_node)` and `destroy_cpuhp_and_cpuidle()` placement and cleanup guards (`CPUHP_INVALID` checks on all 4 hotplug states + both `exynos_cpu_pm_prepare_notifier` and `exynos_cpu_pm_restore_notifier`), while carrying Exynos 9820 `in_cpuhp`, `cpuidle_prepared`, and `CPUPM_POWER_UP`/`POWER_DOWN` state support.
- **`drivers/gpu/drm/panfrost/panfrost_mmu.c` (`f31200d85813e`)**: Kept `panfrost_mmu_reset(pfdev)` in `panfrost_mmu_init()` (which resets AS state and invokes `v7.3.8` `panfrost_mmu_enable_interrupts(pfdev)`).
- **`drivers/nfc/s3fwrn5/i2c.c` (`17f554874bb8`)**: Added `{ .compatible = "sec-nfc" },` matching `v7.3.8` `of_s3fwrn5_i2c_match[]` declaration.
- **`drivers/input/touchscreen/s6sy761.c` (`5f0e162decfec`)**: Preserved `s6sy761_resume()` disabling regulators on `s6sy761_input_open()` error and enabling IRQ after sensing resumes.
- **`drivers/phy/samsung/phy-exynos5-usbdrd.c` (`eebef6870e8b`, `dd178dead30a`, `46590485489c`, `f50530ed2338`)**: Updated `exynos850_usbdrd_utmi_init()`, `exynos9820_usbdrd_pipe3_init()`, and `exynos5_usbdrd_gs101_pipe3_init()` to match `v7.3.8` `int (*phy_init)` return type, while keeping `if (drv_data->n_regulators > 0)` in `exynos5_usbdrd_phy_probe()`.
- **`drivers/iio/health/max30102.c` (`f8b282c3ebf6`)**: Preserved `!measurements` interrupt clear and bounded `budget` loop under `data->lock`.
- **`drivers/clk/clk-s2mps11.c` (`b57dcbc524e1`)**: Added `{ .name = "s2mps19-clk", .driver_data = S2MPS19 },` using `v7.3.8` designated initializers alongside `S2MPG10`.
- **`fs/buffer.c` (`76cb3ec3fd29`)**: Guarded `folio_test_dropbehind(bh->b_folio)` in `__bh_submit()` with `bh->b_folio &&` so `jbd2` `b_frozen_data` shadow buffers (`b_folio == NULL`) do not dereference `NULL` when combined with upstream `v7.3.8` commit `a2c924c240e74` ("buffer: set BIO_COMPLETE_IN_TASK for dropbehind writeback").
- **`README` & `README.md` (`2211174de5d8`, `34aa060bbcfbe`)**: Kept downstream project hub `README` and `butztill/s10-linux` attribution paragraph in `README.md`.

### Tree verification and build output
- Tree audit after replay: `386` linear commits over `v7.3.8` (`385` replayed non-merge commits covering all `431` retained/adapted commits, plus `730c3c3357c6` `ap2apm_mailbox` DTS adaptation), followed by `e011df4ab425` (`#352` docs) and `76cb3ec3fd29` (`fs/buffer.c` `bh->b_folio` guard); `0` dropped commits missing, and `438/439` downstream-only files byte-identical to `origin/main` (`exynos9820.dtsi` is the sole intentional delta).
- Full build on `beyond2lte` ARM64 host (`Debian clang 19.1.7`, `beyond2lte_defconfig`, `make O=out ARCH=arm64 LLVM=1 -j6 Image modules dtbs`): succeeded with exit code `0` and `0` compiler warnings (`7.3.8-00388-g76cb3ec3fd29`: `Image` `43,151,872` B, `exynos9820-beyond2lte.dtb` `85K`, `exynos9820-beyond1lte.dtb` `67,041` B).
- Out-of-tree modules built against `out/` with `make -C out M=... ARCH=arm64 LLVM=1 KBUILD_MODPOST_WARN=1 modules`: `s10-cp-boot.ko`, `s10-modem-tty.ko`, `s10-nfc-clkout.ko` all succeeded (`0` errors).

### One-shot boot and hardware measurement on beyond2lte (#353)
Measured on `mb007` (`SM-G975F`, `beyond2lte`) booted via `LoaderEntryOneShot=debian-s10-73-test.conf` (`7.3.8-00388-g76cb3ec3fd29`) with `debian-s10.conf` (`7.2.0-rc2-gfa6dfc041760`) kept as default and `safemode.conf` untouched.

- **Initial `7.3.8-00387-ge011df4ab425` boot failure root cause**: First one-shot boot (`21:37 UTC`) panicked `jbd2/sda32-8` (`PID 3598`) at `t = 67.779845 s` with a `NULL` pointer dereference Oops in `__bh_submit+0xb4/0x218` (`fs/buffer.c:1134`) from `bh->b_folio == NULL` on a `jbd2` shadow buffer, causing an S3C2410 watchdog reset back to `7.2.0-rc2`. Fixed in `76cb3ec3fd29` and rebuilt as `7.3.8-00388-g76cb3ec3fd29`.
- **Boot & bootloader state (`7.3.8-00388-g76cb3ec3fd29` vs `7.2.0-rc2-gfa6dfc041760`)**:
  - `uname -a`: `Linux mb007 7.3.8-00388-g76cb3ec3fd29 #3 SMP PREEMPT Fri Dec 11 21:53:06 UTC 2026 aarch64 GNU/Linux` (`uptime > 25 min`).
  - `/boot/ubootefi.var` md5 `c9e9d904eae5f593dbe5621390ccee12` (one-shot consumed back to `LoaderEntryDefault=debian-s10.conf`), `debian-s10.conf` (`27cee393a65c06d887b698a34bf7c964`), `safemode.conf` (`51fb0408a791aa6c96e8a050e6105fbd`), and `loader.conf` (`81d64989ce41b16d6b9bcf80d8256b7c`) unchanged.
  - `hostname`: `mb007`; `systemctl is-system-running`: `running` (`0` failed system units, `0` failed user units); `keel`, `deck`, `rudder`, `pipewire`, `wireplumber` all running; `@DEFAULT_AUDIO_SINK@` kept `Volume: 0.59 [MUTED]`.
- **Subsystem comparison (`7.3.8-00388-g76cb3ec3fd29` vs `7.2.0-rc2-gfa6dfc041760` baseline)**:
  - **Storage & ext4/`jbd2` stress**: `/dev/sda32` mounted (`/`, `/home/user`, `/opt/android-root`, `/mnt/nura`) and `/dev/sda31` (`/boot`, `vfat`). 100-cycle write + `fsync` + `chmod` + `rename` + dir-`fsync` + `unlink` stress test passed (`EXT4_JBD2_STRESS_PASS 100 cycles in 0.01s`, `0` Oops/hangs).
  - **Display / DECON / panel**: `/dev/dri/{card0,card1,renderD128}` present; `DSI-1` `1440x3040 @ 60.000000 Hz`, `Transform: normal`, `Scale: 3.000000`; `s10-panel` brightness `57/255`; `org.gnome.Mutter.DisplayConfig` `PowerSaveMode` `3 -> 0 -> 3 -> 0` DPMS cycle restored `Enabled: yes` and `bl_power=0` with `0` DECON/panel wake errors.
  - **Touch**: `s6sy761` (`/dev/input/event1`, `seat0`) registered with `touch` capability in `libinput`.
  - **Rotation / SSP IIO**: `ssp-bcm477x-accel` (`iio:device9`) `in_mount_matrix` = `1, 0, 0; 0, -1, 0; 0, 0, -1`; `iio-sensor-proxy` reports `HasAccelerometer = true`, `AccelerometerOrientation = 'normal'`, `AccelerometerTilt = 'tilted-up'`.
  - **Wi-Fi**: `wlp1s0:wifi:connected`; `beyond2lte-wifi-watchdog --status` reports `beyond2lte_dt=yes`, `nm_conf=configured`, `iface_operstate=up` (`beyond2lte-wifi-watchdog.service` `active`); `nmcli dev wifi list --rescan yes` succeeded (`WIFI_RESCAN_OK`); `ping -c 10 -i 0.2 1.1.1.1` passed `10/10` (`0%` packet loss, `12.513 ms` avg).
  - **Bluetooth**: `s10-bt-health` reported `status=healthy`, `exit_code=0`, `powered=yes`, `pairable=yes`, `bdaddr_class=valid-unicast-global`, `matches_target=yes`, `powered_flips=0`.
  - **GPU**: `18500000.gpu` bound to `panfrost` (`1.7.0`); `1a100000.memory-controller` bound to `exynos9820-mif-devfreq`; `exynos9820-g3d-pd` dynamic PM power-off/wake cycles verified in `dmesg`; `debian-s10-gpu-probe` (`Mali-G76 (Panfrost)`, Mesa `25.0.7`) passed under `EGL_PLATFORM=wayland` (`STATUS=PASS`, `8.337 ms`) and `EGL_PLATFORM=surfaceless` (`STATUS=PASS`, `8.623 ms`).
  - **USB**: `10c00000.usb` bound to `dwc3`, `typec/port0` reports `power_role=source [sink]`, `data_role=host [device]`, UDC `10c00000.usb` bound to gadget `g1`, `usb0` interface present.
  - **Camera (`libcamera` SoftISP)**: `/usr/local/bin/cam -l` enumerated all 5 sensors (`s5k2l4`, `s5k3p9`, `s5k3j1`, `s5k3m3`, `s5k4ha`); `cam -c 1..5 -s width=1280,height=720` streamed `ABGR8888` frames on all 5 sensors (`10–60 fps`).
  - **JPEG / SMFC**: `s10-smfc-test /dev/video4` passed (`SMFC_TEST_PASS`: `YUYV 640x480 x20` enc `3.68 ms/frame`, dec `0.87 ms`, `NV12M 1280x720` enc `16049` B + dec).
  - **MFC (`s5p-mfc`)**: `s10-mfc-test /dev/video2 /dev/video5` passed all 7 tests (`H264`/`HEVC` `128x128`, `1920x1080`, `3840x2160` enc+dec + `[H264 320x240 eos-empty-dst] V4L2_BUF_FLAG_LAST OK`), and GStreamer `v4l2h264enc ! h264parse ! fakesink` reached `EOS`.
  - **GNSS**: `s10-sensorhub`, `s10-gnss-gpsd`, and `s10-gnss-geoclue` all `active`; `/run/gps-share.sock` delivered `10` NMEA lines (`$GPGGA...`).
  - **Modem**: `s10-cp-bringup` and `ModemManager` `active`; `mmcli -L` lists `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`.
  - **Kernel & panel errors**: `dmesg -l err,crit,alert,emerg` count `0` across boot and all subsystem tests (`0` Oops/panic/DECON/panel wake errors).

### Post-replay follow-up fixes on `rebase-7.3.8` / `main` (`#359`–`#364`)
- **`#359` (`7.3.8-g67db2e5377b1`, merged at `6e417a0dbacae`)**:
  - `drm/tiny: exynos9820-decon`: added `drm_plane_create_blend_mode_property(&priv->pipe.plane, BIT(DRM_MODE_BLEND_PIXEL_NONE) | BIT(DRM_MODE_BLEND_PREMULTI))` (`0` Linux 7.3 `[PLANE:36:plane-0] ... blend mode not setup` warnings).
  - `wifi: brcmfmac`: completed active escan cleanly on firmware-initiated `BRCMF_E_STATUS_ABORT` (`0` `brcmf_escan_timeout` errors across `nmcli dev wifi list --rescan yes` and `iw dev wlp1s0 scan`).
  - `tools/s10-modem/boot/s10-cp-boot.c`: stripped trailing whitespace before empty-write check (`0` `s10cp: '' -> -22` boot errors) and moved runtime `irq`/`ul` logs to `pr_debug` (`0` `s10cp: 'irq 0x81' -> 0` `dmesg` spam lines).
- **`#360` (`7.3.8-g1c218e6a44d9`, merged at `aea925228a407`)**:
  - `arm64: defconfig: beyond2lte`: enabled `CONFIG_NF_TABLES_NETDEV=y`, `CONFIG_NFT_MASQ=y`, `CONFIG_NFT_REDIR=y`, `CONFIG_NFT_NAT=y`, `CONFIG_NFT_COMPAT=y` (NetworkManager `ipv4.method=shared` `nft` NAT/masquerade rules loaded cleanly) and `CONFIG_DMABUF_HEAPS=y`, `CONFIG_DMABUF_HEAPS_SYSTEM=y`, `CONFIG_DMABUF_HEAPS_CMA=y` (non-seat `video` group `libcamera` SoftISP `/dev/dma_heap/system` capture at `30.10 fps` with `0` `DmaBufAllocator` errors).
- **`#361` (`7.3.8-g3c7ceafd1ee7`, merged at `cb2f7946f92fd`)**:
  - Enabled `CONFIG_NF_CONNTRACK_SIP=y` (auto-selecting `CONFIG_NF_NAT_SIP=y`, listed in `modules.builtin`) in `beyond2lte_defconfig`; verified on `mb007` with NetworkManager `ipv4.method=shared` on a temporary `veth` pair (`table ip nm-shared-veth-nm-a` `nat_postrouting` + `masquerade` loaded, `0` `nf_nat_sip` / `modprobe` / `firewall: nft` errors in `journalctl -u NetworkManager`).
- **`CONFIG_CRYPTO_ZSTD` / `CONFIG_USB_NET_RNDIS_HOST` (`#362`, `7.3.8-g709a3e1ee503`, merged at `c696f786ec0c2`)**:
  - Enabled `CONFIG_CRYPTO_ZSTD=y` and `CONFIG_USB_NET_RNDIS_HOST=y` (both built-in in `modules.builtin`: `kernel/crypto/zstd.ko`, `kernel/drivers/net/usb/rndis_host.ko`) in `beyond2lte_defconfig`; verified cold-boot `/dev/zram0` `zstd` swap (`4194300` KiB, `0` `modprobe "crypto-zstd" failed` or `dev-zram0.swap` errors) and `modprobe -v crypto-zstd` / `rndis_host` exit `0` with `dmesg -l err,crit,alert,emerg` empty.
- **`wifi: brcmfmac` AP-to-STA teardown & unmapped IF events (`7.3.8-g5826b91b0643`, commit `5826b91b06437`)**:
  - Moved `brcmf_vif_clear_mgmt_ies(ifp->vif)` before `BRCMF_C_SET_SSID` / `BRCMF_C_DOWN` / `BRCMF_C_SET_AP 0` in `brcmf_cfg80211_stop_ap()` (`drivers/net/wireless/broadcom/brcm80211/brcmfmac/cfg80211.c`), downgraded expected `BRCMF_SCAN_STATUS_SUPPRESS` `-EAGAIN` logs to `brcmf_dbg(SCAN, ...)`, and guarded `brcmf_fweh_call_event_handler()` with `if (ifp)` in `brcmf_fweh_handle_if_event()` (`drivers/net/wireless/broadcom/brcm80211/brcmfmac/fweh.c`).
  - Measured on `mb007` (`7.3.8-g5826b91b0643`): `Phosh Hotspot` (`STA -> AP -> STA`) activated `wlp1s0` `type AP` (`channel 11`, `10.42.0.1/24`, `table ip nm-shared-wlp1s0` `masquerade`), restored STA `type managed` (`channel 13`), `nmcli dev wifi list --rescan yes` (`52` lines) & `iw dev wlp1s0 scan` (`57` BSSs), `ping -c 4 1.1.1.1` (`0%` loss), and `dmesg -l err,crit,alert,emerg` remained completely empty (`0` `no interface object`, `0` `vndr ie set error : -52`, `0` `Scanning suppressed` errors).
- **`media: s5p-mfc` VP8/HEVC header & encoder buffer fixes (`#364`, `7.3.8-g2dacf38ad443`, merged at `41675be1f830`)**:
  - Disabled firmware IVF header insertion on VP8 encode (`S5P_FIMV_E_VP8_OPT_IVF_HEADER_DISABLE_V7`), dropped stale `head_processed = 1` on VP8 decode, skipped completing 0-byte capture buffers in `enc_post_seq_start()` when `strm_size == 0` under `V4L2_MPEG_VIDEO_HEADER_MODE_SEPARATE`, consumed header buffers on `HEVC_DEC` / `MPEG4_DEC` `SEQ_START`, and enforced a minimum encoder capture buffer size.
  - Measured on `mb007` (`7.3.8-g2dacf38ad443`, promoted to `/boot/loader/entries/debian-s10.conf`): `s10-mfc-test` passed `10/10` (including `VP8 320x240` `4/4`), GStreamer `v4l2vp8enc ! v4l2vp8dec ! fakesink`, `v4l2h264enc ! h264parse ! v4l2h264dec ! fakesink`, and `pipewiresrc ! videoconvert ! v4l2vp8enc ! webmmux` + `matroskademux ! v4l2vp8dec ! fakesink` passed, `showtime` (`48.1-1`) played both `.webm` (`v4l2vp8dec`) and `.mkv` (`v4l2h264dec`) cleanly, and `Snapshot` (`48.0.1`) recorded a `91K` `.webm` video (decoded back via `v4l2vp8dec` and played in `showtime`) with `0` `s5p_mfc_handle_error: 00000022` and `0` `dmesg -l err,crit,alert,emerg` entries.
  - `#44` `182.5 s` combined load soak on `7.3.8-g2dacf38ad443`: `8/8` pinned CPU+RAM workers (`89,600` `zlib`+`sha256` iterations, `0` errors), `2/2` `ext4`+`tmpfs` `fsync` workers (`3,513` cycles, `sda_writes=+40,602`, `+14,277.2 MiB`), `25/25` `Mali-G76 (Panfrost)` probes, `25/25` `s10-mfc-test` (`250` pipelines), and `25/25` `s10-smfc-test` JPEG runs passed with `new_dmesg=0`, `errs=0`, and `tz0_5=[29.5, 72.0, 69.0, 69.0, 67.0, 69.0] °C`.

### Shared-change check for beyond1lte (#354)
- `exynos9820-beyond1lte.dtb` (`67,041` B) built cleanly (`0` errors/warnings) from the same `v7.3.8` rebased tree; `arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts`, `drivers/video/backlight/s6e3ha9_beyond1_bl.c`, and `Documentation/beyond1lte/` have zero diff against `main-7.2` (`exynos9820.dtsi` `ap2apm_mailbox` -> `samsung,exynos850-mbox` is the sole shared DT change, and `brcmfmac` AP/STA teardown fixes in `#363` are shared driver code).
- Physical hardware boot/measurement on Galaxy S10 (`SM-G973F`, `beyond1lte`) is blocked because no `beyond1lte` device is attached or accessible from this build/test host (`mb007` is `beyond2lte`).

### Promotion and rollback (#355)
- Preserved the previous Linux `7.2-rc2` `main` tip (`3f011ec44fdc80`, on top of `5c6bea654866` `media: s5p-mfc` `#349`) as branch `main-7.2`.
- Promoted `rebase-7.3.8` to `main` through PR `#358` (no force-push) after verifying `7.3.8-g709a3e1ee503` and `7.3.8-g5826b91b0643` on `mb007` (`beyond2lte`).
- Updated `mb007` `/boot/loader/entries/debian-s10.conf` to measured `7.3.8-g5826b91b0643`, retained `/boot/loader/entries/debian-s10-prev-fa6dfc041760.conf` (`7.2.0-rc2-gfa6dfc041760`) as the rollback boot entry, and left `safemode.conf` untouched.
