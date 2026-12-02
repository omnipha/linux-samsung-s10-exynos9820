# Phosh Idle Power on `beyond2lte` (SM-G975F): Analysis, Userspace Policy, and Kernel Follow-up

Read-only live device analysis, kernel source findings (`simpledrm` / S6E3HA9 / draft PR #23), kernel-free userspace idle-power tooling (`tools/s10-phosh/s10-phosh-idle`), image + touch restoration proof, and open kernel/DT follow-up items for issue [#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28).

Every statement below is labeled by evidence class: **Measured** (read directly on `mb007` across `7.2.0-rc2-gb3c763bc892c` on 2026-12-01, `7.2.0-rc2-g8f9b0d4369ad` on 2026-12-01, `7.2.0-rc2-g38b0e16cdc9c` on 2026-12-02, and `7.2.0-rc2-g4b1096ac3a6a` on 2026-12-02), **Kernel Source** (verified directly in this repository), or **Not measured** (pending physical human/owner observation or native DECON/DSIM bring-up).

> **Scope boundary (issue [#14](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14)):** Full system suspend (`freeze`/`mem`/`s2idle`) is strictly out of scope and remains disabled (`enable-suspend=false`, `sleep-inactive-ac-type='nothing'`, `sleep-inactive-battery-type='nothing'`, `power-button-action='nothing'`).

---

## 1. Live Read-Only Baseline (`mb007`, 2026-12-01) [**Measured**]

Inspected read-only on `Linux mb007 7.2.0-rc2-gb3c763bc892c` (Samsung Galaxy S10+, `samsung,beyond2lte`):

### Userspace Stack & CLI Tool Availability

| Component | Measured State |
| --- | --- |
| Phosh / Phoc | `phosh-99990.58.0-r0` (`/usr/libexec/phosh --unlocked`), `phoc-0.58.0-r0` (`wlroots0.20`), `gnome-session-999951.0-r0` |
| Power daemons | `gnome-settings-daemon-51.1-r0` (`gsd-power`), `upower-99991.91.0-r2`, `power-profiles-daemon-0.30-r1` (`balanced` active; `balanced` & `power-saver` both report `PlatformDriver: placeholder`) |
| `phoc.ini` | `/etc/phosh/phoc.ini` absent; `phoc` runs with `-v -S -C /usr/share/phosh/phoc.ini` (no active `[output:Unknown-1]` or `[output:DSI-1]` section; `phoc.ini` has no idle/DPMS timer keys) |
| Wayland / DPMS CLI tools | `wlr-dpms`: **not installed**; `wlopm`: **not installed**; `swayidle`: **not installed**; `brightnessctl`: **not installed** |
| Installed control tools | `wlr-randr`, `phoc-outputs-states`, `busctl`, `gdbus`, `powerprofilesctl`, `gsettings`, `dconf` |
| Phoc Wayland protocols | Exposes `zwlr_output_power_manager_v1`, `ext_idle_notifier_v1`, `wlr_idle_inhibit_v1`, `zwlr_gamma_control_manager_v1` |

### Critical Finding: User `dconf` Drift vs 2026-11-15 Baseline

Compared against the 2026-11-15 baseline (`idle-delay=0`, `dpms=On`), live read-only inspection on 2026-12-01 revealed an existing **user `dconf` override** overriding the system schema default in `/usr/share/glib-2.0/schemas/99_nura_no_lockscreen.gschema.override` (`idle-delay=0`):

- `dconf dump /` contains:
  - `[org/gnome/desktop/session] idle-delay=uint32 300`
  - `[org/gnome/desktop/screensaver] idle-activation-enabled=true`
- Effective `gsettings`:
  - `org.gnome.desktop.session idle-delay` = `uint32 300`
  - `org.gnome.desktop.screensaver idle-activation-enabled` = `true`, `lock-enabled` = `false`
  - `sm.puri.phosh.lockscreen require-unlock` = `false`
  - `org.gnome.settings-daemon.plugins.power idle-dim` = `true`, `idle-brightness` = `30`
  - `org.gnome.settings-daemon.plugins.power sleep-inactive-ac-type` = `'nothing'`, `sleep-inactive-battery-type` = `'nothing'`, `power-button-action` = `'nothing'`, `power-saver-profile-on-low-battery` = `true`
  - `sm.puri.phosh enable-suspend` = `false`

Because `idle-delay` was `300` in user `dconf`, the current boot (`00:29:50 UTC`) **already exercised the idle-blank path automatically**:

```text
00:29:50 phoc[4694]: [backend/drm/drm.c:980] connector Unknown-1: Modesetting with 1440x3040 @ 60.000 Hz
00:29:53 phosh[4797]: Phosh ready after 1.53s
00:29:53 phosh[4797]: Failed to set gamma for Unknown-1
00:33:19 gsd-power[5115]: couldn't change dimming: GDBus.Error:org.freedesktop.DBus.Error.FileNotFound: No backlight
00:35:49 phoc[4694]: [backend/drm/drm.c:984] connector Unknown-1: Turning off
```

Live state observed immediately after `00:35:49`:
- `org.gnome.Mutter.DisplayConfig`: `PowerSaveMode = 3` (`META_POWER_SAVE_OFF`), `Backlight = (0, 0)`, `NightLightSupported = false`, connector `Unknown-1` reports `"is-builtin" = false`.
- `org.gnome.ScreenSaver.GetActive()` = `true`.
- `wlr-randr`: `Unknown-1`, `Enabled: no`.
- `/sys/class/drm/card0-Unknown-1/{status,enabled,dpms}` = `connected`, `disabled`, `Off`.
- `/sys/class/graphics/fb0/{name,blank}` = `simpledrmdrmfb`, `4` (`FB_BLANK_POWERDOWN`).
- `/sys/class/backlight` and `/sys/class/leds`: **empty**.

---

## 2. Kernel Source Analysis: Why Backlight & True Panel Off Are Missing [**Kernel Source**]

No kernel build was run (`out/` untouched). Source findings on `main` (`b3c763bc8`) and `origin/issue-21-display-brightness` (draft PR #23):

### 2.1 `simpledrm` Has No Backlight, No Gamma LUT, and Only Zeroes RAM on Disable

- **`drivers/gpu/drm/sysfb/simpledrm.c`**:
  - Binds `compatible = "simple-framebuffer"` (`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`, `chosen/framebuffer@ca000000`, `1440×3040` `a8r8g8b8`).
  - Reads `width-mm`/`height-mm` from `dummy-panel` (`lines 666-671`), but **never registers a `backlight_device` or attaches a `drm_panel`**.
  - Never calls `drm_mode_crtc_set_gamma_size()` (`sysfb->fb_gamma_lut_size == 0`), which explains `phosh: Failed to set gamma for Unknown-1` and prevents software dimming via `zwlr_gamma_control_v1`.
- **`drivers/gpu/drm/sysfb/drm_sysfb_modeset.c` (`lines 373-406`)**:
  - When Phoc turns `Unknown-1` off (`connector Unknown-1: Turning off`), `drm_sysfb_plane_helper_atomic_disable()` executes:
    ```c
    /* Clear buffer to black if disabled */
    memset_io(dst_vmap, 0, linepixels * dst_format->cpp[0]);
    ```
  - **Physical effect on the S6E3HA9 AMOLED panel**: writing all-zero black pixels into `0xca000000` stops OLED organic pixel emission (screen goes visually black and pixel-emission current drops significantly), **but DECON0 (`0x19030000`), DSIM0 (`0x19080000`), D-PHY (`0x19161000`), the DPU power domain (`pd_dpu`), and the S6E3HA9 DDIC scanout/supply rails remain powered and clocking**.
  - True hardware display power-down (MIPI DCS `DISPOFF` `0x28` / `SLPIN` `0x10`, panel reset/supply sequencing, DPU gating) requires native DECON/DSIM/S6E3HA9 DRM bring-up (**issue [#15](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/15)**). `CONFIG_DRM_EXYNOS` is not enabled in `arch/arm64/configs/beyond2lte_defconfig`.

### 2.2 Why `/sys/class/backlight` Is Empty & Context of Issue #7 / Draft PR #23 (`origin/issue-21-display-brightness`)

- The Galaxy S10+ S6E3HA9 is an AMOLED panel without an external PWM backlight IC; brightness is controlled via MIPI DSI DCS commands (AOR register `0xB1` plus gamma/ELVSS/VINT in stock).
- Draft PR [#23](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/23) (preserved on branch `origin/issue-21-display-brightness`, tracking issue [#7](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/7); note that issue [#21](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/21) in this repository tracks CPU/GPU thermal & OPP rates) adds a provisional AOR-only driver `drivers/video/backlight/s6e3ha9_beyond2_bl.c` that queues DCS long writes into DSIM0 (`0x19080000`) / D-PHY (`0x19161000`) guarded by PMU `EXYNOS9820_DPU_STATUS` (`0x1e04`).
- It is **not merged into `main`** and has three concrete source-level bugs plus open hardware-safety questions:
  1. **Missing DT phandle (`-EINVAL` on probe)**: `backlight@19080000` in PR #23's `exynos9820-beyond2lte.dts` omits the required `samsung,framebuffer = <&framebuffer0>;` property that `s6e3ha9_beyond2_probe()` demands.
  2. **Uninitialized stack struct on probe error**: `struct s6e3ha9_beyond2_state state;` is uninitialized before `s6e3ha9_beyond2_check_link()`; an early read error prints uninitialized stack values.
  3. **Blanking notifications discarded**: `s6e3ha9_beyond2_controls_device()` unconditionally returns `false`, and `brightness = 0` only selects the minimum AOR entry (`0x0bc1`) rather than blanking the panel.
  4. **Open hardware risks**: direct DSIM0 FIFO writes lack synchronization with bootloader DECON/DSIM frame activity or future native DPU power transitions, and Phosh's `PhoshBacklightSysfs` matching against `card0-Unknown-1` (`is-builtin=false`) is unverified on hardware.

---

## 3. Kernel-Free Userspace Solution (`tools/s10-phosh/`)

Without touching the kernel or `/boot`, the existing Phoc 0.58.0 / Phosh 0.58.0 / `gsd-power` 51.1 stack already supports **automatic idle blanking** (AMOLED black scanout via `zwlr_output_power_v1` -> `simpledrm` atomic disable) and **clean display + touch restoration**, and will automatically pick up **visible pre-blank dimming** (`idle-dim=true`, `idle-brightness=30`) as soon as a `/sys/class/backlight` device appears (#7).

### Deliverables in `tools/s10-phosh/`

- `tools/s10-phosh/s10-phosh-idle`:
  - `status`: strictly read-only inspection of GSettings, `dconf` drift, `DisplayConfig.PowerSaveMode`, `DisplayConfig.NightLightSupported`, `org.gnome.Shell.Brightness.HasBrightnessControl`, `ScreenSaver.GetActive`, `wlr-randr`, DRM sysfs (`dpms`/`enabled`), `fb0/blank`, `/sys/class/backlight` (including `scale`, `brightness/max_brightness`, `bl_power`, and `s6e3ha9_beyond2_bl` `dry_run`), non-activating `org.freedesktop.UPower.PowerProfiles` (`NameHasOwner` guard before `powerprofilesctl get`), and wakeup input readiness (`s6sy761` + `gpio-keys`). All read-only probes tolerate `subprocess.TimeoutExpired` / `SubprocessError` without crashing or triggering D-Bus service activation.
  - `verify-restore`: strictly read-only verification of all six software/sysfs/input invariants required by the DPMS-on & input-wake restore path (`DisplayConfig` reachable, `ScreenSaver` reachable, internal connector connected, `s6sy761` registered, `gpio-keys` `KEY_POWER` wakeup enabled with `power-switch` tag, and Issue #14 no-suspend guard intact). Safe to run during active soak tests with zero live display mutations.
  - `apply-policy`: configures `idle-delay`, `idle-activation-enabled`, `idle-dim`, `idle-brightness`, optional `power-saver`, while **hard-enforcing the issue #14 no-suspend invariant** (`sleep-inactive-ac-type='nothing'`, `sleep-inactive-battery-type='nothing'`, `power-button-action='nothing'`, `sm.puri.phosh enable-suspend=false`).
  - `blank` / `wake` / `cycle`: uses D-Bus `org.gnome.Mutter.DisplayConfig.PowerSaveMode` (`3` = OFF, `0` = ON) + `org.gnome.ScreenSaver.SetActive(false)` (works without `wlr-dpms`/`wlopm`). `cycle` wraps the timed blank test in `try ... finally: wake()` so the panel never stays dark on error or Ctrl-C.
  - Connector-agnostic (`DSI-1` preferred over `Unknown-1`), surviving the future issue #15 connector rename.
- `tools/s10-phosh/90_beyond2lte_phosh_idle.gschema.override`: opt-in system GSettings override template.
- `tools/s10-phosh/s10-phosh-idle.conf.example` & `tools/s10-phosh/s10-phosh-idle.service`: opt-in per-user config and systemd user unit.
- `tools/s10-phosh/test-phosh-idle.py`: offline unit tests (`make -C tools/s10-phosh check`).

### Installation Paths (Opt-in, No Kernel Changes)

`phoc.ini` has no idle or DPMS timer keys; Phoc delegates idle detection via `ext_idle_notifier_v1` to Phosh/`gsd-power`, which reads GSettings. Two opt-in installation paths are provided:

1. **Per-user `systemd` unit (recommended — overrides user `dconf` drift cleanly on every Phosh login)**:
   ```sh
   make -C tools/s10-phosh install-user
   make -C tools/s10-phosh install-idle-config
   systemctl --user daemon-reload
   systemctl --user enable s10-phosh-idle.service
   ```
   `s10-phosh-idle.service` runs as a `Type=oneshot` unit (`PartOf=graphical-session.target`, `After=mobi.phosh.Shell.service org.gnome.SettingsDaemon.Power.service`, guarded by `ConditionPathExists=%h/.config/phosh/idle.conf`) and invokes `s10-phosh-idle apply-policy --config ~/.config/phosh/idle.conf`.
2. **System-wide GSettings schema override (alternative default for fresh user profiles)**:
   ```sh
   sudo install -m 0644 tools/s10-phosh/90_beyond2lte_phosh_idle.gschema.override \
       /usr/share/glib-2.0/schemas/99_z_beyond2lte_phosh_idle.gschema.override
   sudo glib-compile-schemas /usr/share/glib-2.0/schemas
   ```
   Installing as `99_z_beyond2lte_phosh_idle.gschema.override` sorts lexically after Nura's `99_nura_no_lockscreen.gschema.override` (`idle-delay=0`). Existing per-user `dconf` keys still take precedence over schema defaults.

### Justification of Image + Touch Restoration (DPMS-on & Input-Wake Paths)

Every step of the restore path was verified in `/usr/bin/phoc`, `/usr/libexec/phosh`, `/usr/lib/udev/`, and kernel source:

1. **Image restore (DPMS-on path)**:
   - Setting `org.gnome.Mutter.DisplayConfig.PowerSaveMode = 0` (either automatically from `gsd-power` on user activity or manually via `s10-phosh-idle wake`) instructs `phosh` (`phosh_monitor_manager_set_power_save_mode`) to send `zwlr_output_power_v1.set_mode(ON)` to `phoc`.
   - `phoc` (`phoc_output_handle_output_power_manager_set_mode`) commits DRM CRTC `active=1` (`1440×3040@60`) on `Unknown-1` (or future `DSI-1`).
   - Under `simpledrm`, `drm_sysfb_plane_helper_atomic_update()` immediately blits the compositor's damage/shadow buffer back into `0xca000000`, restoring the previous Phosh image with zero reboot or mode loss.
2. **Hardware Input-Wake path (why `KEY_POWER` wakes, while touch does NOT while blanked)**:
   - Live inspection of `/usr/bin/phoc` confirms two intentional mobile behaviors:
     - While an output is disabled (`dpms=Off`), `phoc` **drops touch events** (`Touch event ignored since output '%s' is disabled.`) to prevent pocket touches.
     - On key press, `phoc` checks `phoc_keyboard_is_wakeup_key()` using `gmobile` udev properties (`GM_WAKEUP_KEY_*`, default `1` for all keys except explicitly masked keys).
   - Live `udevadm info -q property -n /dev/input/event2` (`gpio-keys`) shows:
     - `GM_WAKEUP_KEY_114=0` (`KEY_VOLUMEDOWN` masked by `/usr/lib/udev/rules.d/20-volume-keys-input.rules`)
     - `GM_WAKEUP_KEY_115=0` (`KEY_VOLUMEUP` masked)
     - `TAGS=:power-switch:` and **`KEY_POWER` (116, `gpa2-4`, `wakeup-source` in `exynos9820-common.dtsi`) remains an active wakeup key (`key_power_is_wakeup = True`)**.
   - Pressing `KEY_POWER` triggers `phoc_desktop_notify_activity()` -> `ext_idle_notifier_v1` -> `phosh` `IdleMonitor` `AddUserActiveWatch` (`WatchFired`) + `XF86PowerOff` -> `gsd-power` sets `PowerSaveMode = 0` -> DPMS-on. Because `power-button-action = 'nothing'` and `enable-suspend = false`, pressing `KEY_POWER` wakes the screen cleanly without triggering suspend or shutdown.
3. **Touch restoration path (`s6sy761`, `/dev/input/event1`)**:
   - Verified in `drivers/input/touchscreen/s6sy761.c`: `s6sy761_input_open()` sends `S6SY761_SENSE_ON` once when `libinput` opens `/dev/input/event1`; `s6sy761_input_close()` (`S6SY761_SENSE_OFF`) is only invoked when the evdev fd closes.
   - During userspace DPMS Off without system suspend, `libseat`/`logind` keeps the VT active, `libinput` keeps `/dev/input/event1` open, and `s6sy761` regulators (`ldo19m`, `ldo27m`) remain enabled.
   - Therefore, the instant `phoc` re-enables `Unknown-1` (`wlr_output->enabled = true`), `phoc` stops filtering touch events and `s6sy761` resumes delivering calibrated portrait touch coordinates immediately. *(Note: once native suspend #14 or native panel reset #15 is introduced later, `s6sy761` regulator/sense re-init must be re-verified separately.)*

---

## 4. Follow-up Measurements & Current Dependency Matrix

### 4.1 Live Measurements After PR #103 & PR #104 [**Measured**]

1. **Blank -> Wake DPMS cycle (2026-12-01 `01:1x UTC`, `7.2.0-rc2-gb3c763bc892c`, Coordinator)**:
   - `s10-phosh-idle` `blank` -> `PowerSaveMode=3`, `card0-Unknown-1` `disabled/dpms=Off`, `fb0/blank=4`; `wake` -> `PowerSaveMode=0`, `ScreenSaver=false`, `card0-Unknown-1` `enabled/dpms=On`, `rc=0`.
   - `phoc` journal confirmed both directions: `01:13:19 connector Unknown-1: Turning off` -> `01:13:23 connector Unknown-1: Modesetting with 1440x3040 @ 60.000 Hz`.
2. **Dimming milestone (2026-12-01 `02:1x–02:4x UTC`, `7.2.0-rc2-g8f9b0d4369ad`, PR [#104](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/104) / PR [#105](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/105), `s6e3ha9_beyond2_bl.dry_run=1`)**:
   - The three defects originally staged in [`tools/s10-phosh/patches/0001-backlight-s6e3ha9-beyond2-fix-dt-phandle-and-probe.patch`](../../tools/s10-phosh/patches/0001-backlight-s6e3ha9-beyond2-fix-dt-phandle-and-probe.patch) were reconciled into `main` in PR #104 (`83ad30099`), alongside `simpledrm` software Gamma-LUT (`CRTC 37`, 256 entries).
   - `/sys/class/backlight/s6e3ha9-beyond2` registered below `card0-Unknown-1` (`max_brightness=255`, `scale=non-linear`, `dry_run=Y`).
   - `gsd-power` idle-dim transitioned `brightness` `128 -> 78` (`02:12:31 -> 02:15:01 UTC`), `HasBrightnessControl=true`, `NightLightSupported=true`, and both `No backlight` and `Failed to set gamma` disappeared from `journalctl -b`; `phoc` fired DPMS Off at `02:16:11 UTC` (`PowerSaveMode=3`). See [display-brightness.md](display-brightness.md).
3. **Read-only re-verification on `7.2.0-rc2-g38b0e16cdc9c` (2026-12-02 `04:25–04:48 UTC`, strictly read-only, zero live display toggles during WLAN soak)**:
   - **Correction to pre-session assumption**: `/sys/class/backlight` is **not** empty on `7.2.0-rc2-g38b0e16cdc9c` (`/sys/class/leds` remains empty). `s6e3ha9_beyond2_bl` probed cleanly at `2.189529 s` (`DSIM rst 00000000 link1 04000000 pll 00000001 ... fifo 00005507 cmd 00000000`, `backlight registered below card0-Unknown-1`) with **`dry_run=N`** (no `dry_run=1` parameter on `/proc/cmdline`).
   - `systemd-backlight@backlight:s6e3ha9-beyond2.service` restored saved brightness `78/255` at `04:25:30 UTC` (`brightness=78`, `actual_brightness=78`, `bl_power=0`, `scale=non-linear`, `type=raw`) with **0 DSIM command/AOR errors** in `dmesg`.
   - `phoc` modeset `Unknown-1` (`1440x3040 @ 60.000 Hz`, Panfrost `Mali-G76 MC12`) at `04:25:36 UTC`, then automatically turned `Unknown-1` off at `04:31:33 UTC` (driven by user `dconf` `idle-delay=uint32 300`): `PowerSaveMode=3`, `ScreenSaver=true`, `HasBrightnessControl=true`, `NightLightSupported=true`, `card0-Unknown-1` `connected/disabled/dpms=Off`, `fb0/blank=4`, `wlr-randr Enabled: no`, and `0` `No backlight` / `Failed to set gamma` lines in `journalctl -b`.
   - Input event node numbering shifted cleanly on this boot (`gpio-keys` on `/dev/input/event1` with `KEY_POWER_wakeup=True` / `GM_WAKEUP_KEY_114=0` / `GM_WAKEUP_KEY_115=0` / `TAGS=:power-switch:`; `s6sy761` on `/dev/input/event2`).
   - `tools/s10-phosh/s10-phosh-idle verify-restore` returned **`PASS` (`rc=0`)** across all six read-only invariants (`display_config_reachable`, `screensaver_reachable`, `internal_connector_connected`, `touchscreen_present`, `key_power_wakeup_enabled`, `no_suspend_guard_ok`).
4. **Read-only re-verification & `power-profiles-daemon` timeout hardening on `7.2.0-rc2-g4b1096ac3a6a` (2026-12-02 `13:00–13:06 UTC`, strictly read-only — zero live display toggles, no build/install/reboot)**:
   - Confirmed `/sys/class/backlight/s6e3ha9-beyond2` probed cleanly at `2.233133 s` / `2.244378 s` below `card0-Unknown-1` (`DSIM rst 00000000 link1 06000635 pll 00000001 ... fifo 00001507 cmd 00000000`, `dry_run=N`, `brightness=78/255`, `actual_brightness=78`, `bl_power=0`, `scale=non-linear`, `type=raw`, `0` DSIM errors); `/sys/class/leds` is empty.
   - `phoc` modeset `Unknown-1` (`1440x3040 @ 60.000 Hz`, Panfrost `Mali-G76 MC12`) at `12:35:17 UTC` and automatically blanked `Unknown-1` at `12:41:15 UTC` (user `dconf` `idle-delay=uint32 300`, `idle-activation-enabled=true`): `PowerSaveMode=3`, `ScreenSaver=true`, `HasBrightnessControl=true`, `NightLightSupported=true`, `card0-Unknown-1` `connected/disabled/dpms=Off`, `fb0/blank=4`, `wlr-randr Enabled: no`, `0` `No backlight` / `Failed to set gamma` errors. Input devices on this boot: `s6sy761` on `/dev/input/event1` (`LIBINPUT_CALIBRATION_MATRIX=1 0 0 0 1 0`) and `gpio-keys` on `/dev/input/event2` (`TAGS=:power-switch:`, `KEY_POWER_wakeup=True`).
   - **Live probe bug found & fixed**: while a boot/soak job (`s10-wlan-soak.service`) held `multi-user.target` / `graphical.target` in `start waiting`, `power-profiles-daemon.service` stayed `inactive (dead)` (`start waiting`, `org.freedesktop.UPower.PowerProfiles` `NameHasOwner=false`). The previous `s10-phosh-idle` unconditionally invoked `powerprofilesctl get`, triggering D-Bus activation and crashing `status` / `verify-restore` with `subprocess.TimeoutExpired` after 10 s. Hardened `s10-phosh-idle` with a non-activating `busctl --system ... NameHasOwner` pre-check before calling `powerprofilesctl get`, `(OSError, subprocess.SubprocessError)` handling across all read-only probes, and clean exit `124` on `apply-policy` timeout. Re-verified live on `7.2.0-rc2-g4b1096ac3a6a`: `s10-phosh-idle status` and `s10-phosh-idle verify-restore` now finish in `< 1 s` with **`PASS` (`rc=0`)** and zero D-Bus activation side effects (`make -C tools/s10-phosh check`: `26/26` unit tests + `udevadm verify` PASS).

### 4.2 Open Dependency Matrix

| Capability | Current (`main` + `simpledrm` + `s6e3ha9_beyond2_bl`) | Remaining Prerequisite / Verification | Tracked In |
| --- | --- | --- | --- |
| Automatic idle timer & DPMS Off (AMOLED black scanout) + DPMS On image restore | **Measured** (`phoc` `Turning off` -> `Modesetting 1440x3040@60`, `PowerSaveMode 3 <-> 0`, `dpms Off <-> On`) | Opt-in persistence via `s10-phosh-idle.service` or schema override; physical finger-tap after wake (owner check) | [#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28) |
| Idle dimming (`idle-dim`) & `simpledrm` Gamma-LUT | **Merged & probed on `main`** (PR [#104](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/104) / [#105](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/105): `/sys/class/backlight/s6e3ha9-beyond2`, `HasBrightnessControl=true`, `NightLightSupported=true`, `dry_run=N` 0 errors on `g38b0e16cdc9c`) | Human visual confirmation of OLED dimming (Gamma-LUT + live AOR) | [#7](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/7) |
| True hardware panel power-off (MIPI DCS `0x28`/`0x10`, DPU/rail off) | **Blocked** (`simpledrm` keeps DECON0/DSIM0/D-PHY/DDIC active; `atomic_disable` only zeroes framebuffer RAM) | Native Exynos9820 DECON0 + DSIM0 + S6E3HA9 DRM driver (`DSI-1`), keeping `simpledrm` fallback | [#15](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/15) |
| Full system suspend (`s2idle` / `mem`) | **Intentionally disabled** (`no-suspend` guard verified OK) | Verified suspend/resume + touch/modem/Wi-Fi recovery | [#14](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14) |

---

## 5. Verification Status & Remaining Owner Checklist

- **Measured (automated / coordinator)**:
  1. Read-only baseline & restore readiness: `tools/s10-phosh/s10-phosh-idle status` and `tools/s10-phosh/s10-phosh-idle verify-restore` (**PASS** on `7.2.0-rc2-g38b0e16cdc9c` and `7.2.0-rc2-g4b1096ac3a6a`, 2026-12-02).
  2. DPMS Blank -> Wake cycle: `PowerSaveMode 3 -> 0`, `dpms Off -> On`, `phoc` `Turning off` -> `Modesetting 1440x3040 @ 60.000 Hz` (2026-12-01, `7.2.0-rc2-gb3c763bc892c`).
  3. Idle dimming sysfs & D-Bus wiring: `/sys/class/backlight/s6e3ha9-beyond2` (`brightness 128 -> 78`), `HasBrightnessControl=true`, `NightLightSupported=true`, 0 `No backlight` / `Failed to set gamma` errors (2026-12-01 `dry_run=Y` & 2026-12-02 `dry_run=N`).
- **Not measured (pending human/owner check or future issues)**:
  1. **Physical `KEY_POWER` wake & finger-tap touch check** (run outside active soak windows):
     ```sh
     tools/s10-phosh/s10-phosh-idle blank
     ```
     - Confirm touching the screen while blanked does **not** wake (Phoc pocket-touch guard).
     - Press physical `KEY_POWER` once and confirm display + `s6sy761` touch immediately respond without triggering suspend/poweroff. Fallback over SSH: `tools/s10-phosh/s10-phosh-idle wake`.
  2. **Visual OLED dimming confirmation**: observe panel luminance drop during `gsd-power` idle-dim and restore on wake (tracks [#7](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/7)).
  3. **Opt-in persistent no-suspend idle policy** (when desired by owner):
     ```sh
     tools/s10-phosh/s10-phosh-idle apply-policy --idle-delay 120 --dry-run
     make -C tools/s10-phosh install-user install-idle-config
     systemctl --user daemon-reload && systemctl --user enable --now s10-phosh-idle.service
     ```
  4. **True hardware panel power-off** (MIPI DCS `DISPOFF`/`SLPIN`, DPU gating): blocked on native DECON/DSIM bring-up ([#15](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/15)).
