# S5K4HA 5th Camera Sensor (Front Depth / Sub) on `beyond2lte` (Issue #224)

In-tree driver, split 2-lane D-PHY (`0502_0003`), DT wiring, GPL-derived
register table (`firmware/samsung/s10/s5k4ha.s5k`), and capture tooling
(`tools/s10-camera/s5k4ha-capture*`) for
[#224](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/224) on
Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, unit `mb007`).

Every statement below is labeled by evidence class: **measured** (directly
observed on `mb007`), **in-tree** (verified in source), or **reference**
(LineageOS vendor GPL `fimc-is-hw-csi-v5_2.c`, `phy-exynos-mipi.c`, and
`fimc-is-cis-4ha-setA.h`).

---

## 1. Hardware & Implementation Summary (`in-tree`, `reference`)

- **Sensor (`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`, `s5k-cis.c`)**:
  - `s5k4ha: sensor@10` (`compatible = "samsung,s5k4ha"`) on `usi_usi07` /
    `hsi2c_usi07` (`108d0000.i2c`, `gpp4-6/7`), shared with rear telephoto
    `s5k3m3@2d`.
  - Model ID `0x48ab`, revision `0x0000`, native `3264x2448`, `2` data lanes,
    link frequency `488.5 MHz` (`977 Mbit/s` per lane), `has_page = false`,
    `orientation = 0` / `rotation = 90` in DT.
  - Supplies: `dvdd = <&ldo23m>`, `avdd = <&ldo24m>`, `iovdd = <&ldo25m>`,
    and `shared-io = <&s2mpb02_ldo7>` (keeps `s5k3m3` I/O powered while
    sharing `108d0000.i2c`).
  - Reset GPIO `gpg2-3` active-low; MCLK `&camera_clock_cis1` (`1a24300c`,
    shared with `s5k3j1`).
  - Modes in `s5k4ha_modes[]`: `3104x2326 @ 24 fps` (`line_length=4880`,
    `frame_length=2375`) and `768x576 @ 120 fps` (`line_length=3688`,
    `frame_length=628`).
- **CSIS4 & Split 2-Lane D-PHY (`exynos9820-csis.c`, `s10-isppre-clock.c`)**:
  - `camera_csis4: camera-csis@17090000` (`CSI_ID_E` / `CSIS3_1`), DMA at
    `0x170e0000`, SPI IRQs `330` (CSIS) / `318` (DMA), ISPPRE clocks
    (`csis=8`, `dma=4`, `mmu=5`), PMU PHY offset `0x730` bit `0`.
  - Vendor `0502_0003` split 2-lane PHY layout (`samsung,phy-split-2lane`,
    `reg <0x19163600 0x600>`): clock lane `SC_*` at `regs + 0x0500`
    (`0x19163b00`), data lanes `SD_*` (`i = 0..1`) at `regs + i * 0x100`
    (`0x19163600`, `0x19163700`), and `SD_ANA_CON2` (`+0x0010`) setting
    `RESETN_CFG_SEL` (bit `15`) and `RXDDRCLKHS_SEL` (bit `7`).
- **Firmware table & tooling**:
  - `firmware/samsung/s10/s5k4ha.s5k` (`750` B, SHA-256
    `6748c778328938f2221e6c2ed869be800153f02f72fa40ef99bc31c31cf66deb`)
    generated from GPL `fimc-is-cis-4ha-setA.h` by
    `tools/s10-camera/gen-s5k-firmware.py`.
  - Added `tools/s10-camera/s5k4ha-capture.c` and
    `tools/s10-camera/s5k4ha-capture-onboot`.

---

## 2. Cold-Boot Verification on `7.2.0-rc2-g48c85a2d0819` (`measured`)

Verified after booting `7.2.0-rc2-g48c85a2d0819` (branch `issue-224-s5k4ha`,
commit `48c85a2d0`):

1. **All 5 sensors probed cleanly at boot**:
   - `s5k-cis 6-0010: s5k2l4: model 0x20c4 revision 0xa102` -> `/dev/video0` (`17030000.camera-csis`)
   - `s5k-cis 7-002d: s5k3p9: model 0x3109 revision 0xa101` -> `/dev/video1` (`17040000.camera-csis`)
   - `s5k-cis 8-0010: s5k3j1: model 0x30a1 revision 0xa101` + `s5k-cis 9-002d: s5k3m3: model 0x30d3 revision 0xa301` -> shared `/dev/video2` (`17050000.camera-csis`)
   - `s5k-cis 9-0010: s5k4ha: model 0x48ab revision 0x0000` -> `/dev/video3` (`17090000.camera-csis`, `/dev/media1`)
