# Linux 7.3 rebase

Status: inventory completed (#350); classification (`#351`) and `v7.3.8` replay (`#352`) pending. `main` stays on Linux `7.2-rc2` until a rebased kernel boots and is measured.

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
| Inventory | #350 | all S10 | In progress |
| Drop upstream duplicates | #351 | all S10 | Pending |
| Replay onto v7.3.8 | #352 | all S10 | Pending |
| Boot and measure | #353 | beyond2lte | Pending |
| Verify shared result | #354 | beyond1lte | Pending |
| Promote and document rollback | #355 | all S10 | Pending |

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
