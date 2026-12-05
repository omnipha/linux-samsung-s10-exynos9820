# Rear Camera Autofocus (AK7374 VCM) on `beyond1lte` (Issue #193)

Rear main camera (`s5k2l4`, `5-0010` on `hsi2c_cam0`) autofocus bring-up on the
Samsung Galaxy S10 (`SM-G973F`, `beyond1lte`, device `mb013`) for
[#193](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/193).

Every claim below is labeled by evidence class: **stock** (extracted from
`mb013`'s stock `/dev/sda12` DTB and `/dev/sda13` DTBO partitions), **in-tree**
(verified in kernel/userspace source), or **measured** (observed on `mb013`).

---

## 1. Stock DTB/DTBO Identification (`stock`)

Verified on `mb013` across `/dev/sda12` (`dtb.img.0`, SHA-256
`6d2d4dae723f3e763ba5ca5a0accfdce79485d133b86a27394b0846ec9a0ad06`) and all
9 `SAMSUNG BEYOND1LTE EUR OPEN` overlays in `/dev/sda13` (revisions `17`–`24`
and `26`; `dtbo.img.8` rev `26` SHA-256
`9f166b77f1e371ad45e16deb45ffd7924e04f210b7bda291a42b878b149f8c98`):

- **Actuator IC**: `samsung,exynos5-fimc-is-actuator-ak737x` (`product_name = 0x12`,
  `vendor_product_id = <0xf3 0x0e>` -> Asahi Kasei **AK7374**, product ID `0x0e`
  at register `0xf3`; `vendor_first_pos = 0x78` (`120`), `vendor_first_delay = 0x7d0`
  (`2000 us`), `vendor_use_sleep_mode`).
- **I2C bus & address**: `fragment@21` (rev 19–26) / `fragment@20` (rev 17–18)
  targeting `hsi2c_3` (`/hsi2c@10890000`, `usi_i2c_cam_3` at `0x10821014`,
  `pinctrl` `hsi2c3_bus` on `gpc0-6` / `gpc0-7` function `2`), `reg = <0x0c>`
  (`fimc-is-actuator@0C`, `id = 0` for rear main `s5k2l4`).
  (`fimc-is-actuator@0F` at `0x0f` on the same bus is `id = 2` for rear tele `s5k3m3`.)
- **Supply regulators**:
  - `s2mpb02-ldo14` (`VDDAF_COMMON_CAM`, `3300000` uV / `3.30 V`) -> `vdd-supply`
  - `s2mpb03-ldo3` (`VDDIO_1.8V_CAM`, `1800000` uV / `1.80 V`) -> `vddio-supply`
- **Enable GPIO**: None. The AK7374 VCM powers up via `vdd-supply` and `vddio-supply`
  and requires ~10 ms stabilization before responding on I2C (`gpio_ois_reset = <&gpg0 6 1>`
  on `fimc-is_sensor_2l4@20` belongs to the OIS/MCU, not the VCM).

---

## 2. Device Tree & Driver (`in-tree`)

- **Device tree (`arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts`)**:
  - `&pinctrl_peric1`: added `s10_rear_af_i2c_idle` (`gpc0-6`, `gpc0-7` input, pull-none)
    and `s10_rear_af_i2c_active` (`gpc0-6`, `gpc0-7` func 2, pull-none, `EXYNOS7_PIN_DRV_LV1`).
  - `&s2mpb02`: added `s2mpb02_ldo14` (`VDDAF_COMMON_CAM`, `3300000` uV).
  - `&soc`: added `usi_cam3: usi@108900c0` (`CLK_GOUT_PERIC1_I2C_CAM3_PCLK`,
    `CLK_GOUT_PERIC1_I2C_CAM3_IPCLK`, `samsung,sysreg = <&sysreg_peric1 0x1014>`).
  - `&usi_cam3`: enabled `hsi2c_cam3: i2c@10890000` (`GIC_SPI 413`, `100 kHz`,
    `default` / `camera-on` pinctrl) with child `ak7374_main: actuator@c`
    (`compatible = "asahi-kasei,ak7374"`, `reg = <0x0c>`,
    `vdd-supply = <&s2mpb02_ldo14>`, `vddio-supply = <&s2mpb03_ldo3>`).
  - `&s5k2l4`: linked `lens-focus = <&ak7374_main>;`.
- **Driver (`drivers/media/platform/samsung/exynos9820-camera/ak7374.c`, `CONFIG_VIDEO_AK7374=m`)**:
  - Registers a `MEDIA_ENT_F_LENS` V4L2 subdev exposing `V4L2_CID_FOCUS_ABSOLUTE`
    (`0..511`, step `1`, default `120`; `0` = infinity, `511` = macro).
  - `pm_runtime` power-on enables `vddio` (`s2mpb03_ldo3`), `vdd` (`s2mpb02_ldo14`),
    switches `10890000.i2c` pins to `camera-on`, waits 10 ms, reads `0xf3` (`0x0e`),
    writes the initial position (`0x00`/`0x01`), and enters active mode (`0x02 = 0x00`).
  - `s5k-cis` registers the `MEDIA_LNK_FL_ANCILLARY_LINK` from `s5k2l4` to `ak7374`
    via `v4l2_async_register_subdev_sensor()`.

---

## 3. Userspace Focus Sweep & Simple Auto-Exposure (`in-tree`)

- **`tools/s10-camera/s10-ae.c` & `s10-ae.h`**:
  - Shared V4L2/media-controller discovery (`s10_find_v4l_dev`, `s10_find_media_dev`,
    `s10_find_lens_dev`), settled-frame ring drain (`s10_grab_settled_frame`),
    central-ROI green-channel luma/saturation measurement (`s10_measure_roi_luma`),
    and iterative proportional auto-exposure (`s10_run_auto_exposure`).
  - AE targets a configurable 10-bit ROI mean luma (default `320`, subtracting the
    ~64 LSB black pedestal), backs off on clipping (`sat_pct >= 10%`), and prefers
    adjusting `V4L2_CID_EXPOSURE` before raising `V4L2_CID_ANALOGUE_GAIN` above `128`.
- **`tools/s10-camera/s10-focus-sweep.c` (`s10-focus-sweep`)**:
  - Added `--ae` / `--auto-exposure`, `--target-luma N`, and `--vblank N`.
  - Sweeps `V4L2_CID_FOCUS_ABSOLUTE` across `[--min, --max]` by `--step`, computes
    central-ROI green-channel mean luma, Laplacian variance, and Tenengrad gradient
    energy, and optionally writes the sharpest frame via `--out-best FILE`.
- **`tools/s10-camera/s5k2l4-capture.c` (`s5k2l4-capture`)**:
  - Added `--ae` / `--auto-exposure`, `--target-luma N`, `--focus N`, and `--settle-ms N`
    so raw captures (including full-res `4032x3024` with `cma=256M`) can run AE and
    hold the AK7374 lens subdev powered at a chosen focus position.
- **`Documentation/beyond1lte/beyond1lte-focus-sweep`**:
  - End-to-end script that loads camera modules, optionally drives `white:torch`
    (restored on exit), runs coarse-to-fine contrast-based focus sweep with AE,
    and optionally captures a focused raw SGRBG10 frame (`2016x1512` or `4032x3024`).

Build and install the userspace tools:

```sh
make -C tools/s10-camera all
sudo install -m 755 tools/s10-camera/s5k2l4-capture \
  tools/s10-camera/s10-focus-sweep \
  Documentation/beyond1lte/beyond1lte-focus-sweep /usr/local/bin/
```

---

## 4. Cold-Boot Verification (`measured`)

_Pending post-reboot measurement on `mb013`._
