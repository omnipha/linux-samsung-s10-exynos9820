# `tools/s10-haptics` — `beyond2lte` Haptic Profile & Verification Helpers

Profile configuration, `feedbackd` device theme, and measurement helper for the
Samsung Galaxy S10+ (`beyond2lte`, `SM-G975F`) MAX77705 LRA haptic actuator
(`max77693-haptic`, PWM `10510000.pwm` channel 1, regulator `haptic` at 1.8 V).

Reference evidence:
- Issue [#13](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/13)
- Full measurement log: [Documentation/beyond2lte/haptics-13.md](../../Documentation/beyond2lte/haptics-13.md)

## Files

- `10-beyond2lte-haptic.conf`: Shell-parseable profile reference recording the
  `feedbackd` compatible (`samsung,beyond2lte`), device metadata
  (`/dev/input/event0`, `max77693-haptic`), and the measured magnitude ladder.
- `samsung,beyond2lte.json`: Native `feedbackd` (`>= 0.8.x`) device theme
  inheriting `default` and overriding the `quiet` profile's haptic feedback
  magnitudes and durations for the MAX77705 LRA. Audio (`full`) and LED
  (`silent`) profiles are inherited unchanged.
- `s10-haptic-measure.py`: Reproducible `EVIOCSFF` (`FF_RUMBLE`) magnitude
  sweep helper reading `/sys/kernel/debug/pwm` and `/sys/class/regulator/`.
- `s10-haptic-check.sh`: Read-only verification hook checking config syntax,
  `fbd-theme-validate` (when available), `"$device"` theme selection (`theme='default'`),
  expected PWM duty values (`28991`/`33568`/`38146` ns), and `/dev/input/event0` binding.
- `test-haptic-selection.py` & `Makefile`: Unit tests and `make -C tools/s10-haptics check`
  target covering `$device` selection, `90_beyond2lte_feedbackd.gschema.override`,
  and rejection of `theme='samsung,beyond2lte'`.

## Basis of Chosen Magnitudes (Measured, 2026-12-02)

Measured on `beyond2lte` (`7.2.0-rc2-g38b0e16cdc9c`, 3 runs x 400 ms
`FF_RUMBLE` per magnitude via `EVIOCSFF` on `/dev/input/event0`, live
`feedbackd-0.8.10` master `FF_GAIN = 0xc000` / 75 %):

| Profile role | `feedbackd` magnitude | `FF_RUMBLE` hex | Measured PWM `duty_cycle` (period `48828 ns`) | Duty ratio |
|---|---:|---:|---:|---:|
| Button / key click (`button-pressed`, `key-pressed`, `15 ms`) | `0.25` | `0x4000` | `28991 ± 0 ns` | `59.37 %` |
| Notifications / rumble (`notification-new-generic`, `message-new-instant`) | `0.50` | `0x8000` | `33569 ± 0 ns` | `68.75 %` |
| Incoming call / alarm (`phone-incoming-call`, `alarm-clock-elapsed`) | `0.75` | `0xc000` | `38146 ± 0 ns` | `78.12 %` |
| Emergency cellbroadcast (`message-new-cellbroadcast`) | `1.00` | `0xffff` | `42724 ± 0 ns` | `87.50 %` |

`max77693-haptic` maps zero force to 50 % PWM duty (`24414 ns`) and full drive
to 100 % duty (`48828 ns`), scaled by `ff-memless` `FF_GAIN` (`0xc000` = 75 %
under `feedbackd`). `0x4000` (`0.25`) gives `+4577 ns` above the 50 % center —
clearly above the lowest steps (`0x1000` `+1144 ns`, `0x2000` `+2288 ns`) while
preserving linear headroom up to `0xffff` (`+18310 ns`).

## Installation (Manual, Not Applied Automatically)

`feedbackd` resolves `<compatible>.json` from `$XDG_CONFIG_HOME/feedbackd/themes/`
(user override) or `/usr/share/feedbackd/themes/` (system-wide).

User-level install (recommended for testing without modifying `/usr`):

```sh
install -Dm644 tools/s10-haptics/samsung,beyond2lte.json \
    "${XDG_CONFIG_HOME:-$HOME/.config}/feedbackd/themes/samsung,beyond2lte.json"
killall -HUP feedbackd
```

System-wide install (optional):

```sh
sudo install -Dm644 tools/s10-haptics/samsung,beyond2lte.json \
    /usr/share/feedbackd/themes/samsung,beyond2lte.json
sudo install -Dm644 tools/s10-haptics/10-beyond2lte-haptic.conf \
    /etc/s10-haptics/10-beyond2lte-haptic.conf
killall -HUP feedbackd
```

## Input Device Stability & Udev Notes (Documentation Only)

On `beyond2lte`, `max77693-haptic` consistently binds as `/dev/input/event0`,
and upstream `/usr/lib/udev/rules.d/72-feedbackd.rules` already matches it by
driver name:

```udev
SUBSYSTEM=="input", KERNEL=="event*", ENV{ID_INPUT}=="1", SUBSYSTEMS=="input", ATTRS{name}=="max77693-haptic", TAG+="uaccess", ENV{FEEDBACKD_TYPE}="vibra"
```

Udev also already provides a deterministic by-path symlink:
`/dev/input/by-path/platform-15d60000.i2c-platform-max77705-haptic-event`.

If additional input drivers ever shift the `eventN` index and a short stable
symlink is desired for scripts, the following udev rule can be installed
manually as `/etc/udev/rules.d/73-beyond2lte-haptic-symlink.rules` (**not**
applied automatically):

```udev
SUBSYSTEM=="input", KERNEL=="event*", SUBSYSTEMS=="input", ATTRS{name}=="max77693-haptic", SYMLINK+="input/beyond2lte-haptic"
```

## Validation

```sh
make -C tools/s10-haptics check
```
