# Phosh Idle Power on `beyond2lte` (SM-G975F): Analysis, Userspace Policy, and Kernel Follow-up

Read-only live device analysis, kernel source findings (`simpledrm` / S6E3HA9 / draft PR #23), kernel-free userspace idle-power tooling (`tools/s10-phosh/s10-phosh-idle`), image + touch restoration proof, and open kernel/DT follow-up items for issue [#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28).

Every statement below is labeled by evidence class: **Measured** (read directly on `mb007` under `7.2.0-rc2-gb3c763bc892c` on 2026-12-01, strictly read-only, zero configuration changes), **Kernel Source** (verified directly in this repository or branch `origin/issue-21-display-brightness`), or **Not measured** (pending coordinator/owner live verification).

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

### Deliverables Added to `tools/s10-phosh/`

- `tools/s10-phosh/s10-phosh-idle`:
  - `status`: strictly read-only inspection of GSettings, `dconf` drift, `DisplayConfig.PowerSaveMode`, `ScreenSaver.GetActive`, `wlr-randr`, DRM sysfs (`dpms`/`enabled`), `fb0/blank`, `/sys/class/backlight`, `powerprofilesctl`, and wakeup input readiness (`s6sy761` + `gpio-keys`).
  - `apply-policy`: configures `idle-delay`, `idle-activation-enabled`, `idle-dim`, `idle-brightness`, optional `power-saver`, while **hard-enforcing the issue #14 no-suspend invariant** (`sleep-inactive-ac-type='nothing'`, `sleep-inactive-battery-type='nothing'`, `power-button-action='nothing'`, `sm.puri.phosh enable-suspend=false`).
  - `blank` / `wake` / `cycle`: uses D-Bus `org.gnome.Mutter.DisplayConfig.PowerSaveMode` (`3` = OFF, `0` = ON) + `org.gnome.ScreenSaver.SetActive(false)` (works without `wlr-dpms`/`wlopm`). `cycle` wraps the timed blank test in `try ... finally: wake()` so the panel never stays dark on error or Ctrl-C.
  - Connector-agnostic (`DSI-1` preferred over `Unknown-1`), surviving the future issue #15 connector rename.
- `tools/s10-phosh/90_beyond2lte_phosh_idle.gschema.override`: opt-in system GSettings override template.
- `tools/s10-phosh/s10-phosh-idle.conf.example` & `tools/s10-phosh/s10-phosh-idle.service`: opt-in per-user config and systemd user unit.
- `tools/s10-phosh/test-phosh-idle.py`: offline unit tests (`make -C tools/s10-phosh check`).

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

## 4. Open Kernel / DT Follow-up Section (NOT Built, NOT Installed, NOT Booted)

To preserve the active `out/` build cycle and avoid deploying any untested kernel display change to `mb007`, **no kernel or DTS file in the active build tree was modified**.

Instead, a staged, unapplied follow-up patch targeting draft PR #23 (`origin/issue-21-display-brightness`) is prepared at:
- [`tools/s10-phosh/patches/0001-backlight-s6e3ha9-beyond2-fix-dt-phandle-and-probe.patch`](../../tools/s10-phosh/patches/0001-backlight-s6e3ha9-beyond2-fix-dt-phandle-and-probe.patch)

### Open Dependency Matrix

| Capability | Current (`main` + `simpledrm`) | Kernel/DT Prerequisite | Tracked In |
| --- | --- | --- | --- |
| Automatic idle timer & DPMS Off (AMOLED black scanout) | **Available now** via Phosh/Phoc `zwlr_output_power_v1` | None (userspace policy only) | [#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28) |
| Visible pre-blank dimming (`idle-dim`) & brightness slider | **Blocked** (`/sys/class/backlight` empty; no gamma LUT) | Safe S6E3HA9 backlight driver (reconcile PR #23 + staged patch + hardware safety review) or native DSI panel backlight | [#7](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/7) |
| True hardware panel power-off (MIPI DCS `0x28`/`0x10`, DPU/rail off) | **Blocked** (`simpledrm` keeps DECON0/DSIM0/D-PHY/DDIC active) | Native Exynos9820 DECON0 + DSIM0 + S6E3HA9 DRM driver (`DSI-1`), keeping `simpledrm` fallback | [#15](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/15) |
| Full system suspend (`s2idle` / `mem`) | **Intentionally disabled** | Verified suspend/resume + touch/modem/Wi-Fi recovery | [#14](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14) |

---

## 5. Coordinator Verification Checklist [**Not measured**]

Execute manually on the device only when ready (not executed during this analysis session):

1. **Read-only baseline check** (safe anytime):
   ```sh
   tools/s10-phosh/s10-phosh-idle status
   ```
2. **Self-recovering DPMS blank -> wake test** (no suspend, always wakes after 5 s):
   ```sh
   tools/s10-phosh/s10-phosh-idle cycle --duration 5
   ```
   Verify visually and in output:
   - During blank: panel turns visually black, `PowerSaveMode=3`, `dpms=Off`, `fb0/blank=4`, `wlr-randr Enabled: no`.
   - After wake: previous Phosh image restores cleanly, `PowerSaveMode=0`, `dpms=On`, `wlr-randr Enabled: yes`.
   - Owner taps a UI control on screen and confirms `s6sy761` touch input responds accurately.
3. **Physical `KEY_POWER` wake test**:
   ```sh
   tools/s10-phosh/s10-phosh-idle blank
   ```
   - Confirm touching the screen while blanked does **not** wake (expected Phoc pocket-touch guard).
   - Press physical `KEY_POWER` once and confirm display and touch immediately restore without triggering suspend/poweroff.
   - Fallback from SSH if needed: `tools/s10-phosh/s10-phosh-idle wake`.
4. **Opt-in persistent no-suspend idle policy** (reconciles user `dconf` explicitly):
   ```sh
   tools/s10-phosh/s10-phosh-idle apply-policy --idle-delay 120 --dry-run
   tools/s10-phosh/s10-phosh-idle apply-policy --idle-delay 120
   ```
   Wait 120 s untouched, confirm automatic blank, wake via `KEY_POWER`, confirm touch + image + no suspend (`journalctl -b` has no `PM: suspend entry`).
5. **Visible dimming verification (after issue [#7](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/7) exposes `/sys/class/backlight/*`)**:
   - Re-run `tools/s10-phosh/s10-phosh-idle status` and verify `Hardware dimming: True`.
   - Confirm `gsd-power` no longer logs `couldn't change dimming: ... No backlight`, visibly dims at ~4/5 of `idle-delay`, then blanks at `idle-delay`, and restores full brightness + touch on `KEY_POWER`.
