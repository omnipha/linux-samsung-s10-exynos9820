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
  - Added `--ae` / `--auto-exposure`, `--target-luma N`, `--vblank N`, and `--bin N`.
  - Fixed `SGRBG10` green-channel indexing in both `s10-ae.c` and `s10-focus-sweep.c`:
    even rows are `G R G R`, so `G0` sits at `(even y, even x)` (`x0 + 2`), not
    `(even y, odd x)` (`x0 + 3`, which sampled red sites).
  - With `--bin N` (`N > 1`), averages `N x N` same-channel `G0` sites into a
    binned grid before computing central-ROI Laplacian variance and Tenengrad,
    suppressing per-pixel shot/read noise that otherwise dominates `bin=1`
    Laplacian variance. Also reports `norm_lap = lap_var / (mean - 64.0)^2` and
    `norm_ratio` to separate optical contrast change from global mean luma
    falloff across focus travel.
  - Sweeps `V4L2_CID_FOCUS_ABSOLUTE` across `[--min, --max]` by `--step`, computes
    central-ROI green-channel mean luma, Laplacian variance, optional normalized
    Laplacian variance, and Tenengrad gradient energy, and optionally writes the
    sharpest frame via `--out-best FILE`.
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

Verified on `mb013` (`beyond1lte`, kernel `7.2.0-rc2-g21064750447e`):

- **Probe & media subdevs**:
  - `ak7374 7-000c: product id register 0xf3 = 0x0e` on `/dev/v4l-subdev4`.
  - `s5k-cis 5-0010: s5k2l4: model 0x20c4 revision 0xa102` (streaming readback on `/dev/i2c-5` `0x10`: `0x0000=0x20c4`, `0x0002=0xa102`, `0x0100=0x0103`, `0x0202=0x6290`, `0x0204=0x0200`, `0x020e=0x0100`, `0x0340=0x62c0`, `0x0342=0x0590`).
- **Regmap readback (`/sys/kernel/debug/regmap/`)**:
  - Opening `/dev/v4l-subdev4` enables `s2mpb02_ldo14` (`3300 mV`) in `4-0059` (`0x2b: 0x6c -> 0xec`) and `s2mpb03_ldo3` (`1800 mV`) in `3-0056` (`0x05=0xac`).
  - During `s5k2l4` streaming, all six `s2mpb03` (`3-0056`) rails are enabled (`0x03=0x9c`, `0x04=0xa0`, `0x05=0xac`, `0x06=0x9a`, `0x07=0x98`, `0x08=0xa8`: `1.05 V`, `1.10 V`, `1.80 V`, `1.025 V`, `2.40 V`, `2.80 V`).
  - `s2mpb02` (`4-0059`) flash/torch registers:
    - Idle: `0x12=0x33`, `0x14=0xf2`, `0x15=0x3f`
    - `white:torch=10`: `0x12=0xf3` (`PB02_FLED_TORCH_ON = 0xc0`), `0x14=0xfc`, `0x15=0x3f`
    - `s2mpb02:strobe=1`: `0x12=0xb3` (`PB02_FLED_FLASH_ON = 0x80`), `0x14=0xcc`, `0x15=0x7f`
- **Front-camera torch optical proof (`s5k3j1`, `6-0010`, `1824x1368`, `exposure=1427`, `gain=512`)**:
  - `white:torch=0`: `mean=63.641`, `max=304`, `>70: 0.565%`
  - `white:torch=1`: `mean=65.281`, `max=378`, `>70: 5.374%`
  - `white:torch=5`: `mean=68.749`, `max=519`, `>70: 17.079%`
  - `white:torch=10`: `mean=73.601`, `max=639`, `>70: 37.894%` (spatial hotspot `101.26` vs `66.49`)
  - `s2mpb02:strobe=1`: `mean=103.315`, `max=1023`, `>70: 86.565%`
- **AK7374 live `/dev/i2c-7` (`0x0c`) position readback (`V4L2_CID_FOCUS_ABSOLUTE`)**:
  - `0` -> `reg00=0x00 reg01=0x00 reg02=0x00 id=0x0e decoded=0`
  - `120` -> `reg00=0x3c reg01=0x00 reg02=0x00 id=0x0e decoded=120`
  - `256` -> `reg00=0x80 reg01=0x00 reg02=0x00 id=0x0e decoded=256`
  - `384` -> `reg00=0xc0 reg01=0x00 reg02=0x00 id=0x0e decoded=384`
  - `511` -> `reg00=0xff reg01=0x80 reg02=0x00 id=0x0e decoded=511`
