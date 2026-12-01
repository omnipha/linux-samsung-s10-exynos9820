# Display Brightness & Software Dimming on `beyond2lte` (SM-G975F)

Source analysis, reconciled S6E3HA9 provisional AOR backlight driver (from draft PR #23 + staged fix patch), `simpledrm` software Gamma-LUT support, isolated compile verification, and hardware stop point for issue [#7](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/7) (idle-dimming prerequisite for [#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28)).

Every statement below is labeled by evidence class: **Measured** (read-only on `mb007` under `7.2.0-rc2-gb3c763bc892c` on 2026-12-01), **Kernel Source** (verified directly in this repository and `origin/issue-21-display-brightness`), **Build-verified** (compiled cleanly in an isolated output tree without modifying `out/`, `/boot`, loader, or `ubootefi.var`), or **Not measured** (pending a future coordinator one-shot boot).

> **Scope boundaries:**
> - No reboot, no `/boot`, loader, or `ubootefi.var` change, no kernel install or flashing in this session.
> - System suspend ([#14](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14)), native DECON0/DSIM0 hardware panel power-down ([#15](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/15)), and audio are strictly untouched.

---

## 1. Live Read-Only Baseline (`mb007`, 2026-12-01, `7.2.0-rc2-gb3c763bc892c`) [**Measured**]

- `/sys/class/backlight` is **empty** (no registered `backlight_device`).
- DRM sysfs topology:
  - `/sys/class/drm/card0` -> `../../devices/platform/ca000000.framebuffer/drm/card0` (driver `simple-framebuffer`, OF node `/chosen/framebuffer@ca000000`, `1440×3040` `a8r8g8b8`).
  - `/sys/class/drm/card0-Unknown-1` -> `../../devices/platform/ca000000.framebuffer/drm/card0/card0-Unknown-1`.
- Userspace failure signatures (recorded in [phosh-idle-power.md](phosh-idle-power.md) and binary inspection of `/usr/libexec/phosh` 0.58.0 / `/usr/libexec/gsd-power` 51.1):
  - `phosh`: `Failed to set gamma for Unknown-1` — `simpledrm` leaves `fb_gamma_lut_size == 0`, so wlroots/Phoc cannot expose a usable `zwlr_gamma_control_manager_v1` table and `DisplayConfig` reports `NightLightSupported = false`.
  - `gsd-power`: `couldn't change dimming: GDBus.Error:org.freedesktop.DBus.Error.FileNotFound: No backlight` — `gsd-power` calls `org.gnome.Shell.Brightness.SetDimming`, which in Phosh requires a discovered `PhoshBacklightSysfs` device under `/sys/class/backlight`.
- Read-only inspection of `/usr/libexec/phosh` confirms `phosh_udev_manager_find_backlight` enumerates the `backlight` udev subsystem and matches by DRM connector parent (`card0-Unknown-1`) / backlight type (`firmware`, `platform`, `raw`), while `phosh_monitor_is_builtin()` checks connector prefixes `LVDS-`, `eDP-`, `DSI-` (with single-monitor fallback `New builtin monitor is %s`).

---

## 2. Kernel Source Findings & Implemented Changes [**Kernel Source**]

Because the S6E3HA9 is an AMOLED panel without an external PWM backlight IC, brightness control on `simpledrm` has two distinct, complementary paths:

| Path | Mechanism | Solves | Hardware MMIO Risk |
| --- | --- | --- | --- |
| **A. `simpledrm` Software Gamma-LUT** | 256-entry RGB software LUT applied in `drm_sysfb_plane_helper_atomic_update()` (`DRM_FORMAT_XRGB8888`/`ARGB8888`) | `phosh: Failed to set gamma for Unknown-1`, `zwlr_gamma_control_manager_v1` software dimming & Night Light | **None** (pure framebuffer RAM pixel scaling) |
| **B. `s6e3ha9_beyond2_bl` Modular AOR Driver** | Reconciled PR #23 + staged fix patch (`0001-backlight-s6e3ha9-beyond2-fix-dt-phandle-and-probe.patch`) as loadable module (`=m`) with `dry_run` param | Exposes `/sys/class/backlight/s6e3ha9-beyond2` under `card0-Unknown-1` so `gsd-power` stops failing with `No backlight`, plus provisional DSIM0 AOR (`0xB1`) control | **Guarded** (probe is read-only; `dry_run=1` skips DSIM0 FIFO writes; module is unloadable/blacklistable) |

### 2.1 Reconciled S6E3HA9 Provisional AOR Backlight Driver (PR #23 + Staged Fixes)

Ported from `origin/issue-21-display-brightness` (draft PR [#23](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/23)) onto `origin/main` with all three defects from [`tools/s10-phosh/patches/0001-backlight-s6e3ha9-beyond2-fix-dt-phandle-and-probe.patch`](../../tools/s10-phosh/patches/0001-backlight-s6e3ha9-beyond2-fix-dt-phandle-and-probe.patch) fixed and additional safety hardening:

- **Files added/updated**:
  - `Documentation/devicetree/bindings/leds/backlight/samsung,s6e3ha9-beyond2-aor-backlight.yaml`
  - `drivers/video/backlight/s6e3ha9_beyond2_bl.c`
  - `drivers/video/backlight/Kconfig`, `drivers/video/backlight/Makefile`
  - `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`
  - `arch/arm64/configs/beyond2lte_defconfig` (`CONFIG_BACKLIGHT_CLASS_DEVICE=y`, `CONFIG_BACKLIGHT_S6E3HA9_BEYOND2=m`)
- **Resolved PR #23 defects**:
  1. **DT phandle (`-EINVAL` fix)**: `dsim0_aor_backlight: backlight@19080000` in `exynos9820-beyond2lte.dts` now supplies `samsung,framebuffer = <&framebuffer0>;`.
  2. **Uninitialized stack state fix**: `struct s6e3ha9_beyond2_state state = {};` is zero-initialized in `s6e3ha9_beyond2_probe()`, `s6e3ha9_beyond2_write_packet()`, and `s6e3ha9_beyond2_update_status()`.
  3. **`controls_device()` blanking match fix**: `s6e3ha9_beyond2_controls_device()` now matches `display_dev` against `bl->connector` (`card0-Unknown-1`), `card` (`card0`), and `fbdev` (`ca000000.framebuffer`) instead of unconditionally returning `false`.
- **Additional safety refinements**:
  - **Modular (`tristate`, `=m`)**: Changed `CONFIG_BACKLIGHT_S6E3HA9_BEYOND2` from `bool` to `tristate` and enabled as `=m` in `beyond2lte_defconfig` so it can be blacklisted (`modprobe.blacklist=s6e3ha9_beyond2_bl`) or unloaded cleanly during one-shot testing.
  - **Probe ordering**: Parses `samsung,framebuffer` and resolves `bl->connector` (`-EPROBE_DEFER` if `simpledrm` is not yet up) *before* touching DSIM/D-PHY MMIO or logging link state, preventing deferred-probe log spam and releasing `bl->connector` on link-check failure.
  - **`dry_run` module parameter (`bool`, default `false`, `0644`)**: Allows safe two-step hardware verification — with `s6e3ha9_beyond2_bl.dry_run=1`, `update_status()` validates PMU/DSIM link status read-only and returns `0` without queuing any DSIM0 FIFO packet, letting the coordinator verify `/sys/class/backlight` + Phosh/`gsd-power` discovery before enabling live AOR writes.
- **Unchanged AOR scope**: `brightness = 0` selects the minimum normal-mode AOR entry (`0x0bc1`); true hardware panel blanking (`DISPOFF 0x28` / `SLPIN 0x10` / rail gating) remains scoped to native DECON/DSIM bring-up (#15).

### 2.2 `simpledrm` Software Gamma-LUT Support (`drm_mode_crtc_set_gamma_size`)

Analyzed `drivers/gpu/drm/sysfb/{drm_sysfb_helper.h,drm_sysfb_modeset.c,simpledrm.c}` and confirmed `drm_sysfb` already has `fb_gamma_lut_size` and CRTC length validation in `drm_sysfb_crtc_helper_atomic_check()` (used by `ofdrm` and `vesadrm` for hardware palettes), while `simpledrm` never sets it.

- **Changes implemented**:
  - `drivers/gpu/drm/sysfb/drm_sysfb_helper.h`: Added `bool fb_sw_gamma_lut;` to `struct drm_sysfb_device` (keeping `ofdrm`/`vesadrm` hardware-LUT drivers completely unaffected) and wired `DRM_SYSFB_MODE_CONFIG_FUNCS.atomic_check` to `drm_sysfb_mode_config_atomic_check`.
  - `drivers/gpu/drm/sysfb/simpledrm.c`: For `DRM_FORMAT_XRGB8888` and `DRM_FORMAT_ARGB8888` (`beyond2lte` uses `a8r8g8b8` / `DRM_FORMAT_ARGB8888`), sets `sysfb->fb_gamma_lut_size = 256` and `sysfb->fb_sw_gamma_lut = true`, and registers CRTC gamma via `drm_mode_crtc_set_gamma_size()` + `drm_crtc_enable_color_mgmt(crtc, 0, false, 256)`.
  - `drivers/gpu/drm/sysfb/drm_sysfb_modeset.c`:
    - `drm_sysfb_mode_config_atomic_check()`: When `sysfb->fb_sw_gamma_lut` and `new_crtc_state->color_mgmt_changed && new_crtc_state->enable`, calls `drm_atomic_add_affected_planes()` *before* `drm_atomic_helper_check()` so standalone CRTC gamma updates (without a new frame) trigger a full-plane re-blit.
    - `drm_sysfb_plane_helper_atomic_check()`: Sets `new_plane_state->ignore_damage_clips = true` on `color_mgmt_changed` and pre-reserves `round_up(sysfb->fb_pitch, ARCH_KMALLOC_MINALIGN) + sysfb->fb_pitch` in `fmtcnv_state` whenever `gamma_lut` is active (zero allocation inside `atomic_update`).
    - `drm_sysfb_plane_helper_atomic_update()`: When `gamma_lut == NULL`, executes the unmodified fast `blit_to_crtc` path (zero overhead). When a 256-entry `gamma_lut` is active, maps RGB channels through L1-resident `u8[256]` lookup tables per damaged scanline (`drm_sysfb_blit_xrgb8888_gamma()`), preserving opaque alpha (`0xff000000`) for `DRM_FORMAT_ARGB8888`.

---

## 3. Isolated Compile-Check Results [**Build-verified**]

Executed in an isolated temporary directory (`O=/tmp/build-issue7`, removed after verification) using `Alpine clang version 21.1.8` (`ARCH=arm64 LLVM=1`, `beyond2lte_defconfig`). Existing `out/` (`7.2.0-rc2-gb3c763bc892c`) was **not modified** (`stat` timestamps unchanged before and after: `out/vmlinux` `1796084266`, `out/.config` `1796073013`).

- **Config verification**:
  - `CONFIG_DRM_SYSFB_HELPER=y`
  - `CONFIG_DRM_SIMPLEDRM=y`
  - `CONFIG_BACKLIGHT_CLASS_DEVICE=y`
  - `CONFIG_BACKLIGHT_S6E3HA9_BEYOND2=m`
- **Object & module builds (`W=1`)**:
  - `CC [M] drivers/video/backlight/s6e3ha9_beyond2_bl.o`: **0 errors, 0 warnings**
  - `CC drivers/gpu/drm/sysfb/drm_sysfb_modeset.o`: **0 errors, 0 warnings**
  - `CC drivers/gpu/drm/sysfb/simpledrm.o`: **0 errors, 0 warnings**
  - `MODPOST` + `LD [M] s6e3ha9_beyond2_bl.ko` (verified against `Module.symvers`): **0 undefined symbols**; `modinfo` reports `alias: of:N*T*Csamsung,s6e3ha9-beyond2-aor-backlight` and `parm: dry_run:... (bool)`.
  - `llvm-nm` confirms `drm_sysfb_mode_config_atomic_check` exported by `drm_sysfb_modeset.o` and `drm_mode_crtc_set_gamma_size` / `drm_crtc_enable_color_mgmt` / `drm_sysfb_mode_config_atomic_check` referenced by `simpledrm.o`.
- **DTB compilation & phandle verification**:
  - `DTC arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dtb`: **0 errors, 0 warnings**.
  - Decompiled DTB confirms `backlight@19080000` carries `reg = <0x19080000 0x300 0x19161000 0x800>`, `samsung,pmu-syscon = <0x48>`, and `samsung,framebuffer = <0x89>` matching `chosen/framebuffer@ca000000 { phandle = <0x89>; }`.
- **Userspace regression check**:
  - `make -C tools/s10-phosh check`: **19/19 unit tests PASS**, udev syntax check **PASS**.

---

## 4. Exact Stop Point & Next Verification Step [**Not measured**]

**Stop point**: Both kernel paths (`simpledrm` software Gamma-LUT and modular `s6e3ha9_beyond2_bl.ko` + DT node) are implemented and compile-verified on branch `issue-7-backlight-dim`, with **zero changes to `out/`, `/boot`, loader, `ubootefi.var`, or the running `7.2.0-rc2-gb3c763bc892c` kernel**.

**Not yet measured on hardware** (requires a coordinator-managed one-shot kernel boot with return timer):

1. **Step 1 — Software Gamma-LUT verification (zero DSIM0 writes, boot with `modprobe.blacklist=s6e3ha9_beyond2_bl` or `s6e3ha9_beyond2_bl.dry_run=1`)**:
   - Confirm `phosh` no longer logs `Failed to set gamma for Unknown-1` and `DisplayConfig` reports `NightLightSupported = true`.
   - Test Wayland gamma control (`zwlr_gamma_control_manager_v1` / `SetCrtcGamma` scaling to 30 %) and verify visible OLED dimming and clean restoration to 100 % without framebuffer corruption or touch regressions.
2. **Step 2 — Backlight discovery & `gsd-power` idle-dim verification (`s6e3ha9_beyond2_bl.dry_run=1`)**:
   - Confirm `s6e3ha9_beyond2_bl` probes cleanly under `card0-Unknown-1`, exposes `/sys/class/backlight/s6e3ha9-beyond2`, and logs valid DSIM/D-PHY link registers (`PLL lock=1`, command mode, empty FIFOs).
   - Run `tools/s10-phosh/s10-phosh-idle status` and verify `Hardware dimming: True`, Phosh brightness slider presence (confirming discovery despite `is-builtin=false`), and absence of `gsd-power: couldn't change dimming: ... No backlight`.
3. **Step 3 — Live AOR write verification (opt-in, `echo 0 > /sys/module/s6e3ha9_beyond2_bl/parameters/dry_run`)**:
   - Write incremental brightness values (`200`, `128`, `64`, `255`) while watching `dmesg` for any DSIM FIFO timeout or `DSIM AOR write failed` latch, and confirm visible luminance change on the S6E3HA9 panel without disturbing display refresh or `s6sy761` touch.
   - Verify synchronization safety with bootloader DECON/DSIM command-mode frame transfers before promoting `s6e3ha9_beyond2_bl` beyond provisional status.
