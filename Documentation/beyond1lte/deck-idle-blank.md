# Deck Idle Display Blanking on `beyond1lte` (SM-G973F)

Userspace idle display blanking (no suspend) for the `keel` / `deck` / `rudder`
session on Samsung Galaxy S10 (`beyond1lte`, SM-G973F, host `mb013`), tracked in
[issue #540](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/540).

## Why This Exists

- `gsd-power` is not installed and there is no `org.gnome.SettingsDaemon.Power`
  D-Bus service, so `org.gnome.desktop.session idle-delay` (`300`) is not
  enforced automatically.
- `org.gnome.settings-daemon.plugins.power sleep-inactive-battery-type` and
  `sleep-inactive-ac-type` are set to `'nothing'` so idle never triggers
  suspend.
- `wlopm --off` fails because `keel` replies `zwlr_output_power_v1.failed()`.
- Setting `PowerSaveMode` on `org.gnome.Mutter.DisplayConfig` via `busctl --user`
  works:
  - `PowerSaveMode i 3` sets `/sys/class/drm/card0-Unknown-1/dpms` to `Off` and
    `enabled` to `disabled`.
  - `PowerSaveMode i 0` restores `dpms` to `On` and `enabled` to `enabled`.

## Files & Architecture

| Repo file | Installed path | Mode | Role |
| --- | --- | --- | --- |
| [`deck-idle-blank`](deck-idle-blank) | `/usr/local/bin/deck-idle-blank` | `0755` | Waits for `$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY` and `org.gnome.Mutter.DisplayConfig`, reads delay, execs `swayidle -w` |
| [`deck-idle-blank.service`](deck-idle-blank.service) | `/usr/local/lib/systemd/user/deck-idle-blank.service` | `0644` | Systemd user unit (`WantedBy=default.target`, `Restart=on-failure`, `RestartSec=3`, `WAYLAND_DISPLAY=wayland-0`) |
| [`install-beyond1lte-deck-idle-blank`](install-beyond1lte-deck-idle-blank) | n/a | `0755` | Installer (`--force`, `--no-enable`, `--user NAME`, `DESTDIR` support) |
| [`test-beyond1lte-deck-idle-blank`](test-beyond1lte-deck-idle-blank) | n/a | `0755` | Unit tests (script contract, unit contract, `systemd-analyze verify`, mocked runtime, `DESTDIR` staging) |

Delay resolution order in `deck-idle-blank`:
1. `DECK_IDLE_BLANK_SEC` environment variable (if set).
2. `gsettings get org.gnome.desktop.session idle-delay` (trailing integer).
3. Fallback to `300` seconds if empty or non-numeric.
4. `0` disables idle blanking (GNOME convention): exits `0` without starting `swayidle`.

Restart safety across reboots:
- `greetd` starts `initial_session` for user `debian` (`uid 1000`), which starts
  `user@1000.service` and `default.target`.
- Enabling `deck-idle-blank.service` in
  `/home/debian/.config/systemd/user/default.target.wants/` starts it only for
  the graphical `debian` user (not globally for headless accounts).
- Because `deck-idle-blank` polls every `2 s` until both the Wayland socket
  and `org.gnome.Mutter.DisplayConfig` are ready, it handles compositor startup
  ordering without races.

## Install

Requires `swayidle` (`1.8.0-1+b1` on Debian 13 trixie), `busctl`, `gsettings`,
and `awk`.

```sh
sudo ./Documentation/beyond1lte/install-beyond1lte-deck-idle-blank
```

Pass `--user <name>` to target a different graphical user (default `debian`),
`--no-enable` to skip enabling/restarting the user unit, or `DESTDIR=<dir>` to
stage files.

## Tests

```sh
./Documentation/beyond1lte/test-beyond1lte-deck-idle-blank
./Documentation/beyond1lte/test-beyond1lte-touch-rotation
```

Measured results (`mb013`, kernel `7.3.8-g0860dabd419c`):
- `test-beyond1lte-deck-idle-blank`: `10/10` passed (`systemd-analyze verify`,
  mocked `busctl`/`gsettings`/`swayidle`, `DESTDIR` staging).
- `test-beyond1lte-touch-rotation`: `6/6` passed (`udevadm verify --no-style`).

## On-Device Measurements (`mb013`, `7.3.8-g0860dabd419c`)

### Pre-reboot (`boot_id`: `fc510508-5a0d-42fd-abe7-64fb9ed1ed76`)

- Service state: `deck-idle-blank.service` `active` and `enabled`
  (`/home/debian/.config/systemd/user/default.target.wants/deck-idle-blank.service -> /usr/local/lib/systemd/user/deck-idle-blank.service`).
- Active process: exactly 1 `swayidle` process with `timeout 300`.
- `gsettings`: `idle-delay` = `uint32 300`, `sleep-inactive-battery-type` = `'nothing'`, `sleep-inactive-ac-type` = `'nothing'`.
- Real `300 s` idle blank observed on initial inspection: `dpms=Off`, `enabled=disabled`, `PowerSaveMode=i 3`.
- Synthetic `uinput` multitouch wake from `300 s` blank: `dpms=On`, `enabled=enabled`, `PowerSaveMode=i 0` in `1.68 s` (includes `1.0 s` virtual device settle).
- Configured `DECK_IDLE_BLANK_SEC=10` cycle:
  - Blank: `dpms=Off`, `enabled=disabled`, `PowerSaveMode=i 3` at `9.79 s` after `0.5 s` restart settle.
  - Wake (`uinput` multitouch): `dpms=On`, `enabled=enabled`, `PowerSaveMode=i 0` in `1.69 s` (includes `1.0 s` virtual device settle).
  - Restored to `timeout 300` (1 `swayidle` process, `dpms=On`).
- Repo installer verification: `sudo ./Documentation/beyond1lte/install-beyond1lte-deck-idle-blank` exited `0`, printed `enabled` / `active`, left 1 `swayidle` process with `timeout 300`.
- Pre-reboot rollback/safety checks: `issue34.conf`, `safemode.conf`, `fsck.conf`, and default `k7.3.8-g0860dabd419c.conf` all have existing kernel/initrd/DTB files; `watchdog0` `active` (`timeout=60`, `timeleft` sampled `49,47,45`); `beyond1lte-wifi-watchdog.service` `active` + `enabled`; `wlp1s0` `connected`.

### Post-reboot (`boot_id`: `18f6e26f-168e-468a-bf1b-e657d96eeeb3`)

- `deck-idle-blank.service` auto-started: `active`, `enabled`, `1` `swayidle` process with `timeout 300`.
- `gsettings`: `idle-delay` = `uint32 300`, `sleep-inactive-battery-type` = `'nothing'`, `sleep-inactive-ac-type` = `'nothing'`.
- Configured `DECK_IDLE_BLANK_SEC=10` cycle:
  - Blank: `dpms=Off`, `enabled=disabled`, `PowerSaveMode=i 3` at `9.88 s` after `0.5 s` restart settle.
  - Wake (`uinput` multitouch): `dpms=On`, `enabled=enabled`, `PowerSaveMode=i 0` in `1.94 s` (includes `1.0 s` virtual device settle).
  - Restored to `timeout 300` (`1` `swayidle` process, `active`/`enabled`).
- `wlp1s0`: `connected`.
- `beyond1lte-wifi-watchdog.service`: `active` / `enabled`.
- `watchdog0`: `active` (`timeout=60`, `timeleft` sampled `53,51`).

## Not Measured

- Real finger touch wake (only synthetic `uinput` multitouch tested).
- Wake by physical power key.