- **Rear optical sharpness peak status (supersedes Dec 5 occlusion diagnosis)**:
  - The Dec 5 observation (`ratio=1.0196` at unbinned `bin=1`, `laplacian_var` `282.4..287.9`)
    is superseded by the torch-lit `7.3.8-g0860dabd419c` measurements in section 5 below.

---

## 5. Torch-Lit Green-Channel Binned Focus Sweep (`measured`, `7.3.8-g0860dabd419c`)

Measured on `mb013` (`beyond1lte`, kernel `7.3.8-g0860dabd419c`) with `s5k2l4`
(`/dev/v4l-subdev3`), `ak7374` (`/dev/v4l-subdev4`, `min=0 max=511 step=1 default=120`),
and fixed manual settings:

`--torch 10 --vblank 64023 --exposure 64000 --gain 512 --coarse-step 32 --fine-step 8 --fine-radius 48 --settle-ms 50`

- Pre-reboot `boot_id`: `1ba5c11c-7e81-47cf-82c9-db7bc895cf1e`
- Post-reboot `boot_id`: `1de669cc-70ce-47a2-b8f2-577f0808eb45`

### Green-channel fix and binning rationale

- `SGRBG10` even rows are `G R G R`; `s10-ae.c` and `s10-focus-sweep.c` previously
  started at `x0 + 3` (`odd x`, red channel) and now start at `x0 + 2` (`even x`, `G0`).
- Spatial `32x32` `G0` binning averages `1024` same-channel pixels per cell (`31x23` grid
  at `2016x1512`), suppressing pixel-level shot/read noise that swamps `bin=1`
  Laplacian variance (`~3468..4706` unbinned vs `~17.4..47.9` binned).
- Mean luma decreases monotonically with focus travel (`426.8->354.1` pre,
  `450.4->373.9` post). `norm_lap = lap_var / max(mean - 64.0, 1.0)^2` removes
  pure global brightness scaling; `norm_ratio` stays `>= 1.55` on every `bin=32`
  coarse sweep.

### Pre-reboot and post-reboot sweep results

| Run | `bin` | Coarse `best_pos` | Coarse `best_lap` | Coarse `min_lap` | Coarse `ratio` | Coarse `norm_ratio` | Fine window | Fine `best_pos` | Fine `best_lap` | Fine `min_lap` | Fine `ratio` | Fine `norm_ratio` |
|---|---:|---:|---:|---:|---:|---:|---|---:|---:|---:|---:|---:|
| pre #1 | 32 | 0 | 45.424 | 18.085 | 2.5117 | 1.6465 | `[0, 48]` | 8 | 44.509 | 39.960 | 1.1138 | 1.0949 |
| pre #2 | 32 | 32 | 41.936 | 17.445 | 2.4039 | 1.5560 | `[0, 80]` | 0 | 44.839 | 37.108 | 1.2083 | 1.1419 |
| pre #3 | 32 | 0 | 44.048 | 17.614 | 2.5007 | 1.6525 | `[0, 48]` | 8 | 41.033 | 37.948 | 1.0813 | 1.0415 |
| pre baseline | 1 | 0 | 4345.193 | 3467.619 | 1.2531 | n/a | `[0, 48]` | 8 | 4329.519 | 4237.942 | 1.0216 | n/a |
| post #1 | 32 | 0 | 45.067 | 18.252 | 2.4692 | 1.6199 | `[0, 48]` | 0 | 47.930 | 42.345 | 1.1319 | 1.1037 |
| post baseline | 1 | 0 | 4705.628 | 3742.962 | 1.2572 | n/a | `[0, 48]` | 32 | 4676.933 | 4582.665 | 1.0206 | n/a |

- **Coarse `bin=32`**: passes `ratio >= 1.5` in all 3 pre-reboot runs (`2.4039..2.5117`,
  `norm_ratio 1.5560..1.6525`) and post-reboot (`2.4692`, `norm_ratio 1.6199`), peak at
  `pos=0..32` (infinity end).
- **Fine `bin=32`**: does **not** meet `ratio >= 1.5` (`1.0813..1.2083` pre, `1.1319` post;
  `norm_ratio 1.0415..1.1419` pre, `1.1037` post) over the narrow window around the peak.
- **Unbinned `bin=1` baseline**: coarse `ratio=1.2531` (pre) / `1.2572` (post), fine
  `ratio=1.0216` (pre) / `1.0206` (post), below `1.5` due to pixel-level noise floor.
- `white:torch` restored to `0` after sweep exit.
