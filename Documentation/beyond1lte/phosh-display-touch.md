# Phosh Display, Touch Mapping and Rotation Sync on `beyond1lte` (SM-G973F)

Root-cause analysis, measured evdev/libinput/Wayland evidence, userspace fix, installation, and verification results for [issue #182](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/182) on Samsung Galaxy S10 (`beyond1lte`, SM-G973F, host `mb013`) running mainline Linux `7.2.0-rc2-g9d36288c3cee` with Phoc `0.59.0` / Phosh `0.59.0` / libinput `1.32.0`.

---

## 1. Hardware & Live Display/Touch Baseline [**Measured**]

| Component | Measured State on `mb013` (`7.2.0-rc2-g9d36288c3cee`) |
| --- | --- |
| Display driver & DRM node | `simple-framebuffer` (`ca000000.framebuffer`) -> `simpledrm`, `/sys/class/drm/card0-Unknown-1`, `1440x3040@60 Hz`, `dummy-panel` `66 mm x 140 mm` |
| GPU render node | `panfrost` `1.6.0` (`18500000.gpu`, `/dev/dri/card1`, Mali-G76 MC12 GLES 3.1) |
| Phoc / Phosh | `Phoc 0.59.0`, `phosh 99990.59.0-r1`, `libinput 1.32.0-r0` (`wlr-randr` not installed on image) |
| Touchscreen hardware | `samsung,s6sy761` on `hsi2c10` (`104b0000.i2c`, `0-0048`), `/dev/input/event1`, `ID_PATH=platform-104b0000.i2c`, `ID_INTEGRATION=internal` |
| `evdev` `EVIOCGABS` (`event1`) | `ABS_X`: `0..4096`, `ABS_Y`: `0..4096`, `ABS_MT_POSITION_X`: `0..4096`, `ABS_MT_POSITION_Y`: `0..4096`, `ABS_MT_SLOT`: `0..15` (16 slots), `ABS_MT_TOUCH_MAJOR/MINOR`: `0..255`, `ABS_MT_TRACKING_ID`: `0..65535` |
| Accelerometer | None exposed (`/sys/bus/iio/devices` has no accelerometer) |

Both the panel (`1440 x 3040`) and the `s6sy761` digitizer (`0..4096 x 0..4096`) are natively portrait-aligned (`0 deg`).

---

## 2. Root Cause: Why Phoc `0.59.0` Leaves Touch Portrait Under `simpledrm` [**Measured**]

Inspection of `/usr/bin/phoc` (`0.59.0`, bundled wlroots) and live `org.gnome.Mutter.DisplayConfig.GetCurrentState` / `wl_touch` measurements established why touch coordinates stay unrotated when `Unknown-1` is rotated:

1. **In `wlr_cursor` (`cursor_touch_down` / `cursor_touch_motion` -> `apply_output_transform`)**:
   - `wlr_cursor` applies `output->transform` to normalized `[0, 1]^2` touch coordinates **only if** `wlr_cursor_map_input_to_output(cursor, dev, output)` has been called (`cursor_device->mapped_output != NULL`).
   - Otherwise, `wlr_cursor_absolute_to_layout_coords()` scales raw normalized `(x, y)` linearly onto `(layout_box.width, layout_box.height)` with **zero rotation**.
2. **In Phoc's input mapping (`phoc_seat_add_input_mapping_settings` / `map_input_device`)**, Phoc checks three sources to map a `WLR_INPUT_DEVICE_TOUCH`:
   - `gsettings` `org.gnome.desktop.peripherals.touchscreen` `output = [make, model, serial]`: skipped if `["", "", ""]`, otherwise matched against `wlr_output->{make, model, serial}` — all `NULL` on `simpledrm` `Unknown-1` (`(null)/(null)/(null)`), so it cannot match.
   - `wlr_touch->output_name`: Phoc `0.59.0` / bundled wlroots does not read udev `WL_OUTPUT` and does not import `libinput_device_get_output_name()`. Setting `ENV{WL_OUTPUT}="Unknown-1"` in udev was tested live on `mb013` and had no effect.
   - `phoc_desktop_get_builtin_output()` -> `phoc_output_is_builtin()`: checks only `LVDS-`, `eDP-`, `DSI-`, `DPI-` (and `WL-`, `X11-`, `HEADLESS-` under `PHOC_DEBUG=fake-builtin`), **not `Unknown-`**. Consequently `DisplayConfig` reports `'is-builtin': <false>` for `Unknown-1`.
3. **Result**: Phoc never maps `s6sy761` to `Unknown-1`, so `libinput` receives identity `[1, 0, 0, 0, 1, 0]` and `wlr_cursor` maps raw portrait `(x, y)` directly onto the landscape `(3040 x 1440)` or `(760 x 360)` layout box without rotating axes.

No kernel or Device Tree change is required; the digitizer and `s6sy761` driver (`0..4096`) are healthy.

---

## 3. Userspace Fix Architecture

Because `phoc 0.59.0` cannot be configured via `phoc.ini`, `gsettings`, or `WL_OUTPUT` to treat `Unknown-1` as built-in, rotation alignment is solved cleanly in userspace using `libinput`'s `LIBINPUT_CALIBRATION_MATRIX` synchronized to `zwlr_output_manager_v1`:

1. **Udev rule ([`90-beyond1lte-touchscreen.rules`](90-beyond1lte-touchscreen.rules))**:
   - Guards on `/sys/firmware/devicetree/base/compatible` containing `samsung,beyond1lte` and matches `s6sy761` on `platform-104b0000.i2c`.
   - Sets `ID_INPUT=1`, `ID_INPUT_TOUCHSCREEN=1`, `ID_INTEGRATION=internal`, and default `LIBINPUT_CALIBRATION_MATRIX="1 0 0 0 1 0"`.
   - When `Unknown-*` is present and no `DSI-*` connector exists, imports `/var/lib/beyond1lte-touch/matrix.env`. Once native DECON/DSIM (`DSI-1`) replaces `simpledrm`, Phoc will natively map `DSI-1` as built-in and `LIBINPUT_CALIBRATION_MATRIX` automatically stays identity (`1 0 0 0 1 0`) to prevent double-rotation.
2. **Sync daemon & CLI ([`beyond1lte-touch-rotation`](beyond1lte-touch-rotation))**:
   - Connects to the active Wayland compositor socket (`/run/user/*/wayland-0`) via `zwlr_output_manager_v1` (pure Python, no `wlr-randr` dependency).
   - Ignores `enabled=0` (DPMS off / idle blanking) so blanking does not reset the matrix.
   - Maps `Unknown-1`'s active `wl_output` transform to the matching `wlroots` `apply_output_transform()` affine matrix:

     | `wl_output` Transform | Logical Size (`scale=4`) | `LIBINPUT_CALIBRATION_MATRIX` | Coordinate Mapping `(x', y')` |
     | --- | --- | --- | --- |
     | `normal` (`0`) | `360 x 760` | `1 0 0 0 1 0` | `(x, y)` |
     | `90` (`1`) | `760 x 360` | `0 -1 1 1 0 0` | `(1 - y, x)` |
     | `180` (`2`) | `360 x 760` | `-1 0 1 0 -1 1` | `(1 - x, 1 - y)` |
     | `270` (`3`) | `760 x 360` | `0 1 0 -1 0 1` | `(y, 1 - x)` |

   - Whenever the active transform changes (or differs from udev/state on startup), atomically writes `/var/lib/beyond1lte-touch/matrix.env` and emits `udevadm trigger --subsystem-match=input --sysname-match=<eventN> --action=remove` followed by `--action=add` so Phoc's `libinput` context cleanly closes and re-opens `event1` with the new matrix without restarting Phoc.
   - Also provides `--status`, `--once`, and `--set <transform> [--scale S]` (via `zwlr_output_manager_v1`) since `wlr-randr` is absent from the base image.
3. **Systemd unit & installer**:
   - [`beyond1lte-touch-rotation.service`](beyond1lte-touch-rotation.service): runs `/usr/local/sbin/beyond1lte-touch-rotation --watch` (`After=greetd.service systemd-udevd.service`, `WantedBy=multi-user.target`).
   - [`install-beyond1lte-touch-rotation`](install-beyond1lte-touch-rotation): installs the rule, daemon, and service, initializes `/var/lib/beyond1lte-touch/matrix.env`, reloads udev/systemd, enables and starts the service, and prints `--status`.

---

## 4. Measured Results on `mb013` [**Measured**]

### Before Fix (Unmapped `Unknown-1`, `scale=1.0`, virtual `0..4096` uinput probe)

| Transform | Surface Size | Physical Normalized Tap `(x, y)` | Expected `(x', y')` | Measured `wl_touch.down` | Outcome |
| --- | --- | --- | --- | --- | --- |
| `normal` | `1440 x 3040` | `(0.20, 0.20)` / `(0.80, 0.20)` | `(288.0, 608.0)` / `(1152.0, 608.0)` | `(287.86, 607.70)` / `(1151.79, 607.70)` | Aligned (portrait) |
| `90` | `3040 x 1440` | `(0.20, 0.20)` / `(0.80, 0.20)` | `(2432.0, 288.0)` / `(2432.0, 1152.0)` | `(607.70, 287.86)` / `(2431.55, 287.86)` | **Unrotated** (portrait axes on landscape) |
| `180` | `1440 x 3040` | `(0.20, 0.20)` / `(0.80, 0.20)` | `(1152.0, 2432.0)` / `(288.0, 2432.0)` | `(287.86, 607.70)` / `(1151.79, 607.70)` | **Unrotated** |
| `270` | `3040 x 1440` | `(0.20, 0.20)` / `(0.80, 0.20)` | `(608.0, 1152.0)` / `(608.0, 288.0)` | `(607.70, 287.86)` / `(2431.55, 287.86)` | **Unrotated** |

### After Fix + Cold Restart of `greetd`/`phoc`/`udev` (`scale=4.0`)

Verified on `mb013` after installing via `sudo ./Documentation/beyond1lte/install-beyond1lte-touch-rotation`, cold-restarting `greetd.service`, re-triggering udev `remove`+`add` on `/dev/input/event1`, and starting `beyond1lte-touch-rotation.service`:

- **Cold-start persistence at `transform=270, scale=4.0`**:
  - `udevadm test` on `event1` matched `90-beyond1lte-touchscreen.rules` and imported `LIBINPUT_CALIBRATION_MATRIX=0 1 0 -1 0 1` from `/var/lib/beyond1lte-touch/matrix.env`.
  - `beyond1lte-touch-rotation.service` started (`active (running)`), survived the `phrog` greeter -> `phosh` Wayland socket transition via automatic reconnect, and reported `sync: head=Unknown-1 transform=270 matrix='0 1 0 -1 0 1' changed=False nodes=event1`.
- **All 4 transforms (`normal` -> `90` -> `180` -> `270`)**:
  - At every transform, `udevadm info` on `/dev/input/event1` (`s6sy761`) and `libinput_device_config_calibration_get_matrix()` via `/usr/lib/libinput.so.10` matched the expected matrix (`[1,0,0,0,1,0]`, `[0,-1,1,1,0,0]`, `[-1,0,1,0,-1,1]`, `[0,1,0,-1,0,1]`).
  - Wayland `wl_touch.down` tap target accuracy measured via fullscreen `zwlr_layer_shell_v1` overlay + `uinput` `0..4096` virtual touchscreen importing `/var/lib/beyond1lte-touch/matrix.env` across 4 targets `(0.2, 0.2)`, `(0.8, 0.2)`, `(0.2, 0.8)`, `(0.5, 0.5)`:

    | Transform | Surface Size | `s6sy761` `libinput` Matrix | Measured `wl_touch.down` vs Expected Logical Pixels | Max Error |
    | --- | --- | --- | --- | --- |
    | `normal` | `360 x 760` | `[1.0, 0.0, 0.0, 0.0, 1.0, 0.0]` | `(71.96, 151.93)` / `(72, 152)`, `(287.95, 151.93)` / `(288, 152)`, `(71.96, 607.89)` / `(72, 608)`, `(179.96, 379.91)` / `(180, 380)` | `0.11 px` |
    | `90` | `760 x 360` | `[0.0, -1.0, 1.0, 1.0, 0.0, 0.0]` | `(152.11, 71.96)` / `(152, 72)`, `(608.07, 71.96)` / `(608, 72)`, `(152.11, 287.95)` / `(152, 288)`, `(380.09, 179.96)` / `(380, 180)` | `0.11 px` |
    | `180` | `360 x 760` | `[-1.0, 0.0, 1.0, 0.0, -1.0, 1.0]` | `(72.05, 152.11)` / `(72, 152)`, `(288.04, 152.11)` / `(288, 152)`, `(72.05, 608.07)` / `(72, 608)`, `(180.04, 380.09)` / `(180, 380)` | `0.11 px` |
    | `270` | `760 x 360` | `[0.0, 1.0, 0.0, -1.0, 0.0, 1.0]` | `(151.93, 72.05)` / `(152, 72)`, `(607.89, 72.05)` / `(608, 72)`, `(151.93, 288.04)` / `(152, 288)`, `(379.91, 180.04)` / `(380, 180)` | `0.11 px` |

- **Unit & static checks**: `./Documentation/beyond1lte/test-beyond1lte-touch-rotation` passed 6/6 (`udevadm verify --no-style` passed; `sh -n` and `DESTDIR` staging passed).
- **Scope note on full power-cycle reboot**: Cold-restart of `greetd.service` + `phoc` + `systemd-udevd` `event1` add + `beyond1lte-touch-rotation.service` was verified on `mb013`. A full OS reboot of `mb013` was not executed from inside this session because the automation runner itself executes on `mb013`.
