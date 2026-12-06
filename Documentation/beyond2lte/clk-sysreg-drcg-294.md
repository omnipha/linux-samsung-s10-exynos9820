# Galaxy S10+ (`beyond2lte`) Sysreg DRCG Guard in `samsung_en_dyn_root_clk_gating()` (Issue #294)

This note documents skipping the `samsung,sysreg` lookup and DRCG/memclk register writes in `samsung_en_dyn_root_clk_gating()` when neither `drcg_offset` nor `memclk_offset` is configured on the CMU (issue `#294`).

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Change (`in-tree`)

- **`drivers/clk/samsung/clk.c`**:
  - `cmu_top` (`1a240000.clock-controller`) and `cmu_fsys0a` (`10a00000.clock-controller`) in `drivers/clk/samsung/clk-exynos9820.c` set `.auto_clock_gate = true` and `.option_offset` (so `exynos_arm64_init_clocks()` enables controller auto clock gating), while leaving `.drcg_offset = 0` and `.memclk_offset = 0` and having no `samsung,sysreg` property in `arch/arm64/boot/dts/exynos/exynos9820.dtsi`.
  - Updated `samsung_en_dyn_root_clk_gating()` to return early when `!ctx->auto_clock_gate || (!ctx->drcg_offset && !ctx->memclk_offset)`.
  - Guarded `regmap_write(ctx->sysreg, ctx->drcg_offset, DRCG_EN_MSK)` with `if (ctx->drcg_offset)` to match the existing `if (ctx->memclk_offset)` guard, preventing a write to offset `0` if a `samsung,sysreg` phandle were present without `drcg_offset`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-g052cad0e4ccf`) (`measured`)

Booted cleanly on `7.2.0-rc2-g052cad0e4ccf` (`tainted=4100`, `0` Oops/BUG/WARNING/Call Trace/cut here/Kernel panic in `journalctl -k -b 0`, `/sys/fs/pstore` empty):

- **Zero spurious CMU sysreg warnings**:
  - `journalctl -k -b 0` has `0` occurrences of `Unable to get CMU sysreg` (previously 2 per boot for `/soc@0/clock-controller@1a240000` and `/soc@0/clock-controller@10a00000`).
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `4/4` (`0%` packet loss, avg `5.159 ms`).
  - GPU (`s10-g3d-render 3`): `renderer: Mali-G76 MC12 (Panfrost)`, `frames: 206 elapsed: 3.01s fps: 68.5`; `/sys/class/devfreq/18500000.gpu/trans_stat` transitioned `156000000 -> 433000000 -> 156000000` (`Total transition : 2`); `G3D` power domain `off-0` after render.
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded (`nfc0`).
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`; `s2dos05-vdd1` `1600000` uV `enabled`, `s2dos05-vdd2` `1800000` uV `enabled`, `s2dos05-vdd5` `3000000` uV `enabled`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=21336`; `sx9330` `in_proximity0_raw=0`, `in_proximity1_raw=4030`; `GPIO Hall Effect Sensor` present (`input2`); `s6sy761` (`input3`).
  - Watchdog: `/sys/class/watchdog/watchdog0` `state=active`, `timeout=60` (`S3C2410 Watchdog`).
  - Hardware TRNG (`/dev/hwrng`): `dd if=/dev/hwrng of=/dev/null bs=4096 count=4` copied `16384` bytes (`90.3KB/s`).
  - `/sys/devices/soc0`: `family=Samsung Exynos`, `machine=Samsung Galaxy S10+ (SM-G975F)`, `revision=11`, `soc_id=EXYNOS9820`.
  - Audio capture (no output): `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.
  - Camera & OIS: `/usr/local/bin/s5k2l4-capture-onboot` exited `0`; `4-0051` (`s10-ois-mcu`) `hw=CDA1 fw=MA1M`.
  - Thermal zones: `12/12` zones enabled (`max170xx_battery`, `cpucl2-thermal`, `cpucl1-thermal`, `cpucl0-thermal`, `g3d-thermal`, `isp-thermal`, `ap-thermal`, `usb-thermal`, `wf-thermal`, `chg-thermal`, `wpc-thermal`, `pa-thermal`).
  - PL330 DMA (`pdma0`): `32` channels under `/sys/class/dma/`.
  - MFC (`tools/s10-mfc/s10-mfc-test`): `12/12` H.264/HEVC enc/dec pipelines passed (`rc=0`).
  - Battery (`max170xx_battery`): `cycle_count=586`, `status=Full`, `capacity=99`.
  - Crypto selftests (`/proc/crypto`): `46/46` entries `selftest : passed`, `0` `alg:` errors in `journalctl -k -b 0`.