2. **Illuminated capture & dark control (`s5k4ha`, `768x576` `BA10`, 4 buffers, `SKIP=3`)**:
   - `--check-only`: `s5k4ha 9-0010` (`/dev/v4l-subdev3`) -> `csis-17090000.camera-csis` (`/dev/v4l-subdev2`) -> `/dev/video3`, format `768x576` code `0x300a`, exposure `[4, 622]` (default `622`), gain `[32, 512]` (default `128`), `check_only=ok`.
   - **Illuminated (`s5k4ha-capture-onboot`, `EXPOSURE=620`, `GAIN=512`)**:
     `884736` bytes, `samples=442368`, **mean `137.805`**, `min=56`, `max=1023`, `std=68.674`, `>70: 93.155%`, SHA-256 `5c535ccf1b3e1d9ef254cd568d0f5768733e3aa8017d390f942cc76658ed3d65`, `rc=0`.
     2x2 Bayer channel means: `(0,0)=156.67`, `(0,1)=148.87`, `(1,0)=90.74`, `(1,1)=154.95` (diagonal G channels `(0,0)` and `(1,1)` match `SGRBG10` / `0x300a`).
   - **Dark control (`EXPOSURE=4`, `GAIN=32`)**:
     `884736` bytes, `samples=442368`, **mean `64.112`**, `min=63`, `max=66`, `std=0.522`, `>70: 0.000%`, SHA-256 `a374c218df8c355bdfc3269f751c6edf6f0a7bfbef1cc0d631b9b37025191a01`.
   - `GIC-0 350` (`exynos9820-csis-dma`) interrupts observed (`72` total across the initial capture + dark control).
3. **Full-resolution `3104x2326` CMA ceiling**:
   - `s5k4ha-capture /tmp/s5k4ha-full.raw 3104 2326 2` (`14439808` B/buffer) failed at `STREAMON: Out of memory` (`cma: __cma_alloc_frozen: reserved: alloc failed, req-size: 3526 pages, ret: -16` in `csis_enable_streams+0xb0`), because `min_reqbufs_allocation = 4` plus 1 CSIS scratch buffer (`~68.85 MiB`) exceeds the `60 MiB` (`61440 kB`) CMA pool (same CMA limit as `s5k3j1` `3648x2736` and `s5k3m3` `4032x3024`).
4. **Coexistence across all 5 sensors (`s5k*-capture-onboot` + post-run `s5k4ha` capture)**:
   - `s5k2l4`: `2016x1512`, `6096384` B, `mean=66.680`, `min=41`, `max=196`, `>70: 18.462%`, `rc=0`.
   - `s5k3j1`: `1824x1368`, `4990464` B, `mean=473.438`, `min=61`, `max=1023`, `>70: 99.922%`, `rc=0`.
   - `s5k3m3`: `2016x1512`, `6096384` B, `mean=68.277`, `min=38`, `max=135`, `>70: 27.768%`, `rc=0`.
   - `s5k3p9`: `2304x1728`, `7962624` B, `mean=64.619`, `min=47`, `max=86`, `>70: 0.338%`, `rc=0`.
   - Post-coexistence `s5k4ha` capture (`768x576`, `EXPOSURE=620`, `GAIN=512`): `mean=142.598`, `min=54`, `max=1023`, `>70: 94.117%`, SHA-256 `b83803000b0bb654dc30bb521a149902d779419babbe0bcd2b3e9acf40711e93`, `rc=0`.
5. **Companion sanity**:
   - `wlan0` UP, `s10-g3d-render 3` (`Mali-G76 MC12 (Panfrost)`, `200` frames, `66.4 fps`), `hci0` `Powered: yes`.

---

## 3. Linux `7.3.8` Verification & Full-Resolution Capture (`7.3.8-g688f5a7911cc`, Issue `#430`) (`measured`)

Measured on **2026-12-14** on `mb007` running `7.3.8-g688f5a7911cc` (`192 MiB` CMA, `s5k4ha 13-0010` -> `csis-17090000.camera-csis` -> `/dev/video6`, `/dev/media3`):

1. **V4L2 RAW10 (`SGRBG10` / `BA10`, 4 buffers, `SKIP=3`) via `tools/s10-camera/s5k4ha-capture`**:
   - **`768x576` illuminated (`EXPOSURE=620`, `GAIN=512`)**: `884,736` bytes (`bpl=1536`), `samples=442,368`, **mean `124.714`**, `min=55`, `max=1023`, `std=60.642`, `>70: 96.175%`, SHA-256 `81a9c5df5c049e5b1d1cf2b90a69079401883e4e3ee7c1885b23f599a6415bd3`.
   - **`768x576` dark control (`EXPOSURE=4`, `GAIN=32`)**: `884,736` bytes, `samples=442,368`, **mean `64.109`**, `min=62`, `max=66`, `std=0.520`, `>70: 0.000%`, SHA-256 `5dbdecd49907b0254f78e4299aa51221a44de5b9852b9278443de52f42dba79d`.
   - **Full-resolution `3104x2326` (`EXPOSURE=2369`, `GAIN=512`)**: succeeds cleanly under `192 MiB` CMA (`14,439,808` bytes, `bpl=6208`, `samples=7,219,904`, **mean `351.218`**, `min=0`, `max=1023`, `std=212.282`, `>70: 99.548%`, SHA-256 `e83970b2bc2223edddc6ba8308b772e1678e40cdd6f6cf26b217a2dae9361ef6`).
2. **`libcamera` SoftISP (`cam -c 5 -C4`, `/base/soc@0/usi@108d00c0/i2c@108d0000/sensor@10`)**:
   - Configured `3100x2326-ABGR8888` (`IPASoft: Exposure 4-2369, gain 1-16 (0.15)`), captured `4` frames (`28,842,400` bytes/frame, up to `24.07 fps`) with `0` kernel errors.
