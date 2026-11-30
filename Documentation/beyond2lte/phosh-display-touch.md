# Phosh Display, Touch Mapping and Persistence on `beyond2lte` (SM-G975F)

Architecture, stock hardware evidence, touchscreen coordinate transform analysis, Wayland/Phosh persistence paths, and coordinator verification checklist for issue [#10](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/10) on the Samsung Galaxy S10+ (`beyond2lte`, SM-G975F).

Every claim below is labeled with its evidence class: **Stock** (extracted from this unit's stock DTBO overlay 09 `/dev/sda13` merged onto base DTB `/dev/sda12`, recovery `last_kmsg` logs, or pinned vendor kernel `LineageOS/android_kernel_samsung_exynos9820` commit `4bcfb0263b21b553760a3bdce542452db3184820`), **Measured** (read directly on this SM-G975F under mainline Linux `7.2.0-rc2-g4335ac7b815f` with Phoc 0.58.0 / Phosh 0.58.0), or **Not measured** (pending live owner touch-hit check or coordinator reboot test).

---

## 1. Display Panel Orientation: Stock S6E3HA9 vs Current `simple-framebuffer`

### Stock Panel Geometry (`s6e3ha9_beyond2`) [**Stock**]

From this unit's stock merged device tree (`base.dtb` `/dev/sda12` + `overlay09.dtbo` `/dev/sda13`, `ro.boot.revision = 26`, `ro.boot.dtbo_idx = 9`) and pinned LineageOS `arch/arm64/boot/dts/samsung/exynos9820-display-lcd.dtsi` + `drivers/video/fbdev/exynos/panel/s6e3ha9/s6e3ha9_beyond2_a3_s0_panel.h`:

| Property | Stock DT / Panel Driver | Meaning |
| --- | --- | --- |
| Panel node & lookup | `panel@0` -> `s6e3ha9_beyond2` (`s6e3ha9_beyond2_a3_s0_default`) | Samsung S6E3HA9 AMOLED DDIC |
| Native resolution | `resolution = <0x5a0 0xbe0>` (`1440 × 3040`) | **Portrait native** (`width < height`, 0° / `normal`) |
| Physical size | `size = <0x46 0x94>` (`70 mm × 148 mm`) | Portrait aspect ratio (~522 ppi) |
| DSI mode & timing | `mode = <2>` (command mode), `timing,refresh = <60>`, `data_lane = <4>`, `dsc_en = <1>`, `dsc_slice_num = <2>`, `dsc_slice_h = <40>` | 4-lane MIPI DSI with 2-slice DSC |
| Multi-resolution modes | `mres_width = <1440 1080 720>`, `mres_height = <3040 2280 1520>` | Hardware scaler options (WQHD+ / FHD+ / HD+) |
| GRAM address window | CASET `0x0000..0x059F` (`0..1439`), PASET `0x0000..0x0BDF` (`0..3039`) | Native portrait scan-out; no panel rotation or axis flip |

### Current Mainline `simple-framebuffer` / `simpledrm` [**Measured**]

In `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`, the active display path is the bootloader-initialized framebuffer:

- DT node `framebuffer@ca000000` (`compatible = "simple-framebuffer"`): `1440 × 3040`, stride `5760` (`1440 × 4`), `a8r8g8b8`, `dummy-panel { width-mm = <70>; height-mm = <147>; }` (1 mm shorter than stock `70 × 148 mm`).
- Live kernel `7.2.0-rc2-g4335ac7b815f`:
  - `/sys/class/graphics/fb0/name` = `simpledrmdrmfb`, `virtual_size` = `1440,3040`, `rotate` = `0`.
  - `/sys/class/drm/card0-Unknown-1`: `status = connected`, `dpms = On`, `modes = 1440x3040`.
  - Phoc 0.58.0 uses `/dev/dri/card0 (simpledrm)` with the `pixman` renderer (`wlr-randr` reports `Unknown-1`, `Physical size: 70x147 mm`, `1440x3040 px, 60.000000 Hz`, `Transform: normal`, `Scale: 3.000000` -> `480 × 1013` logical portrait desktop).

**Conclusion**: Both the hardware S6E3HA9 panel and the active `simple-framebuffer` / `simpledrm` output are natively **portrait `1440 × 3040` (`0°` / `normal`)** with zero hardware rotation offset between them.

### Dependency on Issue [#15](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/15) (Native DECON/DSIM Panel Driver)

Native display bring-up (DECON0 `0x19030000` + DSIM0 `0x19080000` + S6E3HA9 panel) is tracked separately in **issue #15** and is intentionally out of scope here. Relevant impacts on Phosh rotation and persistence when #15 lands:

1. **Connector rename**: `simpledrm` exposes `Unknown-1` (`(null) (null) (Unknown-1)` in Phoc's state database). A native MIPI DSI DRM connector will expose `DSI-1`, which will not match saved `Unknown-1` keys in `~/.local/state/phoc/outputs.gvdb` or static `[output:Unknown-1]` entries in `/etc/phosh/phoc.ini`.
2. **Display power / DPMS / backlight**: Under `simpledrm`, DPMS stays `On` and `/sys/class/backlight` is empty. Dimming, blanking, and idle power ([#7](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/7), [#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28)) and suspend/resume ([#14](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14)) require #15 first.

---

## 2. Touchscreen (`sec,sec_ts` / `s6sy761` on HSI2C10) Geometry

### Hardware & Stock DT Evidence [**Stock**; **Measured**]

| Property | Stock merged DT (`overlay09` + `base`) | Mainline DT & Live `7.2.0-rc2-g4335ac7b815f` |
| --- | --- | --- |
| Bus & MMIO address | `hsi2c@104B0000` (`&hsi2c_10`, USI03 in PERIC0) | `hsi2c10: i2c@104b0000` (`i2c0` alias, `platform-104b0000.i2c`, 400 kHz) |
| I2C address & IC | `0x48`, `compatible = "sec,sec_ts"`, `sec,firmware_name = "tsp_sec/y771_beyond2_phole.bin"` | `0-0048`, `compatible = "samsung,s6sy761"`, sysfs `devid = 0x3771` (Y771 controller) |
| Interrupt | `sec,irq_gpio = <&gpa1 0 0>`, `sec,irq_type = <0x2008>` (`IRQF_TRIGGER_LOW \| IRQF_ONESHOT`) | `interrupts-extended = <&gpa1 0 IRQ_TYPE_LEVEL_LOW>` |
| Supplies | `tsp_io` (`LDO19M` 1.8 V), `tsp_avdd` (`LDO27M` 3.0 V) | `vdd-supply = <&ldo19m>`, `avdd-supply = <&ldo27m>` |
| Coordinate range | `sec,max_coords = <4096 4096>` (`sec_ts.c` uses `coords - 1 = 4095`) | `S6SY761_PANEL_INFO` (`0x23`) -> `ABS_X`/`ABS_Y`/`ABS_MT_POSITION_X`/`ABS_MT_POSITION_Y`: `min=0, max=4096, res=0` |
| Multi-touch slots | Up to 10–17 fingers | `ABS_MT_SLOT`: `min=0, max=16` (17 slots, `tx_channel = 17`) |
| Axis inversion / swap | None in `exynos9820-beyondlte_input_common.dtsi` or `exynos9820-beyond2lte_input_common.dtsi` | None; native portrait `(X, Y)` matches portrait `1440 × 3040` panel |

*(Note: `bringup-evidence.md` previously listed HSI2C10 as `0x10840000` in the issue #18 sensor table; stock `merged09.dts` confirms `0x10840000` is `uart1`, while `hsi2c10` is `0x104b0000` in both stock DT and mainline `exynos9820.dtsi`.)*

### Mainline `drivers/input/touchscreen/s6sy761.c` Observations [**Measured**]

No kernel or device-tree change is required for issue #10:

1. **No DT orientation overrides needed**: Because the digitizer firmware emits portrait-native `(0..4096, 0..4096)` coordinates aligned with the native portrait `1440 × 3040` display, neither `touchscreen-inverted-x/y` nor `touchscreen-swapped-x-y` is needed. (Note that mainline `s6sy761_report_coordinates()` calls `input_report_abs()` directly rather than `touchscreen_report_pos()`, so DT inversion/swap properties would be ignored by the driver anyway.)
2. **Harmless `dmesg` probe warning**: `s6sy761 0-0048: the axis have not been set` is logged on every boot because `s6sy761_probe()` checks `input_abs_get_max(input, ABS_X/Y)` immediately before `input_mt_init_slots()` copies `ABS_MT_POSITION_X/Y` into `ABS_X/Y`. Live `EVIOCGABS` confirms all four axes are configured to `0..4096`.
3. **Live `libinput` state**: `sudo libinput list-devices` reports `Device: s6sy761`, `Kernel: /dev/input/event1`, `Id: i2c:0000:0000`, `Capabilities: touch`, `Calibration: identity matrix`.

---

## 3. wlroots / Phosh Touchscreen Transform Mechanism

### Two-Layer Coordinate Pipeline

Under Wayland (`libinput` -> `wlroots` -> `Phoc 0.58.0` -> `Phosh`):

1. **Layer 1 — `libinput` static calibration (`LIBINPUT_CALIBRATION_MATRIX` via udev/hwdb)**:
   - `libinput` normalizes raw evdev `(x, y)` from `[0, 4096] × [0, 4096]` to `[0.0, 1.0] × [0.0, 1.0]` and multiplies by the 2×3 affine matrix `LIBINPUT_CALIBRATION_MATRIX = "a b c d e f"`.
   - This matrix compensates **only for fixed physical mounting misalignment** between the touch digitizer and the panel's native scan-out orientation.
   - On `beyond2lte`, the digitizer and panel are physically aligned at `0°` (portrait), so `LIBINPUT_CALIBRATION_MATRIX` **must remain the identity matrix `1 0 0 0 1 0`** under wlroots/Phoc.
2. **Layer 2 — wlroots / Phoc dynamic output transform (`wlr_cursor` / `PhocTouch`)**:
   - Phoc maps the internal touchscreen onto the internal output (`Unknown-1` under `simpledrm`, `DSI-1` once #15 lands) and applies the output's current `wl_output_transform` (`normal`, `90`, `180`, `270`) dynamically whenever `wlr-randr` or Phosh rotates the display.
   - **Important**: Setting a non-identity rotation matrix in `LIBINPUT_CALIBRATION_MATRIX` while Phoc is also applying `wlr-randr --transform <angle>` will **double-rotate** touch coordinates and break touch alignment at `normal` (`0°`) and other rotations.

### Transform Matrix Reference (All Four Rotations)

| Display Transform (`wlr-randr`) | Logical Desktop (`Scale: 3`) | `LIBINPUT_CALIBRATION_MATRIX` under Phoc / wlroots | Equivalent 2×3 Affine Matrix (for static / non-rotating consumers only) |
| --- | --- | --- | --- |
| `normal` (`0°`) | `480 × 1013` (portrait) | `1 0 0 0 1 0` (identity) | `1 0 0 0 1 0` |
| `90` (`90°` CCW in Wayland / `wlr-randr`)* | `1013 × 480` (landscape) | `1 0 0 0 1 0` (identity; compositor rotates) | `0 -1 1 1 0 0` (90° CW) / `0 1 0 -1 0 1` (90° CCW) |
| `180` (`180°` inverted portrait) | `480 × 1013` (portrait inverted) | `1 0 0 0 1 0` (identity; compositor rotates) | `-1 0 1 0 -1 1` |
| `270` (`270°` CCW / `90°` CW) | `1013 × 480` (landscape inverted) | `1 0 0 0 1 0` (identity; compositor rotates) | `0 1 0 -1 0 1` (270° CW) / `0 -1 1 1 0 0` (270° CCW) |

\*In Wayland `wl_output.transform`, `90` / `180` / `270` denote counter-clockwise rotation of the output buffer (matching `wlr-randr --transform`). Because wlroots transforms touch coordinates using the exact inverse of the active `wl_output_transform`, keeping `LIBINPUT_CALIBRATION_MATRIX="1 0 0 0 1 0"` in udev/hwdb keeps touch aligned for **all four rotations** (`normal`, `90`, `180`, `270`) simultaneously.

### Udev Rule vs hwdb Matching on `beyond2lte`

Live inspection on `7.2.0-rc2-g4335ac7b815f` showed two distinct match paths:

- **U-Boot SMBIOS/DMI hwdb path**: U-Boot populates `/sys/class/dmi/id/modalias` with `svnsamsung:pnSamsungGalaxyS10+(SM-G975F)` from DT `model`, so `tools/s10-phosh/70-beyond2lte-touchscreen.hwdb` matches `evdev:name:s6sy761:dmi:*:svnsamsung:pnSamsungGalaxyS10+(SM-G975F):*` via `/usr/lib/udev/rules.d/60-evdev.rules`.
- **DT-guarded udev rule path (no DMI required)**: `tools/s10-phosh/90-beyond2lte-touchscreen.rules` checks `/sys/firmware/devicetree/base/compatible` for `samsung,beyond2lte` and matches `ATTRS{name}=="s6sy761"` on `ENV{ID_PATH}=="platform-104b0000.i2c"`, setting `ID_INPUT=1`, `ID_INPUT_TOUCHSCREEN=1`, `ID_INTEGRATION=internal`, and `LIBINPUT_CALIBRATION_MATRIX="1 0 0 0 1 0"`. This works identically even if booted without SMBIOS/DMI.
- **Multi-output `WL_OUTPUT` caution**: `libinput` supports `ENV{WL_OUTPUT}` to pin a touchscreen to a named DRM connector when external displays are attached. Do **not** hardcode `ENV{WL_OUTPUT}="Unknown-1"` in default rules, because issue #15 will rename the connector to `DSI-1`; commented guidance is included in `90-beyond2lte-touchscreen.rules`.
- **Sway comparison**: Under Sway (another wlroots compositor), the equivalent persistent configuration is `output Unknown-1 transform <normal|90|180|270> scale 3` (or `DSI-1` after #15) and `input "0:0:s6sy761" { calibration_matrix 1 0 0 0 1 0; map_to_output Unknown-1 }` in `~/.config/sway/config`, or `kanshi` profiles via `zwlr_output_manager_v1`.

---

## 4. Rotation Persistence Paths & Lockscreen State

### Persistence Mechanisms in Phoc 0.58.0 / Phosh 0.58.0

Three layered persistence paths exist (from highest to lowest precedence):

1. **Static compositor config (`/etc/phosh/phoc.ini`) — highest precedence**:
   - `/usr/bin/phosh-session` checks `/etc/phosh/phoc.ini` before falling back to `/usr/share/phosh/phoc.ini`.
   - `[output:Unknown-1]` (and `[output:DSI-1]` once #15 lands) with `scale = 3` and `rotate = normal|90|180|270` overrides `outputs.gvdb` on every boot. Template provided in `tools/s10-phosh/phoc.ini.example`.
2. **Native Phoc dynamic state database (`~/.local/state/phoc/outputs.gvdb`) — active by default [**Measured write & boot-load**]**:
   - On startup, `phoc` logs `Loading saved output state for '(null) (null) (Unknown-1)'` from `~/.local/state/phoc/outputs.gvdb`.
   - Whenever `wlr-randr --output Unknown-1 --transform <normal|90|180|270>` executes (`zwlr_output_manager_v1`), `phoc` immediately persists the new transform into `outputs.gvdb` (`phoc_outputs_states_save_async`), inspectable via `phoc-outputs-states --show="(null) (null) (Unknown-1)"`.
   - Limitation: keyed by output identifier `'(null) (null) (Unknown-1)'`, so it will not carry over automatically when #15 renames the connector to `DSI-1`.
3. **Connector-agnostic user-session helper (`tools/s10-phosh/`)**:
   - `s10-phosh-rotation` wraps `wlr-randr` + `phoc-outputs-states`, enforces the screen-on (`dpms == On`) safety check, stores the desired transform/scale in `~/.config/phosh/rotation.conf`, and can reapply it on login via opt-in user unit `s10-phosh-rotation.service` (`~/.config/systemd/user/s10-phosh-rotation.service`).
   - Auto-detects the internal connector (`DSI-1` preferred if present, else `Unknown-1`), surviving the #15 connector transition cleanly.

### Lockscreen & Suspend Policy [**Measured**]

Current device configuration (read live on `7.2.0-rc2-g4335ac7b815f`):

- `/etc/systemd/user/mobi.phosh.Shell.service.d/unlocked.conf`: `ExecStart=/usr/libexec/phosh --unlocked`.
- `gsettings`:
  - `sm.puri.phosh.lockscreen require-unlock` = `false`
  - `org.gnome.desktop.screensaver idle-activation-enabled` = `false`
  - `org.gnome.desktop.session idle-delay` = `0`
  - `sm.puri.phosh enable-suspend` = `false`
  - `org.gnome.settings-daemon.peripherals.touchscreen orientation-lock` = `false`
- Note on Phosh lockscreen rotation: `PhoshRotationManager` saves `prelock transform` and forces portrait when locking, then restores `prelock transform` on unlock. Because `phosh` starts with `--unlocked` and idle/suspend locking is disabled, the lockscreen does not engage on boot. **Lockscreen survival after suspend or explicit lock remains Not measured** (system suspend is issue [#14](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14) and panel blanking is [#15](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/15)/[#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28)).

---

## 5. Accelerometer Auto-Rotation Scope (`iio-sensor-proxy` & Issues #5 / #18 / #8)

- **Userspace readiness [**Measured**]**: `iio-sensor-proxy.service` is installed (`static`, currently `inactive (dead)` because no IIO accelerometer device is exposed). Phosh (`PhoshSensorProxyManager`) natively consumes D-Bus `net.hadess.SensorProxy` (`AccelerometerOrientation`) and gates auto-rotation via `org.gnome.settings-daemon.peripherals.touchscreen orientation-lock`.
- **Hardware & scope boundary [**Stock**]**: On `beyond2lte`, the accelerometer/gyroscope is **not** connected directly to an SoC I2C bus; it sits behind the **Broadcom BCM4773 / BCM47752 Sensor Hub MCU** on `spi17` (`0x10970000`, USI16). Stock merged DT overlay 09 specifies `ssp-acc-position = <4>` and `ssp-mag-position = <7>` on `BCM4773@0`.
- **Coordination**: Sensor hub transport, firmware load, and IIO sensor exposure belong to issues [#5](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/5), [#18](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/18), and [#8](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/8) (see [gnss-bcm4773.md](gnss-bcm4773.md)) and are **not implemented here**. Once the sensor hub exposes an IIO accelerometer (`/sys/bus/iio/devices/iio:device*`), `iio-sensor-proxy` will activate automatically via udev, and axis alignment corresponding to `ssp-acc-position = <4>` can be provided via DT `mount-matrix` or `60-sensor.hwdb` `ACCEL_MOUNT_MATRIX`.

---

## 6. Live Measurement Results (2026-11-30) & Coordinator Verification Checklist

### Measured Live on `7.2.0-rc2-g4335ac7b815f` (2026-11-30, no reboot) [**Measured**]

Executed against the live Phoc 0.58.0 / Phosh 0.58.0 session on `Unknown-1` (`dpms: On`, `1440x3040@60 Hz`, `Scale: 3.000000`):

- `wlr-randr --output Unknown-1 --transform <90|180|270|normal>` succeeded for all four transforms with zero compositor errors (`phoc` modeset cleanly on `Unknown-1` each step).
- After every transform, **both** `wlr-randr` and `phoc-outputs-states --show="(null) (null) (Unknown-1)"` read back the matching `Transform` (`90` -> `180` -> `270` -> `normal`), and `/home/user/.local/state/phoc/outputs.gvdb` mtime advanced on every step.
- Display was restored to `Transform: normal` at the end of the run.
- `sudo libinput list-devices` confirmed `s6sy761` (`/dev/input/event1`) has `Calibration: identity matrix`; `EVIOCGABS` confirmed `0..4096 × 0..4096` and 17 MT slots (`0..16`).

### Remaining Acceptance Measurements (Coordinator + Owner) [**Not measured**]

The following items from issue #10 cannot be completed without physical touch interaction and a reboot, and must be executed by the coordinator / device owner:

1. **Install udev rule (optional/recommended) and verify `LIBINPUT_CALIBRATION_MATRIX` on live device**:
   ```sh
   sudo install -m 0644 tools/s10-phosh/90-beyond2lte-touchscreen.rules /etc/udev/rules.d/
   sudo install -m 0644 tools/s10-phosh/70-beyond2lte-touchscreen.hwdb /etc/udev/hwdb.d/
   sudo systemd-hwdb update
   sudo udevadm control --reload
   sudo udevadm trigger --subsystem-match=input --action=change
   udevadm info --query=property -n /dev/input/event1 | grep -E 'LIBINPUT_CALIBRATION_MATRIX|ID_INPUT_TOUCHSCREEN|ID_INTEGRATION'
   ```
   Expected output:
   ```text
   ID_INPUT_TOUCHSCREEN=1
   ID_INTEGRATION=internal
   LIBINPUT_CALIBRATION_MATRIX=1 0 0 0 1 0
   ```

2. **Owner-confirmed touch hits across all four rotations (`90`, `180`, `270`, `normal`)**:
   ```sh
   XDG_RUNTIME_DIR=/run/user/$(id -u) WAYLAND_DISPLAY=wayland-0 \
     tools/s10-phosh/s10-phosh-rotation verify --pause
   ```
   At each step (`90`, `180`, `270`, `normal`), verify:
   - `wlr-randr` reports the requested `Transform`.
   - `phoc-outputs-states --show="(null) (null) (Unknown-1)"` reports the matching `Transform`.
   - The owner taps a visible UI target (e.g. a corner quick-setting or app icon) and confirms the hit lands accurately before pressing Enter.
   - `normal` is restored at the end.

3. **Reboot persistence test (one reboot cycle)**:
   ```sh
   # Before reboot: set 90-degree transform and confirm outputs.gvdb (and optionally rotation.conf)
   XDG_RUNTIME_DIR=/run/user/$(id -u) WAYLAND_DISPLAY=wayland-0 \
     tools/s10-phosh/s10-phosh-rotation set 90
   phoc-outputs-states --show="(null) (null) (Unknown-1)"
   # Expected: Transform: 90

   # Reboot device (coordinator action)
   # After reboot, verify rotation survived:
   XDG_RUNTIME_DIR=/run/user/$(id -u) WAYLAND_DISPLAY=wayland-0 \
     tools/s10-phosh/s10-phosh-rotation status
   # Expected: wlr-randr Transform: 90, phoc-outputs-states Transform: 90

   # Restore portrait orientation:
   XDG_RUNTIME_DIR=/run/user/$(id -u) WAYLAND_DISPLAY=wayland-0 \
     tools/s10-phosh/s10-phosh-rotation set normal
   ```
   *(If testing the connector-agnostic user unit as well, run `make -C tools/s10-phosh install-user && systemctl --user enable s10-phosh-rotation.service` before the reboot.)*

4. **Lockscreen check**:
   - Confirm lockscreen stays away on reboot (`phosh --unlocked`, `require-unlock=false`).
   - Lockscreen-after-suspend remains blocked on suspend ([#14](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14)) and native display blanking ([#15](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/15), [#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28)).
