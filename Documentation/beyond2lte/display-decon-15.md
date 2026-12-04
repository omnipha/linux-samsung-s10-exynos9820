# Native Display on `beyond2lte`: DECON0 / DSIM0 / S6E3HA9 Takeover (Issue #15 & #28)

Native KMS display takeover (`drivers/gpu/drm/tiny/exynos9820-decon.c`),
SysMMU DPU0 scanout, Panfrost `kmsro` integration, `s10-panel` AOR backlight
control, hardware panel off/on (`DISPOFF` + `SLPIN` / `SLPOUT` + `DISPON`),
and `s2idle` suspend/resume verification for
[#15](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/15) and
[#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28) on
Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, unit `mb007`).

Every statement below is labeled by evidence class: **measured** (directly
observed on `mb007` running `7.2.0-rc2-g048b0fcbddcf`), **in-tree** (verified in
source code), **reference** (`butztill/s10-linux` / LineageOS S6E3HA9 tables),
or **not measured** (requires a human at the screen or a separate boot flag).

---

## 1. Implementation Summary (`in-tree`, `reference`)

- **KMS driver (`drivers/gpu/drm/tiny/exynos9820-decon.c`, `include/trace/events/s10_decon.h`)**:
  - Ported GPL-2.0-only DECON0 bootloader-takeover driver from
    `butztill/s10-linux` (`CONFIG_DRM_EXYNOS9820_DECON=y`).
  - Exposes DRM driver name `"exynos"` so Mesa `kmsro` (`exynos_dri.so`) pairs
    automatically with Panfrost (`card0` / `renderD128`).
  - Selects the `s6e3ha9_beyond2_aor_values` normal-mode AOR table
    (`0x0bc1..0x0014`, matching `beyond2` A3 S0) when compatible with
    `"samsung,beyond2lte"`, and registers `/sys/class/backlight/s10-panel`
    (`BACKLIGHT_RAW`, `BACKLIGHT_SCALE_NON_LINEAR`) under `priv->connector.kdev`.
  - Implements full panel sleep/wake in `s10_decon_disable()` / `s10_decon_enable()`
    (`DISPOFF` `0x28` + `SLPIN` `0x10` + 120 ms; `SLPOUT` `0x11` + 120 ms +
    geometry/TE + self-mask disable + `DISPON` `0x29` + saved AOR restore).
  - Wires `SIMPLE_DEV_PM_OPS` (`drm_mode_config_helper_suspend()` /
    `drm_mode_config_helper_resume()`).
  - Keeps runtime fallback `exynos9820_decon.disable=1` (`in-tree`: returns
    `-ENODEV` before `aperture_remove_conflicting_devices()`, leaving
    `simpledrm` active).
- **Device tree**:
  - `arch/arm64/boot/dts/exynos/exynos9820.dtsi`: added `decon0` (`0x19030000`,
    DMA `0x19071000`, DSIM0 `0x19080000`, `frame-done` SPI 184, `frame-start`
    SPI 183, `iommus = <&sysmmu_dpu0>`) and `sysmmu_dpu0` (`0x190a0000`, SPI 212).
  - `arch/arm64/boot/dts/exynos/exynos9820-common.dtsi`: added
    `iommu-addresses = <&decon0 0xca000000 (1440 * 3040 * 4)>` to
    `framebuffer_region@ca000000` so the running boot scanout survives SysMMU
    enablement.
  - `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`: enabled `&decon0`
    (`width-mm = <70>`, `height-mm = <147>`) and disabled the conflicting
    provisional `dsim0_aor_backlight` node while keeping `framebuffer@ca000000`.

---

## 2. Live Hardware Measurements (`7.2.0-rc2-g048b0fcbddcf`, `measured`)

### 2.1 Probe, SysMMU DPU0, and Scanout

- `dmesg`:
  - `platform 19030000.display-controller: Adding to iommu group 0`
  - `exynos9820-decon 19030000.display-controller: [drm] flip completion at FRAME_DONE`
  - `exynos9820-decon 19030000.display-controller: [drm] scanout through SysMMU DPU0`
  - `exynos9820-decon 19030000.display-controller: [drm] frame IRQs: DONE=96 START=97`
  - `[drm] Initialized exynos 1.0.0 for 19030000.display-controller on minor 1`
  - `exynos9820-decon 19030000.display-controller: [drm] fb0: exynosdrmfb frame buffer device`
- `/sys/class/drm`:
  - `card0` / `renderD128`: `18500000.gpu` (Panfrost).
  - `card1`: `19030000.display-controller` (`exynos`), `card1-DSI-1`:
    `status=connected`, `enabled=enabled`, `dpms=On`, `modes=1440x3040`.
- `/proc/interrupts`:
  - `190a0000.sysmmu` (IRQ 93): `0` interrupts (zero IOMMU page faults) across
    boot, Phoc, DPMS off/on, `kmscube`, and `s2idle`.
  - `exynos9820-decon` (IRQ 96) and `exynos9820-decon-start` (IRQ 97):
    incrementing at ~60 Hz (`11113 -> 11144` in `0.5 s`; `13991` / `13995` after
    `kmscube`).
- `s10_decon:s10_decon_frame` tracepoint sample: alternating
  `phase=start` / `phase=done` every ~16.70 ms with `shadow=0x0`.
- `/sys/kernel/debug/dri/1/framebuffer`: `phoc` double-buffered `XR24`
  `1440x3040` (`pitch[0]=5760`) mapped through SysMMU IOVAs `0xfa000000` and
  `0xfc000000`.

### 2.2 Phosh / Phoc & Panfrost (`kmscube`, `s10-g3d-render`)

- `phoc` journal:
  - `Initializing DRM backend for /dev/dri/card1 (exynos)`
  - `EGL driver name: panfrost`
  - `GL renderer: Mali-G76 MC12 (Panfrost)` (`OpenGL ES 3.1 Mesa 26.3.1`)
  - `connector DSI-1: Modesetting with 1440x3040 @ 60.000 Hz`
- `wlr-randr`: `DSI-1`, `Physical size: 70x147 mm`, `Enabled: yes`,
  `1440x3040 px, 60.000000 Hz (preferred, current)`, `Scale: 3.000000`.
- `org.gnome.Mutter.DisplayConfig.GetCurrentState`: `DSI-1` reports
  `is-current=true`, `is-preferred=true`, `is-builtin=true`.
- `kmscube -D /dev/dri/card1 -A -c 120` (with `greetd` temporarily stopped and
  restarted afterward): `Mali-G76 MC12 (Panfrost)`,
  `Rendered 119 frames in 1.992527 sec (59.723148 fps)`, `0` kernel/SysMMU errors;
  `greetd`/`phoc`/`phosh` restored cleanly afterward (`s10-phosh-idle verify-restore`:
  `PASS`).
- `s10-g3d-render 3`: `Mali-G76 MC12 (Panfrost)`, `211` frames in `3.00s` (`70.3 fps`).

### 2.3 Backlight (`s10-panel`) & Phosh Hardware Dimming

- `/sys/class/backlight/s10-panel` (parent `card1-DSI-1`): `max_brightness=255`,
  `type=raw`, `scale=non-linear`, `bl_power=0`, initial `brightness=128`.
- Sysfs step test (`30 -> 78 -> 200 -> 255 -> 128` and `0 -> 128`):
  `actual_brightness` tracked every step (`30`, `78`, `200`, `255`, `128`, `0`,
  `128`) with `0` DSIM/DECON errors.
- `org.gnome.Shell.Brightness`: `HasBrightnessControl=true`.
  `SetDimming(true)` dimmed `s10-panel/brightness` `128 -> 78`;
  `SetDimming(false)` restored `78 -> 128`.
- `NightLightSupported=false` (`phosh`: `Failed to set gamma for DSI-1`) is
  expected because `exynos9820-decon` does not expose a CRTC gamma LUT.

### 2.4 Hardware Panel Off/On (DPMS Cycle) & `s2idle`

- `./tools/s10-phosh/s10-phosh-idle cycle --duration 2 --json`:
  - Blanked state: `PowerSaveMode=3`, `card1-DSI-1` `dpms=Off`, `enabled=disabled`,
    `wlr-randr Enabled: false`.
  - Woken state: `PowerSaveMode=0`, `ScreenSaver Active: False`, `card1-DSI-1`
    `dpms=On`, `enabled=enabled`, `wlr-randr Enabled: yes` (`1440x3040 @ 60 Hz`),
    `0` kernel warnings or DCS command failures.
- `./tools/s10-phosh/s10-phosh-idle verify-restore`: `PASS` (`s6sy761` on
  `/dev/input/event2`, `gpio-keys` on `/dev/input/event1` `KEY_POWER_wakeup=True`,
  issue #14 suspend-off userspace guard intact).
- `rtcwake -m mem -s 3` (`mem_sleep=[s2idle]`): `rc=0`,
  `suspend_stats/success=1`, `fail=0`; after resume, `wlr-randr`,
  `s10-phosh-idle status`, and `s10-g3d-render 2` (`138` frames, `68.8 fps`)
  all passed cleanly.

---

## 3. Not Measured in This Session

- Visual human inspection of the OLED panel and physical finger touch hit test
  after panel off/on and `s2idle` resume.
- Boot test with `exynos9820_decon.disable=1` (`simpledrm` fallback behavior
  verified `in-tree` only).
