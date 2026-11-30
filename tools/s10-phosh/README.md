# `tools/s10-phosh` — Phosh Rotation, Touch Mapping and Persistence (`beyond2lte`)

Userspace udev/hwdb rules, Phoc configuration template, and user-session rotation persistence tooling for Samsung Galaxy S10+ (`beyond2lte`, SM-G975F) running Phosh / Phoc. See [Documentation/beyond2lte/phosh-display-touch.md](../../Documentation/beyond2lte/phosh-display-touch.md) for full hardware evidence and architecture details (issue [#10](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/10)).

## Files

- `70-beyond2lte-touchscreen.hwdb`: systemd hwdb entry setting `LIBINPUT_CALIBRATION_MATRIX=1 0 0 0 1 0` (identity) for `s6sy761` on U-Boot SMBIOS/DMI boots (`svnsamsung:pnSamsungGalaxyS10+(SM-G975F)`).
- `90-beyond2lte-touchscreen.rules`: Device-Tree-guarded udev rule matching `s6sy761` on HSI2C10 (`platform-104b0000.i2c`) when `/sys/firmware/devicetree/base/compatible` contains `samsung,beyond2lte` (works with or without SMBIOS/DMI).
- `phoc.ini.example`: static `/etc/phosh/phoc.ini` reference covering both `Unknown-1` (`simpledrm`) and future `DSI-1` (issue [#15](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/15)).
- `s10-phosh-rotation`: standalone Python 3 helper wrapping `wlr-randr` and `phoc-outputs-states` with a screen-on (`dpms=On`) safety check, `~/.config/phosh/rotation.conf` persistence, connector-rename resilience (`Unknown-1` -> `DSI-1`), and an interactive four-rotation verifier (`90 -> 180 -> 270 -> normal`).
- `s10-phosh-rotation.service`: opt-in systemd user unit reapplying `~/.config/phosh/rotation.conf` on Phosh login.
- `test-phosh-rotation.py`: unit tests for output parsing, config persistence, DPMS guard, calibration matrix math, and connector rename handling.

## Why `LIBINPUT_CALIBRATION_MATRIX` Is Identity (`1 0 0 0 1 0`)

Both the stock S6E3HA9 panel (`1440×3040`) and the `s6sy761` / Y771 touch digitizer (`0..4096 × 0..4096`) are natively portrait-aligned (`0°`). Under wlroots/Phoc, the compositor automatically transforms normalized libinput touch coordinates according to the active `wl_output_transform` (`normal`, `90`, `180`, `270`). Keeping `LIBINPUT_CALIBRATION_MATRIX="1 0 0 0 1 0"` ensures touch matches the display across all four rotations without double-rotating.

## Quick Usage

```sh
# Run unit tests + udev/hwdb validation (no root or system changes required)
make -C tools/s10-phosh check

# Inspect current Phosh output, outputs.gvdb, and touchscreen udev state
tools/s10-phosh/s10-phosh-rotation status

# Set and persist rotation (also updates Phoc's ~/.local/state/phoc/outputs.gvdb)
tools/s10-phosh/s10-phosh-rotation set 90
tools/s10-phosh/s10-phosh-rotation set normal

# Run issue #10 interactive verification (90 -> 180 -> 270 -> normal, restores normal)
tools/s10-phosh/s10-phosh-rotation verify --pause
```

## Optional Installation (Coordinator Action)

```sh
# 1. Install udev rule + hwdb entry (manual coordinator step)
sudo make -C tools/s10-phosh install-udev

# 2. Install optional user-session persistence unit (complements Phoc outputs.gvdb)
make -C tools/s10-phosh install-user
systemctl --user daemon-reload
systemctl --user enable s10-phosh-rotation.service
```
