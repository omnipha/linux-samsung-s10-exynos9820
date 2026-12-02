# `tools/s10-phosh` — Phosh Rotation, Touch Mapping, and Idle Power (`beyond2lte`)

Userspace udev/hwdb rules, Phoc configuration template, user-session rotation persistence tooling, and no-suspend idle-power tooling for Samsung Galaxy S10+ (`beyond2lte`, SM-G975F) running Phosh / Phoc. See:
- [Documentation/beyond2lte/phosh-display-touch.md](../../Documentation/beyond2lte/phosh-display-touch.md) (issue [#10](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/10))
- [Documentation/beyond2lte/phosh-idle-power.md](../../Documentation/beyond2lte/phosh-idle-power.md) (issue [#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28))

## Files

- `70-beyond2lte-touchscreen.hwdb`: systemd hwdb entry setting `LIBINPUT_CALIBRATION_MATRIX=1 0 0 0 1 0` (identity) for `s6sy761` on U-Boot SMBIOS/DMI boots (`svnsamsung:pnSamsungGalaxyS10+(SM-G975F)`).
- `90-beyond2lte-touchscreen.rules`: Device-Tree-guarded udev rule matching `s6sy761` on HSI2C10 (`platform-104b0000.i2c`) when `/sys/firmware/devicetree/base/compatible` contains `samsung,beyond2lte` (works with or without SMBIOS/DMI).
- `phoc.ini.example`: static `/etc/phosh/phoc.ini` reference covering both `Unknown-1` (`simpledrm`) and future `DSI-1` (issue [#15](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/15)).
- `s10-phosh-rotation`: standalone Python 3 helper wrapping `wlr-randr` and `phoc-outputs-states` with a screen-on (`dpms=On`) safety check, `~/.config/phosh/rotation.conf` persistence, connector-rename resilience (`Unknown-1` -> `DSI-1`), and an interactive four-rotation verifier (`90 -> 180 -> 270 -> normal`).
- `s10-phosh-rotation.service`: opt-in systemd user unit reapplying `~/.config/phosh/rotation.conf` on Phosh login.
- `test-phosh-rotation.py`: unit tests for output parsing, config persistence, DPMS guard, calibration matrix math, and connector rename handling.
- `s10-phosh-idle`: standalone Python 3 helper for issue [#28](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/28) providing strictly read-only, timeout-resilient `status` inspection (GSettings, dconf drift, `DisplayConfig.PowerSaveMode`, `NightLightSupported`, `Shell.Brightness.HasBrightnessControl`, DRM `dpms`/`fb0`, `/sys/class/backlight` incl. `scale` & `dry_run`, non-activating `PowerProfiles` `NameHasOwner` check, wakeup keys), read-only `verify-restore` readiness check, opt-in `apply-policy` enforcing the issue [#14](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14) no-suspend guard, and self-recovering coordinator DPMS `blank`/`wake`/`cycle` tests via `org.gnome.Mutter.DisplayConfig`.
- `90_beyond2lte_phosh_idle.gschema.override`: opt-in GSettings schema override template for no-suspend Phosh idle policy (`idle-delay=120`, `idle-dim=true`, `enable-suspend=false`, `sleep-inactive-*-type='nothing'`).
- `s10-phosh-idle.conf.example` & `s10-phosh-idle.service`: opt-in user config and systemd user unit to apply the no-suspend idle policy on Phosh login.
- `test-phosh-idle.py`: unit tests for idle status parsing, backlight `scale`/`dry_run` inspection, D-Bus brightness/NightLight introspection, non-activating `PowerProfiles` checks & subprocess timeout resilience, dconf drift detection, no-suspend guard enforcement, restore-path readiness verification, template validation, and `finally`-block wake recovery.
- `patches/0001-backlight-s6e3ha9-beyond2-fix-dt-phandle-and-probe.patch`: historical staged patch against draft PR [#23](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/23) (reconciled in PR [#104](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/104) for issue [#7](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/7); retained for reference, NOT part of the kernel build).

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

# Read-only idle-power status (issue #28, no configuration changes)
tools/s10-phosh/s10-phosh-idle status

# Read-only restore-path readiness check (DPMS-on, KEY_POWER, touch, no-suspend guard)
tools/s10-phosh/s10-phosh-idle verify-restore

# Preview no-suspend idle policy commands (dry-run only)
tools/s10-phosh/s10-phosh-idle apply-policy --idle-delay 120 --dry-run

# Coordinator test: timed blank -> wake cycle (always wakes on exit; issue #28)
tools/s10-phosh/s10-phosh-idle cycle --duration 5
```

## Optional Installation (Coordinator Action)

```sh
# 1. Install udev rule + hwdb entry (manual coordinator step)
sudo make -C tools/s10-phosh install-udev

# 2. Install optional user-session persistence & idle-policy units
make -C tools/s10-phosh install-user
systemctl --user daemon-reload

# 2a. Enable rotation persistence (complements Phoc outputs.gvdb; issue #10)
systemctl --user enable s10-phosh-rotation.service

# 2b. Enable no-suspend idle policy on Phosh login (issue #28; keeps suspend off)
make -C tools/s10-phosh install-idle-config
systemctl --user enable s10-phosh-idle.service

# 3. Alternative system-wide GSettings default (sorts after 99_nura_no_lockscreen)
#    Note: per-user dconf entries still override system schema defaults.
sudo install -m 0644 tools/s10-phosh/90_beyond2lte_phosh_idle.gschema.override \
    /usr/share/glib-2.0/schemas/99_z_beyond2lte_phosh_idle.gschema.override
sudo glib-compile-schemas /usr/share/glib-2.0/schemas
```
