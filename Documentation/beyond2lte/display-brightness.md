# Display Brightness & Software Dimming on `beyond2lte` (SM-G975F)

Source analysis, reconciled S6E3HA9 provisional AOR backlight driver (from draft PR #23 + staged fix patch), `simpledrm` software Gamma-LUT support, isolated compile verification, and hardware stop point for issue [#7](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/7) (idle-dimming prerequisite for [#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28)).

Every statement below is labeled by evidence class: **Measured** (read-only on `mb007` under `7.2.0-rc2-gb3c763bc892c` baseline and `7.2.0-rc2-g8f9b0d4369ad` boot-check on 2026-12-01), **Kernel Source** (verified directly in this repository and `origin/issue-21-display-brightness`), **Build-verified** (compiled cleanly in an isolated output tree without modifying `out/`, `/boot`, loader, or `ubootefi.var`), or **Not measured** (pending Phase 3 live AOR writes and visual/Wayland client tests).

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

## 4. Prior Stop Point (Pre-Boot, PR #104) [**Build-verified**]

Before booting `7.2.0-rc2-g8f9b0d4369ad`, both kernel paths (`simpledrm` software Gamma-LUT and modular `s6e3ha9_beyond2_bl.ko` + DT node) were implemented and compile-verified on branch `issue-7-backlight-dim` (merged via PR [#104](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/104)).

---

## 5. Live Read-Only Boot-Check (`mb007`, 2026-12-01, `7.2.0-rc2-g8f9b0d4369ad`) [**Measured**]

Booted `7.2.0-rc2-g8f9b0d4369ad` (`#24 SMP PREEMPT Tue Dec 1 02:00:25 UTC 2026 aarch64`, `origin/main` `8f9b0d436` = PR [#104](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/104) [#7] + PR [#48](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/48) [#44]) with kernel command-line guard `s6e3ha9_beyond2_bl.dry_run=1`. All checks below were strictly read-only (`dry_run` stayed `Y`, zero live AOR DCS writes, no `/boot` changes, no reboot, no SSP client docking).

### 5.1 S6E3HA9 Backlight Discovery & DSIM/D-PHY Link Status [**Measured**]

- **Module & safety guard**:
  - `CONFIG_BACKLIGHT_S6E3HA9_BEYOND2=m`, `CONFIG_BACKLIGHT_CLASS_DEVICE=y`, `CONFIG_DRM_SIMPLEDRM=y`.
  - `/proc/modules`: `s6e3ha9_beyond2_bl 16384 0 - Live`.
  - `/sys/module/s6e3ha9_beyond2_bl/parameters/dry_run`: `Y` (verified at `02:12:31`, `02:15:01`, and `02:29:17 UTC`).
- **Backlight sysfs device**:
  - `/sys/class/backlight/s6e3ha9-beyond2 -> ../../devices/platform/ca000000.framebuffer/drm/card0/card0-Unknown-1/s6e3ha9-beyond2`.
  - `max_brightness = 255`, `type = raw`, `bl_power = 0`, `scale = non-linear`.
  - At `02:12:31 UTC` (`/root/issue7-measure.log`): `brightness = 128`, `actual_brightness = 128` (driver init default).
  - At `02:15:01` through `02:29:17 UTC`: `brightness = 78`, `actual_brightness = 78` (~30.6 %; updated by userspace idle-dim in dry-run mode — see §5.2).
  - `systemd-backlight@backlight:s6e3ha9-beyond2.service`: `active (exited)` cleanly at `02:10:06 UTC`.
- **Kernel probe log (`dmesg`)**:
  - `[    0.126120] [drm] Initialized simpledrm 1.0.0 for ca000000.framebuffer on minor 0`
  - `[    0.171313] simple-framebuffer ca000000.framebuffer: [drm] fb0: simpledrmdrmfb frame buffer device`
  - `[    2.585456] s6e3ha9-beyond2-backlight 19080000.backlight: DSIM rst 00000000 link1 04000000 pll 00000001 clk 06131f03 esc 01400000 cfg 04887cff link0 00000000 fifo 00005507 cmd 00000000`
  - `[    2.617394] s6e3ha9-beyond2-backlight 19080000.backlight: backlight registered below card0-Unknown-1`
  - Zero `-EPROBE_DEFER`, `-EINVAL`, `-ENODEV`, or DSIM link errors during probe or subsequent `update_status()` dry-run calls.
- **DSIM / D-PHY register decode** (matches `s6e3ha9_beyond2_check_link()`):
  - `rst = 0x00000000`: `DSIM_SWRST_RESET` (bit 0) = 0, `FUNCRST` (bit 8) = 0 (out of reset).
  - `pll = 0x00000001`: `DPHY_PLL_STAT0_LOCK` (bit 0) = **1** (PLL locked).
  - `clk = 0x06131f03`: `CLOCK_SEL` (bit 26) = 1, `WORDCLK_EN` (bit 17) = 1, `ESCCLK_EN` (bit 16) = 1.
  - `esc = 0x01400000`: `CMD_LPDT` (bit 7) = 0 (HS command mode).
  - `cfg = 0x04887cff`: `VIDEO_MODE` (bit 18) = 0 (command mode), `DATA_LANES_EN` (bits 4:1) = `0xf` (4 data lanes enabled), `CLK_LANE_EN` (bit 0) = 1.
  - `link0 = 0x00000000`: `VIDEO_MODE_STATUS` (bit 24) = 0 (command mode active).
  - `fifo = 0x00005507`: `EMPTY_PH_SFR` (bit 10) = 1, `EMPTY_PL_SFR` (bit 8) = 1, `PH_SFR_COUNT` (bits 21:16) = 0 (transmit FIFOs empty).
  - `cmd = 0x00000000`: `PKT_GO_EN` / `PKT_GO_RDY` / `MULTI_CMD_PKT_EN` all 0.

### 5.2 Phosh, `phoc`, `gsd-power`, and `simpledrm` Gamma-LUT Verification [**Measured**]

Userspace versions: `phoc 0.58.0-r0`, `phosh 99990.58.0-r0`, `gnome-settings-daemon 51.1-r0`.

- **Journal error regression check**:
  - `journalctl -b | grep -iE 'Failed to set gamma|No backlight'`: **0 matches** (verified at `02:15` and `02:29 UTC`; both prior baseline errors from `7.2.0-rc2-gb3c763bc892c` are gone).
  - `journalctl -b _COMM=phoc`: initialized `/dev/dri/card0 (simpledrm)`, 1 CRTC, 1 plane, pixman renderer, modeset `Unknown-1` at `1440x3040 @ 60.000 Hz`, zero gamma errors.
  - `journalctl -b _COMM=gsd-power`: 0 errors (`org.gnome.SettingsDaemon.Power.service` active/running since `02:10:15 UTC`).
- **Backlight discovery by Phosh & `gsd-power`**:
  - `org.gnome.Shell.Brightness` (`/org/gnome/Shell/Brightness`): **`HasBrightnessControl = true`**.
  - `tools/s10-phosh/s10-phosh-idle status`: `Backlight devices: 1`, **`Hardware dimming: True (ready)`**, `Userspace DPMS blank: True`, `Suspend-off guard (#14): OK`.
  - **Dry-run idle-dim observed live**: `org.gnome.settings-daemon.plugins.power` has `idle-dim = true`, `idle-brightness = 30`, `idle-delay = 300s`. Between `02:12:31` (`brightness = 128`) and `02:15:01 UTC`, `gsd-power` → Phosh `SetDimming` lowered `/sys/class/backlight/s6e3ha9-beyond2/brightness` to **`78`** (~30.6 % of 255); `s6e3ha9_beyond2_update_status()` validated the DSIM link and skipped the AOR FIFO write under `dry_run=Y` with zero errors. At `02:16:11 UTC`, `phoc` turned off `Unknown-1` (`PowerSaveMode = 3`, `dpms = Off`, `fb0 blank = 4`).
  - Secondary observation: `org.gnome.Mutter.DisplayConfig` still reports `Backlight = (uint32 0, [])` and `GetCurrentState` lists `Unknown-1` with `is-builtin = false`; in Phosh 0.58.0 / `gnome-settings-daemon` 51.1, brightness & idle-dimming use `org.gnome.Shell.Brightness` (which succeeded via Phosh's single-monitor udev backlight discovery).
- **`simpledrm` Gamma-LUT DRM state**:
  - Read-only DRM ioctl query on `/dev/dri/card0` (`CRTC 37` / `crtc-0`):
    - `gamma_size = 256`
    - `prop[30] GAMMA_LUT_SIZE = 256`
    - `prop[29] GAMMA_LUT = 45` (active DRM property blob, 2048 bytes = 256 `drm_color_lut` entries; linear identity ramp `0x0000..0xff00` with `R == G == B` across all 256 entries, matching `org.gnome.SettingsDaemon.Color` `NightLightActive = false`, `Temperature = 6500`).
  - `org.gnome.Mutter.DisplayConfig` (`/org/gnome/Mutter/DisplayConfig`): **`NightLightSupported = true`** (was `false` on `7.2.0-rc2-gb3c763bc892c`).
  - `/sys/kernel/debug/dri/0/state`: confirmed `crtc[37]: crtc-0` active with `fb=42` (`XR24`, `1440x3040`) at `02:16:09 UTC` before idle DPMS blank at `02:16:11 UTC`.

### 5.3 Issue #44 Co-Measurement: S2MPS19 CPU Cluster Supplies & `cpufreq-dt` [**Measured**]

Verified against `/sys/devices/system/cpu/cpu*/of_node/cpu-supply`, `/sys/kernel/debug/regulator/regulator_summary`, `/sys/devices/system/cpu/cpufreq/policy*`, and coordinator snapshot `/root/issue7-measure.log` (`02:12:31 UTC`):

| Cluster | CPUs (`policy`) | DT `cpu-supply` -> Regulator | `regulator_summary` Consumer | Observed Voltage (450–1300 mV range) | `cpufreq-dt` / `schedutil` (`kHz`) |
| --- | --- | --- | --- | --- | --- |
| Little (`cpucl0`) | `0–3` (`policy0`) | `buck4m` (`m_vdd_buck4`, phandle `0xc`) | `cpu0-cpu` (active) | `793 mV` (`818 mV` req) | `min=442000`, `max=1300000` (`hwmax=1950000`), `cur=1300000` |
| Mid (`cpucl1`) | `4–5` (`policy4`) | `buck3m` (`m_vdd_buck3`, phandle `0xe`) | `cpu4-cpu` (active) | `756 mV` (`02:12` @ 1508 MHz) → `637 mV` (`02:16` @ 650 MHz) → `587 mV` (`02:29` @ 507 MHz, `631 mV` req) | `min=507000`, `max=1508000` (`hwmax=1508000`) |
| Big (`cpucl2`) | `6–7` (`policy6`) | `buck2m` (`m_vdd_buck2`, phandle `0x10`) | `cpu6-cpu` (active) | `643 mV` (`02:12`) → `587 mV` (`02:16` @ 520 MHz) → `600 mV` (`02:29` @ 520 MHz) | `min=520000`, `max=1664000` (`hwmax=1664000`) |

- Note from `/root/issue7-measure.log` (`02:12:31 UTC`): the coordinator's separate native `agy --version` smoke probe still exited via `SIGILL` (`Illegal instruction (core dumped)`), confirming the QEMU wrapper stays required ([#51](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/51)).

### 5.4 10-Minute System Stability Observation (`02:18:39` → `02:29:17 UTC`) [**Measured**]

- **Uptime & kernel log**: `18 min` uptime at `02:29:17 UTC` (load average `1.06, 0.72, 0.70`). `dmesg` grew from `916` to `1000` lines (`+84` lines, all 84 routine `s10cp: 'irq 0x81' -> 0` modem keepalive lines); **0** new kernel errors, oopses, `BUG:`, `WARNING:`, `Call Trace`, panics, segfaults, or `s6e3ha9`/DSIM errors.
- **Touch (`s6sy761`)**: bound at `i2c 0-0048` (`devid = 0x3771`, `/dev/input/event2`), `s6sy761_irq` (IRQ 130) `17 → 18`, `104b0000.i2c` (IRQ 97) `285 → 296`, zero I2C/touch errors.
- **WLAN (`wlan0`, `brcmfmac` BCM4375/5 FW `18.41.117`)**: continuously associated to `MINDSTORMS` (5620 MHz, 80 MHz channel 124, `-68 dBm`, RX 432.3 MBit/s / TX 216.1 MBit/s); RX `7973 → 13266` packets (`+5293`), TX `5429 → 7501` packets (`+2072`), `0` RX/TX interface errors.
- **Session daemons**: `phoc` (PID 4700), `phosh` (PID 4812), `gsd-color` (PID 5147), `gsd-power` (PID 5168) all stayed up without restarts.
- **Thermals & battery** (`02:29:17 UTC`): battery `29.5 °C` (`99 %`, `Full`), `cpucl2 38 °C`, `cpucl1 36 °C`, `cpucl0 36 °C`, `g3d 35 °C`, `isp 36 °C`.

---

## 6. Exact Stop Point & Remaining Unmeasured Items [**Not measured**]

**Stop point**: Read-only Phase-1/Phase-2 boot verification on `7.2.0-rc2-g8f9b0d4369ad` is complete with `s6e3ha9_beyond2_bl.dry_run=1` intact (`Y`), zero live AOR writes, no `/boot` changes, no reboot, and no SSP client docking.

**Not measured** (deferred to coordinator Phase 3 / follow-up):
1. **Visual Gamma-LUT dimming via `zwlr_gamma_control_manager_v1`**: CRTC `GAMMA_LUT_SIZE=256`, active `GAMMA_LUT` blob `45`, and `NightLightSupported=true` are confirmed in DRM/DBus, but writing a non-identity LUT via a Wayland client and visually confirming OLED luminance reduction on the panel was **not measured** in this read-only boot-check.
2. **Phase 3 — Live S6E3HA9 AOR DCS writes (`dry_run=0`)**: Clearing `dry_run` and writing incremental brightness values (`200`, `128`, `64`, `255`) to verify DSIM FIFO stability, actual OLED luminance curve, and synchronization with bootloader DECON/DSIM command-mode transfers remains **not measured** (reserved for coordinator Phase 3).
3. **Interactive touch hits & Phosh brightness slider UI interaction**: Touch driver binding/IRQs were checked read-only; live finger hits and manual UI slider drags were **not measured**.
4. **Optional SSP sensor client docking**: Not executed in this session (left untouched per safety rules; `bcm477x-ssi` probed cleanly with `irq 132`).
