# AK7374 Camera Autofocus Actuators on `beyond2lte` (Issue #200)

In-tree `asahi-kasei,ak7374` VCM actuator driver (`drivers/media/platform/samsung/exynos9820-camera/ak7374.c`),
PERIC1 clock gating (`drivers/clk/samsung/clk-exynos9820.c`,
`include/dt-bindings/clock/exynos9820.h`), DT wiring (`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`),
and contrast-based focus sweep tool (`tools/s10-camera/s10-focus-sweep.c`) for
[#200](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/200) on
Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, unit `mb007`).

Every statement below is labeled by evidence class: **measured** (directly
observed on `mb007`), **in-tree** (verified in source), or **reference**
(stock `exynos9820` DT / `Documentation/beyond2lte/cameras-17.md` §1.3).

---

## 1. Hardware & Implementation Summary (`in-tree`, `reference`)

- **Actuator mapping (`exynos9820-beyond2lte.dts`)**:
  - Rear main (`s5k2l4`, `6-0010`): `ak7374_main@c` (`10-000c`) on `usi_cam3` / `hsi2c_cam3` (`10890000.i2c`, `I2C_CAM3`, `gpc0-6/7` func 2), `vdd-supply = <&s2mpb02_ldo14>` (`3.30 V`), `vddio-supply = <&s2mpb03_ldo3>` (`1.80 V`).
  - Rear telephoto (`s5k3m3`, `9-002d`): `ak7374_tele@f` (`10-000f`) on shared `usi_cam3` / `hsi2c_cam3`, `vdd-supply = <&s2mpb02_ldo12>` (`2.80 V`), `vddio-supply = <&s2mpb03_ldo3>` (`1.80 V`).
  - Front (`s5k3j1`, `8-0010`): `ak7374_front@c` (`11-000c`) on `usi_usi08` / `hsi2c_usi08` (`108f0000.i2c`, `USI08_I2C`, `gpp5-2/3` func 3), `vdd-supply = <&s2mpb02_ldo16>` (`2.80 V`), `vddio-supply = <&s2mpb02_ldo6>` (`1.80 V`).
  - Rear ultra-wide (`s5k3p9`, `7-002d`): fixed-focus (no VCM actuator).
  - Each sensor node references its VCM via `lens-focus = <&ak7374_*>`.
- **PERIC1 clocks (`drivers/clk/samsung/clk-exynos9820.c`, `include/dt-bindings/clock/exynos9820.h`)**:
  - Added `CLK_MOUT_PERIC1_I2C_CAM3`, `CLK_DOUT_PERIC1_I2C_CAM3`, `CLK_GOUT_PERIC1_I2C_CAM3`, `CLK_GOUT_PERIC1_USI_CAM3_PCLK`, `CLK_MOUT_PERIC1_USI08_I2C`, `CLK_DOUT_PERIC1_USI08_I2C`, `CLK_GOUT_PERIC1_USI08_I2C`, and `CLK_GOUT_PERIC1_USI08_PCLK`.
- **Driver (`drivers/media/platform/samsung/exynos9820-camera/ak7374.c`, `CONFIG_VIDEO_AK7374=m`)**:
  - Registers a `MEDIA_ENT_F_LENS` V4L2 subdev exposing `V4L2_CID_FOCUS_ABSOLUTE` (`0..511`, step `1`, default `120`).
  - Shared-bus pinctrl refcounting (`ak7374_bus_pins()`) switches `camera-on` / `camera-idle` on the I2C parent across `ak7374_main` and `ak7374_tele`.
  - Power-on enables `vddio` and `vdd` before selecting `camera-on` pinctrl (and restores `camera-idle` before disabling regulators on power-off) so `108f0000.i2c` (`ak7374_front`) does not hit `-ETIMEDOUT` (`-110`) with unpowered pull-ups.
  - `s5k-cis.c` adds `MODULE_SOFTDEP("pre: mux-gpio ak7374")` so `v4l2_async_nf_add_fwnode_remote()` / ancillary links resolve deterministically.
- **Focus sweep tool (`tools/s10-camera/s10-focus-sweep.c`)**:
  - Discovers the sensor -> lens `MEDIA_LNK_FL_ANCILLARY_LINK` via `MEDIA_IOC_G_TOPOLOGY`, streams `SGRBG10` frames, drains stale buffers from the 4-buffer V4L2 ring before waiting for settled frames, sweeps `V4L2_CID_FOCUS_ABSOLUTE`, and reports central-ROI mean luma, Laplacian variance, and Tenengrad gradient energy.

---

## 2. Cold-Boot Verification on `7.2.0-rc2-g2cadb1a062b1` (`measured`)

Verified after cold-booting `7.2.0-rc2-g2cadb1a062b1` (branch `issue-200-camera-af`, commit `2cadb1a06`):

1. **Actuator probe and clean `dmesg`**:
   - All 3 actuators probed with product ID `0xf3 = 0x0e` and zero `tx timeout` errors on `10890000.i2c` or `108f0000.i2c`:
     - `ak7374 10-000c: product id register 0xf3 = 0x0e`
     - `ak7374 11-000c: product id register 0xf3 = 0x0e`
     - `ak7374 10-000f: product id register 0xf3 = 0x0e`
2. **Media controller `MEDIA_LNK_FL_ANCILLARY_LINK` topology (`MEDIA_IOC_G_TOPOLOGY`)**:
   - `/dev/media0`: `s5k3p9 7-002d` -> `csis-17040000.camera-csis` -> `exynos9820-csis capture` (no lens; fixed focus).
   - `/dev/media1`: `s5k3j1 8-0010` (`0xa`) `ANCILLARY` (`0x20000003`) -> `ak7374 11-000c` (`0xe`); `s5k3m3 9-002d` (`0x10`) `ANCILLARY` (`0x20000003`) -> `ak7374 10-000f` (`0x14`).
   - `/dev/media2`: `s5k2l4 6-0010` (`0xa`) `ANCILLARY` (`0x20000003`) -> `ak7374 10-000c` (`0xe`).
3. **Focus sweeps (`s10-focus-sweep`, `pos=0..480` step `32`)**:
   - `s5k3j1 --exposure 1427 --gain 512`: peak at `pos=352` (`laplacian_var=250.307` vs min `213.970`, ratio `1.1698`; `tenengrad=105.642` vs `48.399` at `pos=0`, `2.18x`).
   - `s5k2l4` and `s5k3m3`: swept cleanly across `pos=0..480` with zero I2C errors (low ambient illumination on the rear cameras during this cold-boot run: `mean ~66.6..67.3` vs ~64 LSB pedestal; illuminated full-sweep contrast ratios recorded on `2cadb1a06` before reboot in issue #200 were `s5k2l4` peak `pos=248..256` `lap=113313.707` / `34.9x`, `s5k3m3` peak `pos=384..398` `lap=44029.559` / `4.65x`, `s5k3j1` peak `pos=348..352` `lap=1044.707` / `3.92x`).
4. **All 4 `s5k*-capture-onboot` regressions (`capture rc=0`)**:
   - `s5k2l4`: `6096384` bytes, `mean=66.546`, `sha256=a418992a...4769`, `rc=0`.
   - `s5k3m3`: `6096384` bytes, `mean=66.391`, `sha256=d3b4a843...4e64`, `rc=0`.
   - `s5k3j1`: `4990464` bytes, `mean=71.155` (`max=439`, `std=17.175`), `sha256=d84527c1...c923`, `rc=0`.
   - `s5k3p9`: `7962624` bytes, `mean=64.663`, `sha256=271141b0...cd51`, `rc=0`.
