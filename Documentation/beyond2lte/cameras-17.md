# Galaxy S10+ (`beyond2lte`) Multi-Camera Bring-Up — Issue #17

Status, reference hardware mapping, and prepared capture commands for
[#17](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/17)
(extending camera bring-up beyond rear main S5K2L4 to front S5K3J1, ultra-wide
S5K3P9, and telephoto S5K3M3 on Samsung Galaxy S10+ `SM-G975F` / `beyond2lte`).

> **Evidence labels**
> - **measured**: directly observed on `beyond2lte` hardware.
> - **in-tree**: implemented and compile-checked in this repository.
> - **reference**: extracted from the `butztill/s10-linux` `beyond1lte`
>   production DTS (`s10-production-20261026.dts`) and camera drivers; not yet
>   verified on `beyond2lte` hardware unless explicitly marked **measured**.
>
> **Scope & safety**
> - Rear main (`S5K2L4` / `CSIS0` / `S2MPB03` / `S2MPB02 BUCK1`) nodes and
>   bring-up path are left unchanged.
> - Autofocus (`ak7374`), OIS, flash LED, secondary S10+ front depth sensor
>   (`S5K4HA`), libcamera/preview, and `beyond1lte` DT bring-up are out of scope
>   for this step.
> - No device identifiers, private paths, or proprietary firmware blobs are
>   stored here; `firmware/samsung/s10/*.s5k` tables are GPL-2.0 derived from
>   LineageOS kernel headers (`tools/s10-camera/gen-s5k-firmware.py`).

---

## 1. Sensor & Lens Mapping

### 1.1 Image Sensors

| Role | Sensor (`compatible`) | Model / Rev | USI / HSI2C (`reg`, sysreg, SPI IRQ) | I2C Addr / Rate | I2C Pinctrl | MCLK (`camera-clock`, pin) | Reset GPIO & Order | MIPI Mux | CSIS Receiver (`reg`, PHY, DMA, SPI IRQ, PMU offset/bit, ISPPRE clk idx) | Orientation / Rotation | Lanes & Link Freq (Hz) | Status |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| **Rear main** | `samsung,s5k2l4` | `0x20c4` / `0xa102` | `usi@108600c0` / `i2c@10860000` (CAM0, `sysreg_peric1 0x1008`, SPI 410) | `0x10` / 1 MHz (Fast+) | `gpc0-0`, `gpc0-1` (func 2) | `0x1a243008` (`CIS_CLK0`, `gpc1-4`, 26 MHz, shared w/ tele) | `gpg2-6` active-low (MCLK before reset) | none | `camera-csis@17030000` (CSIS0, D/C-combo `0x19160b00`, DMA `0x170a0000`, SPI 309/315, PMU `0x70c` bit 0, idx 6) | rear (`1`) / `270°` | 4 lanes; 923M / 676M | **measured** (#4, PR #47, #63) |
| **Front** | `samsung,s5k3j1` | `0x30a1` / `0xa101` | `usi@108800c0` / `i2c@10880000` (CAM2, `sysreg_peric1 0x1010`, SPI 412) | `0x10` / 100 kHz | `gpc0-4`, `gpc0-5` (func 2) | `0x1a24300c` (`CIS_CLK1`, `gpc1-5`, 26 MHz) | `gpg2-5` active-low (reset before MCLK) | `camera-subcam-mux` (`gpg4-3`, `mux_state = 0`) | `camera-csis@17050000` (CSIS2, D-PHY `0x19162300`, DMA `0x170c0000`, SPI 311/317, PMU `0x730` bit 1, idx 7) | front (`0`) / `90°` | 4 lanes; 903.5M | **measured** (PR #134/#135/#152, §6) |
| **Rear ultra-wide** | `samsung,s5k3p9` | `0x3109` / `0xa101` | `usi@108700c0` / `i2c@10870000` (CAM1, `sysreg_peric1 0x100c`, SPI 411) | `0x2d` / 100 kHz | `gpc0-2`, `gpc0-3` (func 2) | `0x1a243014` (`CIS_CLK3`, `gpc1-7`, 26 MHz) | `gpg0-3` active-low (reset before MCLK) | none | `camera-csis@17040000` (CSIS1, D-PHY `0x19162b00`, DMA `0x170b0000`, SPI 310/316, PMU `0x730` bit 2, idx 3) | rear (`1`) / `270°` | 4 lanes; 1027M | **measured** (PR #154, §7) |
| **Rear telephoto** | `samsung,s5k3m3` | `0x30d3` / `0xa301` | `usi@108d00c0` / `i2c@108d0000` (USI07_I2C, `sysreg_peric1 0x1024`, SPI 417) | `0x2d` / 100 kHz | `gpp4-6`, `gpp4-7` (func 3) | `0x1a243008` (`CIS_CLK0`, `gpc1-4`, 26 MHz, shared w/ main) | `gpg3-0` active-low (MCLK before reset) | `camera-subcam-mux` (`gpg4-3`, `mux_state = 1`) | `camera-csis@17050000` (CSIS2, shared w/ front via mux) | rear (`1`) / `270°` | 4 lanes; 598M | **measured** (`2d80a4624` + `shared-io`, §8) |

Notes:
- **Reference (`s5k-cis.c`)**: `S5K3P9` shares `HSI2C14` (`0x10870000`, CAM1) bus number space with the Semtech SX9330 SAR proximity sensor (`0x28`, different I2C address from `0x2d`); verify pin/clock sharing before enabling `S5K3P9`.
- **Reference**: `beyond2lte` (S10+) differs from `beyond1lte` (S10) by adding a secondary front depth sensor (`S5K4HA`), which is not needed for primary front camera (`S5K3J1`) bring-up.

### 1.2 Power Rails (Camera Sub-PMICs)

- **S2MPB02** (`pmic@59` on `usi@109200c0` / `i2c@10920000`, PERIC1 USI10, SPI 422, `gpp6-0/1`)
- **S2MPB03** (`pmic@56` on `usi@15d300c0` / `i2c@15d30000`, CMGP1, SPI 79, `gpm6-0`/`gpm7-0`, fed by `S2MPB02_BUCK1` at 1.3 V)

| Sensor | `s5k-cis` Supply Order (DT property → PMIC rail → Samsung rail name → voltage) | Evidence |
|---|---|---|
| **Rear main (`s5k2l4`)** | `retention` (`s2mpb03-ldo4` `VDDD_RET_1.0V_CAM` 1.025 V), `avdd28` (`s2mpb03-ldo6` `VDDA_2.8V_CAM` 2.80 V), `avdd24` (`s2mpb03-ldo5` `VDDA_2.4V_CAM` 2.40 V), `core` (`s2mpb03-ldo1` `VDDD_1.0V_CAM` 1.05 V), `iovdd` (`s2mpb03-ldo3` `VDDIO_1.8V_CAM` 1.80 V), `vddq` (`s2mpb03-ldo2` `VDDQ_1.1V_CAM` 1.10 V) | **measured** + **in-tree** |
| **Front (`s5k3j1`)** | `pre` (`s2mpb02-buck2` `VDD_EXT_1P3_PB02` 1.30 V), `avdd` (`s2mpb02-ldo13` `VDDA_2.95V_VT` 2.95 V), `iovdd` (`s2mpb02-ldo6` `VDDIO_1.8V_VT` 1.80 V), `dvdd` (`s2mpb02-ldo5` `VDDD_1.05V_VT` 1.05 V) | **measured** + **in-tree** |
| **Rear ultra-wide (`s5k3p9`)** | `pre` (`s2mpb02-buck2` 1.30 V), `avdd` (`s2mpb02-ldo15` `VDDA_2.8V_WIDESUB` 2.80 V), `dvdd` (`s2mpb02-ldo4` `VDDD_1.05V_WIDESUB` 1.05 V), `iovdd` (`s2mpb02-ldo8` `VDDIO_1.8V_WIDESUB` 1.80 V), `vtio` (`s2mpb02-ldo6` `VDDIO_1.8V_VT` 1.80 V) | **measured** + **in-tree** |
| **Rear telephoto (`s5k3m3`)** | `shared-io` (`s2mps19-ldo25m` `VDDIO_1.8V_FRONTSUB` 1.80 V for `S5K4HA` sharing `108d0000.i2c`), `pre` (`s2mpb02-buck2` 1.30 V), `avdd` (`s2mpb02-ldo11` `VDDA_2.8V_SUB` 2.80 V), `dvdd` (`s2mpb02-ldo3` `VDDD_1.05V_SUB` 1.05 V), `iovdd` (`s2mpb02-ldo7` `VDDIO_1.8V_SUB` 1.80 V) | **measured** + **in-tree** |

### 1.3 Autofocus Actuators (**reference**, not yet wired)

| Lens | Actuator (`compatible`) | USI / HSI2C (`reg`, sysreg, SPI IRQ) | I2C Addr | Pinctrl | Supplies |
|---|---|---|---|---|---|
| Rear main (`s5k2l4`) | `asahi-kasei,ak7374` | `usi@108900c0` / `i2c@10890000` (`sysreg_peric1 0x1014`, SPI 413) | `0x0c` | `gpc0-6`, `gpc0-7` (func 2) | `s2mpb02-ldo14` (`VDDAF_COMMON_CAM` 3.30 V), `s2mpb03-ldo3` (`VDDIO_1.8V_CAM` 1.80 V) |
| Rear tele (`s5k3m3`) | `asahi-kasei,ak7374` | `usi@108900c0` / `i2c@10890000` (shared w/ rear main AF) | `0x0f` | `gpc0-6`, `gpc0-7` (func 2) | `s2mpb02-ldo12` (`VDDAF_2.8V_SUB` 2.80 V), `s2mpb03-ldo3` (`VDDIO_1.8V_CAM` 1.80 V) |
| Front (`s5k3j1`) | `asahi-kasei,ak7374` | `usi@108f00c0` / `i2c@108f0000` (`sysreg_peric1 0x102c`, SPI 419) | `0x0c` | `gpp5-2`, `gpp5-3` (func 3) | `s2mpb02-ldo16` (`VDDAF_2.8V_VT` 2.80 V), `s2mpb02-ldo6` (`VDDIO_1.8V_VT` 1.80 V) |
| Rear ultra-wide (`s5k3p9`) | none (fixed focus) | — | — | — | — |

---

## 2. S5K3J1 & S5K3P9 Modes, Controls, and CMA Budget (**in-tree**)

From `drivers/media/platform/samsung/exynos9820-camera/s5k-cis.c` and
`exynos9820-csis.c` (`min_reqbufs_allocation = 4` plus 1 CSIS scratch buffer,
2 bytes/pixel unpacked RAW10 `V4L2_PIX_FMT_SGRBG10`):

| Sensor | Mode | Line Length / Frame Length | Exposure Range (`min..max`, default) | Gain Range | Buffer Size | Total CMA (4 bufs + 1 scratch) | Fits 60 MiB CMA? |
|---|---|---|---|---|---|---|---|
| `s5k3j1` | `3648x2736 @ 30 fps` | `9384` / `2864` | `[2, 2860]` (def `1377`) | `[32, 512]` (def `128`) | 19,961,856 B (~19.04 MiB) | ~95.2 MiB | No (exceeds 60 MiB) |
| `s5k3j1` | `1824x1368 @ 30 fps` | `18752` / `1431` | `[2, 1427]` (def `687`) | `[32, 512]` (def `128`) | 4,990,464 B (~4.76 MiB) | ~23.8 MiB | **Yes** |
| `s5k3p9` | `4608x3456 @ 30 fps` | `5088` / `3666` | `[7, 3658]` (def `1759`) | `[32, 512]` (def `128`) | 31,850,496 B (~30.38 MiB) | ~151.9 MiB | No (needs 192 MiB CMA; **measured** #314) |
| `s5k3p9` | `2304x1728 @ 60 fps` | `5088` / `1832` | `[7, 1824]` (def `1759`) | `[32, 512]` (def `128`) | 7,962,624 B (~7.59 MiB) | ~38.0 MiB | **Yes** |

---

## 3. Implementation Status

### Part 1 — Merged ([PR #134](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/134), commit `36359ca07`)
- `firmware/samsung/s10/s5k3j1.s5k` (4207 B, SHA-256 `ef8decfa6393ee9729d725e5fb2aa366391accde0d8bc24ac309041320c85c89`) generated by `tools/s10-camera/gen-s5k-firmware.py` and recorded in `firmware/samsung/s10/README`.
- `drivers/clk/samsung/clk-exynos9820.c` + `include/dt-bindings/clock/exynos9820.h`: PERIC1 `I2C_CAM2` mux/div/gate clocks (`CLK_GOUT_PERIC1_I2C_CAM2_IPCLK = 28`, `CLK_GOUT_PERIC1_I2C_CAM2_PCLK = 29`).
- `drivers/media/platform/samsung/exynos9820-camera/Kconfig` + `s5k-cis.c`: `select MUX_GPIO` and `MODULE_SOFTDEP("pre: mux-gpio")`.

### Part 2 — Merged ([PR #135](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/135), commit `38b0e16cd`)
1. **S2MPB02 secondary rails driver (`drivers/media/platform/samsung/exynos9820-camera/s10-s2mpb02.c`)**:
   - Completed the secondary camera rail registration described in PR #134's `Kconfig` help (which had been omitted from `s10-s2mpb02.c` in Part 1).
   - Leaves BUCK1 bring-up, 4-state verification, always-on ops, and `s10_s2mpb02_buck1_require()` untouched.
   - Registers only secondary rails (`buck2`, `ldo3..8`, `ldo10..16`) declared under `pmic@59/regulators` and confirmed inactive at boot; marks only those registers writable and restores their boot values in reverse order (LDOs before BUCK2) on unload and shutdown.
2. **Device tree (`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`)**:
   - Added `s10_front_i2c_{idle,active}` (`gpc0-4/5`), `s10_mclk1_{idle,active}` (`gpc1-5`), `camera_clock_cis1` (`0x1a24300c`), `camera_subcam_mux` (`gpg4-3`), `s2mpb02_{buck2,ldo5,ldo6,ldo13}`, `usi_cam2` / `hsi2c_cam2` (`0x108800c0` / `0x10880000`), `s5k3j1` (`0x10`), and `camera_csis2` (`0x17050000`).
   - All rear main (`s5k2l4`, `camera_csis0`, `camera_clock_cis0`, `usi0`, `s2mpb03`, `s2mpb02_buck1`) nodes are untouched.
   - `exynos9820-beyond1lte.dts` does not carry the camera DT stack yet and is left unchanged.
3. **Capture helper (`tools/s10-camera/`)**:
   - Added `s5k3j1-capture.c` and `s5k3j1-capture-onboot`, updated `Makefile` and `s10-pack-initramfs` (bundles all `firmware/samsung/s10/*.s5k`).
   - Strictly binds to `s5k3j1 ` + `csis-17050000.camera-csis` + `/dev/video*` backed by `platform:17050000.camera-csis` + matching `/dev/media*`, verifies media entities/links (enabling `s5k3j1 -> CSIS2` if selectable), and supports `--check-only`.
   - Note: `s5k2l4-capture.c` searches for `"csis-"` and `"exynos9820-csis capture"` without filtering by `17030000.camera-csis`; once CSIS2 is also present on a camera kernel, verify node order or update `s5k2l4-capture` in a follow-up if needed.
4. **Compile checks performed (no full kernel build, no install, no reboot)**:
   - `drivers/media/platform/samsung/exynos9820-camera/s10-s2mpb02.o` (clean, LLVM 21)
   - `exynos/exynos9820-beyond2lte.dtb` and `exynos/exynos9820-beyond1lte.dtb` with `W=1` (no new warnings)
   - `tools/s10-camera/s5k3j1-capture` with `-O2 -Wall -Wextra -Werror` (clean)
   - `sh -n` on `s5k3j1-capture-onboot` and `s10-pack-initramfs`

### Part 3 — Ultra-Wide S5K3P9 (`issue-17-cam3p9`)
1. **Register table (`firmware/samsung/s10/s5k3p9.s5k`)**:
   - Generated by `tools/s10-camera/gen-s5k-firmware.py` from GPL-2.0 `fimc-is-cis-3p9-setA.h` (`LineageOS/android_kernel_samsung_exynos9820` commit `4bcfb0263b21b553760a3bdce542452db3184820`, input SHA-256 `59e9e8cb37226cf3b25400e3180f6a0ab8d96ceada3164a0b3fa5a89156afac5`).
   - 1195 bytes (3 tables: global, `2304x1728 @ 60 fps`, dualsync master; 113 ops; 1 burst), output SHA-256 `23632888525d5cb24cf3a4fdb5cede3065eb7f445e291a9aa3f3bf7dde662a9c`, matching `S5K3P9_FW_SHA256` in `s5k-fw-manifest.h`, validated against `s5k-fw.h`, and documented in `firmware/samsung/s10/README`.
2. **PERIC1 `I2C_CAM1` clocks (`drivers/clk/samsung/clk-exynos9820.c`, `include/dt-bindings/clock/exynos9820.h`)**:
   - Added `CLK_MOUT_PERIC1_I2C_CAM1_USER` (`30`, reg `0x0140`), `CLK_DOUT_PERIC1_I2C_CAM1` (`31`, reg `0x1804`), `CLK_GOUT_PERIC1_I2C_CAM1_IPCLK` (`32`, reg `0x203c`), and `CLK_GOUT_PERIC1_I2C_CAM1_PCLK` (`33`, reg `0x2040`), advancing `CLK_NR_PERIC1` to `34` without renumbering existing IDs.
3. **Sensor driver (`drivers/media/platform/samsung/exynos9820-camera/s5k-cis.c`)**:
   - Already carries `samsung,s5k3p9`, `s5k3p9_model` (`0x3109`/`0xa101`, `reset_before_clk = true`, `has_master = true`, `mux_state = -1`), CMA-safe `2304x1728 @ 60 fps` mode (`~38.0 MiB` for 4 buffers + 1 scratch), exposure `[7, 1824]` and analogue gain `[32, 512]` controls, and `MODULE_FIRMWARE("samsung/s10/s5k3p9.s5k")`.
4. **Device tree (`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`)**:
   - Added `s10_uw_i2c_{idle,active}` (`gpc0-2/3`), `s10_mclk3_{idle,active}` (`gpc1-7`), `camera_clock_cis3` (`0x1a243014`, `CLK_DOUT_CMU_CIS_CLK3`), `s2mpb02_{ldo4,ldo8,ldo15}` (reusing `s2mpb02_buck2` and `s2mpb02_ldo6`), `usi_cam1`/`hsi2c_cam1` (`0x108700c0`/`0x10870000`, SPI 411, sysreg `0x100c`, PERIC1 `I2C_CAM1` clocks), `s5k3p9` (`0x2d`, reset `gpg0-3` active-low, rear `1`, rotation `270°`, 4 lanes @ 1027 MHz), and `camera_csis1` (`0x17040000`, D-PHY `0x19162b00`, DMA `0x170b0000`, SPI 310/316, PMU `0x730` bit 2, ISPPRE clk idx 3).
   - All rear main (`s5k2l4`/`camera_csis0`) and front (`s5k3j1`/`camera_csis2`) nodes are untouched; `exynos9820-beyond1lte.dts` is tracked separately (#126) and left unchanged.
5. **Capture helper (`tools/s10-camera/`)**:
   - Added `s5k3p9-capture.c` and `s5k3p9-capture-onboot` and extended `Makefile` (`all`/`install`/`clean`).
   - Strictly binds to `s5k3p9 ` + `csis-17040000.camera-csis` + `/dev/video*` backed by `platform:17040000.camera-csis` + matching `/dev/media*`, defaults to `2304x1728` RAW10, and supports `--check-only`.
6. **Compile checks performed (no full kernel build, no install, no reboot)**:
   - All 7 camera module objects under `drivers/media/platform/samsung/exynos9820-camera/*.o` and `drivers/clk/samsung/clk-exynos9820.o` (clean, LLVM 21)
   - `exynos/exynos9820-beyond2lte.dtb` (60,977 B) and `exynos/exynos9820-beyond1lte.dtb` (52,559 B) with `W=1` (no new warnings)
   - `tools/s10-camera/s5k3p9-capture` with `-O2 -Wall -Wextra -Werror` (clean)
   - `sh -n` on `s5k3p9-capture-onboot` and host C `s5k_fw_validate()` check on `s5k3p9.s5k` (clean)

---

## 4. Prepared Commands for Next Camera-Kernel Boot

These commands are **prepared only** (not yet run on device; requires a kernel
and DTB built from `main` after Part 2 merges, with
`/lib/firmware/samsung/s10/s5k3j1.s5k` installed or packed into the initramfs).

### 4.1 Build and install userspace helper
```sh
make -C tools/s10-camera s5k3j1-capture
sudo install -m 755 tools/s10-camera/s5k3j1-capture /usr/local/bin/
sudo install -m 755 tools/s10-camera/s5k3j1-capture-onboot /usr/local/bin/
sudo install -d /lib/firmware/samsung/s10
sudo install -m 644 firmware/samsung/s10/s5k3j1.s5k /lib/firmware/samsung/s10/
```

### 4.2 Load camera modules and inspect probe + V4L2/media nodes
```sh
for m in mux-gpio s10-isppre-hold s10-isppre-clock s10-s2mpb02 s10-cis-clock s5k-cis exynos9820-csis; do
    sudo modprobe "$m"
done

# If s5k-cis probed before rootfs /lib/firmware was mounted:
# sudo modprobe -r s5k-cis && sudo modprobe s5k-cis

dmesg | grep -iE "s5k3j1|17050000|s2mpb02|subcam|cis1"

for n in /sys/class/video4linux/*; do
    dev=$(basename "$(readlink -f "$n/device")")
    printf '%-14s %-28s dev=%s\n' "$(basename "$n")" "$(cat "$n/name")" "$dev"
done
```
Expected entities on the CSIS2 media device (`bus_info = platform:17050000.camera-csis`):
- `s5k3j1 <i2c-bus>-0010` (`v4l-subdev*`, sensor)
- `csis-17050000.camera-csis` (`v4l-subdev*`, CSI-2 receiver)
- `exynos9820-csis capture` (`video*`, `dev=17050000.camera-csis`)

### 4.3 Non-streaming entity/link/format dry-run
```sh
sudo s5k3j1-capture --check-only
```

### 4.4 Raw frame capture (CMA-safe `1824x1368`)
```sh
# Maximum exposure/gain for 1824x1368 (signal above ~64 LSB black pedestal):
sudo S5K3J1_SKIP=3 S5K3J1_EXPOSURE=1427 S5K3J1_GAIN=512 \
    s5k3j1-capture /root/s5k3j1-frame.raw 1824 1368 4

# Minimum-settings dark control comparison:
sudo S5K3J1_SKIP=3 S5K3J1_EXPOSURE=2 S5K3J1_GAIN=32 \
    s5k3j1-capture /root/s5k3j1-dark.raw 1824 1368 4
```
Or run the prepared wrapper script:
```sh
sudo /usr/local/bin/s5k3j1-capture-onboot
cat /root/s5k3j1-capture.log
```

### 4.5 S5K3P9 Ultra-Wide Capture Commands (Prepared, Next Camera-Kernel Boot)

Requires a kernel, DTB, and initramfs/rootfs firmware built after Part 3 merges
(`/lib/firmware/samsung/s10/s5k3p9.s5k`):

```sh
# Build and install helper + runtime table:
make -C tools/s10-camera s5k3p9-capture
sudo install -m 755 tools/s10-camera/s5k3p9-capture /usr/local/bin/
sudo install -m 755 tools/s10-camera/s5k3p9-capture-onboot /usr/local/bin/
sudo install -d /lib/firmware/samsung/s10
sudo install -m 644 firmware/samsung/s10/s5k3p9.s5k /lib/firmware/samsung/s10/

# Verify probe and media/V4L2 binding (expected: s5k3p9 <bus>-002d + csis-17040000.camera-csis):
dmesg | grep -iE "s5k3p9|17040000|s2mpb02|cis3"
sudo s5k3p9-capture --check-only

# Illuminated frame (max exposure/gain for 2304x1728 @ 60 fps):
sudo S5K3P9_SKIP=3 S5K3P9_EXPOSURE=1824 S5K3P9_GAIN=512 \
    s5k3p9-capture /root/s5k3p9-frame.raw 2304 1728 4

# Minimum-settings dark control comparison:
sudo S5K3P9_SKIP=3 S5K3P9_EXPOSURE=7 S5K3P9_GAIN=32 \
    s5k3p9-capture /root/s5k3p9-dark.raw 2304 1728 4

# Or run the prepared wrapper script:
sudo /usr/local/bin/s5k3p9-capture-onboot
cat /root/s5k3p9-capture.log
```

---

## 5. Next Steps (#17)

1. ~~Front `S5K3J1` probe + illuminated/dark raw capture~~ — **measured** (see §6).
2. ~~Boot a camera kernel carrying Part 3 (`S5K3P9` on `I2C_CAM1` / `CSIS1`),
   confirm chip ID and capture one illuminated + one dark-control raw frame~~ —
   **measured** (see §7).
3. ~~Add rear telephoto (`S5K3M3` on `USI07_I2C` / shared `CSIS2` via
   `camera-subcam-mux`) in a separate PR, verifying link switching between
   `S5K3J1` and `S5K3M3` on `CSIS2`.~~ — **measured** (see §8).
4. Follow-up scope outside #17 raw bring-up: autofocus (`ak7374`), OIS, flash
   LED, secondary front depth sensor (`S5K4HA`), libcamera/preview, and
   `beyond1lte` DT bring-up.

---

## 6. First S5K3J1 Raw Frames Measured (2026-12-02, `7.2.0-rc2-g5d2f7ac6e18d`, Coordinator)

One-shot kernel `5d2f7ac6e18d` (contains Part 1 `36359ca07` + Part 2
`38b0e16cd`), live capture ~11:59 UTC, no install/reboot side effects beyond
the tooling itself. `s5k3j1-capture` built from `tools/s10-camera/` on-device
(host gcc, `cc -O2 -Wall`, no warnings shown) and installed to
`/usr/local/bin/`.

- **Probe:** `s5k3j1 7-0010: model 0x30a1 revision 0xa101` at boot;
  `--check-only`: media `/dev/media1` (platform:17050000.camera-csis),
  sensor `/dev/v4l-subdev3`, CSIS `/dev/v4l-subdev2`, capture `/dev/video1`,
  link `s5k3j1:0 -> csis:0` enabled (immutable), formats 1824x1368 code
  `0x300a`, exposure range [2,1427], gain [32,512].
- **Illuminated frame** (`S5K3J1_EXPOSURE=1427 S5K3J1_GAIN=512`, max settings,
  1824x1368, 4 buffers, 3 warmup frames skipped): 4,990,464 bytes BA10,
  10-bit stats **mean 68.473**, min 49, max 311, std 5.243, 30.735 % samples
  > 70; SHA-256 `d5eea6f5b320d34bbe5245876efa91203d873835aaf50c8d2394a0d127852f0e`.
- **Dark control** (`EXPOSURE=2 GAIN=32`): **mean 64.002**, min 62, max 67,
  std 0.499, 0 % > 70; SHA-256
  `2b42d2e2ae4d513cc917441bb81b4475f656336cb678c552c5fca2c90c090817`.
- **Verdict:** signal sits 4.5 LSB mean / up to +247 LSB above the measured
  black pedestal — the pedestal matches the rear-main value (64.012, #4), so
  the S5K3J1 path (table load, S2MPB02 rails, I2C_CAM2 clocks, CSIS2 link)
  delivers real image data. **Front camera done-when met** (probe + raw frame
  above black level + mapping table §1).
- Remaining #17 scope: rear ultra-wide `S5K3P9` and telephoto `S5K3M3`
  (§5 items 2–3), then libcamera/preview/AF/OIS.

---

## 7. First S5K3P9 Ultra-Wide Raw Frames Measured (2026-12-02, `7.2.0-rc2-g4b1096ac3a6a`, Coordinator)

One-shot kernel `4b1096ac3a6a` (contains Part 3 `4b1096ac3`), booted
`12:35:11 UTC`, live capture `12:39–12:56 UTC`, no install/reboot side effects
beyond the tooling itself.

- **Probe (boot log):** `s5k3p9 7-002d: model 0x3109 revision 0xa101` at
  `2.433965 s`, then `exynos9820-csis 17040000.camera-csis: camera ready:
  video1`; `s10-cis-clock 1a243014.camera-clock: s10-cis3-output registered`.
- **`--check-only`:** media `/dev/media0` (platform:17040000.camera-csis),
  sensor `/dev/v4l-subdev1`, CSIS `/dev/v4l-subdev0`, capture `/dev/video1`,
  link `s5k3p9 7-002d:0 -> csis-17040000.camera-csis:0` already enabled
  (immutable), pad formats `2304x1728` code `0x300a`, exposure range
  `[7, 1824]` (def `1759`), gain `[32, 512]` (def `128`), `check_only=ok`.
- **Wrapper** `/usr/local/bin/s5k3p9-capture-onboot`: all 6 modules `modprobe
  rc=0`, `--check-only rc=0`, capture `rc=0`, 7,962,624 B BA10 frames.
- **Illuminated frames** (`S5K3P9_EXPOSURE=1824 S5K3P9_GAIN=512`, max settings,
  2304x1728, 4 buffers, 3 warmup frames skipped) — three consecutive runs:

  | UTC | mean | min | max | std | > 70 | SHA-256 |
  |---|---|---|---|---|---|---|
  | 12:54 | **161.077** | 49 | 1023 | 175.302 | 87.495 % | `977a208c…6db793` |
  | 12:55 | **186.148** | 50 | 1023 | 194.520 | 94.355 % | `f56d48f2…9223bc9` |
  | 12:56 | **181.691** | 51 | 1023 | 191.047 | 92.919 % | `41c60dac…5129cdc` |

  Three earlier runs at `12:39–12:41 UTC` with **identical** exposure/gain
  produced mean `64.707 / 64.718 / 64.721` (max `84–85`, 1.01 % > 70) — i.e.
  pedestal level. The ambient illumination rose between `12:44` and `12:56 UTC`:
  the rear-main `S5K2L4` reference frame taken in the same window went from
  mean `70.156` (`12:44`, 45.7 % > 70) to mean `737.617` (`12:56`, 100 % > 70)
  with unchanged settings, so the change is scene light, not sensor state.
  The cause of the light change is **not verified** (no light source is
  driven by this test).
- **Dark controls** (`EXPOSURE=7 GAIN=32`): mean **64.016** (std 0.420, max 66,
  0 % > 70, SHA-256 `8780ab93…5105d2c`) and mean **64.029** (std 0.418, max 66,
  0 % > 70, SHA-256 `d63b6463…b361bf`) — the pedestal matches the rear-main
  64.012 (#4) and front 64.002 (#17 §6).
- **Verdict:** with the same settings the signal moves from the 64 LSB black
  pedestal to mean up to `186.148` / max `1023` (+122 LSB mean, +959 LSB peak),
  and the exposure/gain controls verify (`sensor verified exposure: 1824`,
  `sensor verified gain: 512`). The `s5k3p9.s5k` table, `I2C_CAM1`/`PERIC1`
  clocks, `s2mpb02` rails, `camera_clock_cis3` and the `CSIS1` link therefore
  deliver **real image data**. **Ultra-wide done-when met** (§5 item 2: probe +
  illuminated + dark-control frame above black level, recorded here).
- Remaining #17 scope: telephoto `S5K3M3` (§5 item 3), then
  libcamera/preview/AF/OIS.

---

## 8. First S5K3M3 Telephoto Raw Frames & CSIS2 Mux Switching Measured (2026-12-04, `7.2.0-rc2-g5052f4f2bc7c`)

Built and booted on-device from `5052f4f2b` (`2d80a4624` base wiring + `s2mps19`
`ldo25m` `shared-io` fix).

### 8.1 Root cause of initial `-110` probe timeout (`fabc33c04` / `2d80a4624`)
- On `beyond2lte` (unlike `beyond1lte`), the `S5K4HA` front depth sensor
  (`0x10`) shares `hsi2c_19` (`108d0000.i2c`, `gpp4-6/7`) with `S5K3M3`.
- When `VDDIO_1.8V_FRONTSUB` (`s2mps19` `ldo25m`) is disabled, the unpowered
  `S5K4HA` clamps `108d0000.i2c` low, causing `exynos5-hsi2c 108d0000.i2c: tx timeout`
  (`-110`).
- Adding `ldo25m` (`1.8 V`) under `&acpm_ipc/pmic-1/regulators`,
  `shared-io-supply = <&ldo25m>` on `s5k3m3`, and optional `shared-io`
  regulator enable/disable in `s5k-cis.c` resolves the timeout cleanly.

### 8.2 Measured `S5K3M3` probe, raw frames, and `CSIS2` mux switching (`7.2.0-rc2-g5052f4f2bc7c`)
- **All 4 cameras probed on boot:**
  - `s5k2l4 6-0010: model 0x20c4 revision 0xa102` -> `/dev/video0` (`17030000.camera-csis`)
  - `s5k3p9 7-002d: model 0x3109 revision 0xa101` -> `/dev/video1` (`17040000.camera-csis`)
  - `s5k3j1 8-0010: model 0x30a1 revision 0xa101` + `s5k3m3 9-002d: model 0x30d3 revision 0xa301` -> shared `/dev/video2` (`17050000.camera-csis`, `/dev/media1`)
- **`s5k3m3` illuminated frame** (`s5k3m3-capture-onboot`, `2016x1512` BA10, `EXPOSURE=1611`, `GAIN=512`, 3 warmup skipped):
  - `6,096,384` bytes, **mean 445.144**, min 46, max 1023, std 245.540, `99.920 % > 70`, SHA-256 `5d1f6ed9862bec2b723d144e33e0c6f0ddb8e5ccc0fa797dac198c0fee5ee704`.
- **`s5k3m3` dark control** (`EXPOSURE=7`, `GAIN=32`):
  - `6,096,384` bytes, **mean 64.356**, min 62, max 67, std 0.555, `0.000 % > 70`, SHA-256 `93af693d2cf8b15630a0e0e4b56b1cba762629574cb02fc66266fe853ee02ec3`.
- **`CSIS2` mux switching (`s5k3m3` -> `s5k3j1` -> `s5k3m3` back-to-back):**
  1. `s5k3j1-capture` (`1824x1368`, default `EXPOSURE=687`, `GAIN=128`): disabled `s5k3m3 9-002d:0 -> csis:0`, enabled `s5k3j1 8-0010:0 -> csis:0`, captured **mean 118.026** (min 61, max 1023, std 58.040, `92.851 % > 70`, SHA-256 `c603ffc66c3d31d161bddf5cc91018bc6aa643dd68c6f82d7002e6ecdbee7b90`).
  2. `s5k3m3-capture` (`2016x1512`, `EXPOSURE=1611`, `GAIN=512`): disabled `s5k3j1 8-0010:0 -> csis:0`, enabled `s5k3m3 9-002d:0 -> csis:0`, captured **mean 445.112** (min 53, max 1023, std 245.564, `99.916 % > 70`, SHA-256 `ca4ec95955b1fba25f34ca6018bbd13b0b7cb439cf35938b3e6cd902c1943b59`).
- **Co-verification on the same kernel:**
  - `s5k2l4-capture` (`2016x1512` CMA-safe): **mean 261.678**, max 1023, `99.139 % > 70`, SHA-256 `836c16aaedf202098e2d80e496ca3108cb0a2a39f4812c65201422d8fb5014ec`.
  - `s5k3p9-capture` (`2304x1728`): **mean 87.610**, max 669, `52.723 % > 70`, SHA-256 `6f1642c30e20595f970571a551d5576ef3a8a275db11f481ab3f8a15b85d4b4b`.
- **Verdict:** All 4 image sensors on `beyond2lte` (`S5K2L4` rear main, `S5K3P9` rear ultra-wide, `S5K3M3` rear telephoto, `S5K3J1` front) probe, share `CSIS2` via `camera-subcam-mux` where applicable, and deliver real raw image frames above the ~64 LSB pedestal on mainline.
