# samsung-beyond2lte: Debian trixie headless UI session (keel + deck + rudder)

Reproducible build, launch, and verification record for running the Omnipha
mobile interface stack (`keel`, `deck`, `rudder`) together as one headless
Wayland session inside the Debian `trixie` (`arm64`) `systemd-nspawn` container
at `/var/lib/machines/debian-s10` on Galaxy S10+ (`beyond2lte`), tracked in
[omnipha/images#9](https://github.com/omnipha/images/issues/9).

> [!NOTE]
> This is a local headless verification inside `systemd-nspawn` beside the
> untouched Nura host session and `/boot` loader configuration. It is **not**
> a flashable image, **not** an `omnipha/builder` artifact, and **not** a
> bare-metal display boot. See [README.md](README.md) for the base rootfs
> setup ([#7](https://github.com/omnipha/images/issues/7)).

## Source commits and companion PRs

Upstream `phoc`/`phosh`/`stevia` v0.59.0 targets Debian `forky`/`sid` and GNOME
49 schemas. Three companion PRs adapt the Omnipha forks cleanly for Debian 13
(`trixie`) without changing binary, package, or session names:

| Component | Repository | Base `main` commit | PR & head commit |
| --- | --- | --- | --- |
| `keel` (`phoc` 0.59.0) | [omnipha/keel](https://github.com/omnipha/keel) | `2534f5d97ecae6255ca6a4b76402b13cb67682e7` | [omnipha/keel#2](https://github.com/omnipha/keel/pull/2) (`4f9d510`) |
| `deck` (`phosh` 0.59.0) | [omnipha/deck](https://github.com/omnipha/deck) | `69fee97cbb513a124846fae0d668dc44f01bf484` | [omnipha/deck#2](https://github.com/omnipha/deck/pull/2) (`72badb6`) |
| `rudder` (`phosh-osk-stevia` 0.59.0) | [omnipha/rudder](https://github.com/omnipha/rudder) | `cf8f22a16cf5d23e229eab11700ca86ef77b7ac9` | [omnipha/rudder#2](https://github.com/omnipha/rudder/pull/2) (`eadcc16`) |

Pinned upstream build prerequisites installed to `/usr/local` inside `debian-s10`
for `keel`'s embedded `wlroots` `0.20.2` (since `trixie` ships older versions):

- `pixman` tag `pixman-0.46.4` (`9cc163c9da0fb4da430641715313d95a6ec466d9`)
- `libdrm` tag `libdrm-2.4.134` (`e984d448b8b17aab853369e6c203e53719f46de1`)
- `wayland-protocols` tag `1.50` (`3eab2dccf4bfdd85c16d312a6c8c8fbc2a6e73a8`) — needed for `text-input-unstable-v3` v2 (`show_input_panel` / `preedit_hint`)

`trixie-backports` packages installed inside `debian-s10`:

- `libwayland-dev` `1.26.0-1~bpo13+1` (and `libwayland-server0`, `libwayland-client0`, `libwayland-cursor0`, `libwayland-egl1`, `libwayland-bin`)
- `libxkbcommon-dev` `1.13.1-1~bpo13+1` (and `libxkbcommon0`, `libxkbregistry-dev`, `libxkbregistry0`)
- `wayland-protocols` `1.47-1~bpo13+1` (superseded in `pkg-config` by `1.50` in `/usr/local/share/pkgconfig`)

## 1. Prepare Debian trixie build environment in `debian-s10`

All commands run inside the booted `debian-s10` container via `systemd-run --machine=debian-s10` without modifying the host root or UI services.

Install base build tools, enable `trixie-backports` for Wayland/xkbcommon, and clone sources as `debian`:

```sh
sudo systemd-run --machine=debian-s10 --pipe --wait --quiet /bin/bash -c '
apt-get update
apt-get install -y --no-install-recommends git build-essential ca-certificates meson ninja-build pkgconf
echo "deb https://deb.debian.org/debian trixie-backports main" > /etc/apt/sources.list.d/trixie-backports.list
apt-get update
apt-get install -y -t trixie-backports libxkbcommon-dev libwayland-dev wayland-protocols
'
```

Install `keel` build dependencies (with `pkg.phoc.embedwlroots,nodoc` profiles) and build/install the three newer `wlroots 0.20.2` prerequisites (`pixman 0.46.4`, `libdrm 2.4.134`, `wayland-protocols 1.50`) to `/usr/local`:

```sh
# Inside debian-s10 as debian (~/src):
git clone --depth 1 --branch pixman-0.46.4 https://gitlab.freedesktop.org/pixman/pixman.git ~/src/pixman
meson setup ~/src/pixman/_build ~/src/pixman --prefix=/usr/local -Dtests=disabled -Ddemos=disabled
ninja -C ~/src/pixman/_build -j4
sudo ninja -C ~/src/pixman/_build install

git clone --depth 1 --branch libdrm-2.4.134 https://gitlab.freedesktop.org/mesa/drm.git ~/src/drm
meson setup ~/src/drm/_build ~/src/drm --prefix=/usr/local -Dtests=false -Dman-pages=disabled \
  -Dfreedreno=disabled -Dvc4=disabled -Detnaviv=disabled -Damdgpu=disabled \
  -Dradeon=disabled -Dnouveau=disabled -Dvmwgfx=disabled -Dintel=disabled
ninja -C ~/src/drm/_build -j4
sudo ninja -C ~/src/drm/_build install

git clone --depth 1 --branch 1.50 https://gitlab.freedesktop.org/wayland/wayland-protocols.git ~/src/wayland-protocols
meson setup ~/src/wayland-protocols/_build ~/src/wayland-protocols --prefix=/usr/local -Dtests=false
ninja -C ~/src/wayland-protocols/_build -j4
sudo ninja -C ~/src/wayland-protocols/_build install
sudo ldconfig
```

Key Debian `trixie` package versions recorded in `debian-s10`:
`meson 1.7.0-1`, `ninja-build 1.12.1-1+b1`, `gcc 4:14.2.0-1`, `pkgconf 1.8.1-4`,
`libdconf-dev 0.40.0-5`, `libsoup-3.0-dev 3.6.5-3`, `libevince-dev 48.1-3+deb13u1`,
`gnome-shell-common 48.7-0+deb13u2`, `gsettings-desktop-schemas 48.0-1`,
`libgtk-3-dev 3.24.49-3`, `libgtk-4-dev 4.18.6+ds-2`, `libadwaita-1-dev 1.7.6-1~deb13u1`,
`libhandy-1-dev 1.8.3-2`, `libfeedback-dev 0.8.2-1`, `grim 1.4.0+ds-2+b2`.

## 2. Build in dependency order: `keel` -> `deck` -> `rudder`

Run one build at a time with `-j4` (host RAM: `11374 MiB`, ~8 GB available during builds, zero swap used).

### 2.1 Build, test, and install `keel` (`phoc` 0.59.0)

Uses the documented `-Dembed-wlroots=enabled --default-library=static` path
(`wlroots 0.20.2` and `gmobile 0.6.0.beta1` built via meson subprojects) plus the
`PIDFD_GET_INFO` guard from [omnipha/keel#2](https://github.com/omnipha/keel/pull/2):

```sh
sudo apt-get build-dep -y -P pkg.phoc.embedwlroots,nodoc ~/src/keel
meson setup -Dembed-wlroots=enabled --default-library=static _build
meson compile -C _build -j4
xvfb-run -s -noreset meson test -C _build
sudo meson install -C _build
sudo ldconfig
```

Verified result:
- `24/24` tests passed (`Ok: 24, Fail: 0, Skipped: 0`).
- Installed `/usr/local/bin/phoc` (`Phoc 0.59.0 - Phone compositor`), `wlroots-0.20` (`0.20.2`), and `gmobile` (`0.6.0.beta1`).

### 2.2 Build, test, and install `deck` (`phosh` 0.59.0)

Uses [omnipha/deck#2](https://github.com/omnipha/deck/pull/2) (`libevince-dev`
fallback in `debian/control`, `dconf >= 0.40` in `meson.build`, schema key check
in `src/util.h`) and `-Dcompositor=/usr/local/bin/phoc` so `deck` binds to
the installed `keel` compositor rather than `trixie`'s `phoc 0.46.0-1`:

```sh
sudo apt-get build-dep -y -P nodoc,nocheck ~/src/deck
sudo apt-get install -y --no-install-recommends \
  at-spi2-core dbus-daemon fonts-lato gir1.2-umockdev-1.0 \
  gnome-settings-daemon-common gnome-shell-common gnome-themes-extra-data \
  librsvg2-common network-manager pipewire python3-dbusmock python3-pytest \
  umockdev wlr-randr xmlstarlet
meson setup -Dcompositor=/usr/local/bin/phoc _build
meson compile -C _build -j4
xvfb-run -a -s -noreset meson test --no-suite screenshots -C _build
sudo meson install -C _build
sudo ldconfig
```

Verified result:
- `1303/1303` targets compiled.
- Unit, integration, and tool tests verified (`test-shell` and integration suites passed against `/usr/local/bin/phoc` before plugin installation; running `meson test` after `meson install` requires hiding `/usr/local/lib/aarch64-linux-gnu/phosh/plugins` because `test-shell` does not export plugin symbols, and `monitor-manager` should be run serially to avoid parallel X11 socket contention).
- Installed `/usr/local/libexec/phosh` and `/usr/local/bin/phosh-session`.

### 2.3 Build, test, and install `rudder` (`phosh-osk-stevia` 0.59.0)

Uses [omnipha/rudder#2](https://github.com/omnipha/rudder/pull/2) (`dconf >= 0.40`
and `libsoup-3.0 >= 3.6`):

```sh
sudo apt-get build-dep -y -P nodoc ~/src/rudder
meson setup -Dgtk_doc=false _build
meson compile -C _build -j4
xvfb-run -a -s -noreset meson test -C _build
sudo meson install -C _build
sudo ldconfig
```

Verified result:
- `74/74` tests passed (`Ok: 74, Fail: 0, Skipped: 0`).
- Installed `/usr/local/bin/phosh-osk-stevia`.

## 3. Launch headless session in `debian-s10` and measured evidence

Enable lingering for `debian` (`uid=1000`) so `user@1000.service` provides
`XDG_RUNTIME_DIR=/run/user/1000` and the user D-Bus session, then start `keel`
(`WLR_BACKENDS=headless`, `WLR_RENDERER=pixman`), `deck` (`phosh -U`), and
`rudder` (`phosh-osk-stevia --allow-replacement`) as transient user units:

```sh
sudo loginctl enable-linger debian
sudo systemctl start user@1000.service

export XDG_RUNTIME_DIR=/run/user/1000
export DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus

gsettings set org.gnome.desktop.a11y.applications screen-keyboard-enabled true

systemd-run --user --unit=omnipha-keel \
  -E WLR_BACKENDS=headless \
  -E WLR_RENDERER=pixman \
  -E XDG_RUNTIME_DIR=/run/user/1000 \
  /usr/local/bin/phoc -S --no-xwayland -C /usr/local/share/phosh/phoc.ini

systemd-run --user --unit=omnipha-deck \
  -E WAYLAND_DISPLAY=wayland-0 \
  -E XDG_RUNTIME_DIR=/run/user/1000 \
  -E XDG_CURRENT_DESKTOP=Phosh:GNOME \
  /usr/local/libexec/phosh -U

systemd-run --user --unit=omnipha-rudder \
  -E WAYLAND_DISPLAY=wayland-0 \
  -E XDG_RUNTIME_DIR=/run/user/1000 \
  /usr/local/bin/phosh-osk-stevia --allow-replacement
```

### Measured proof (2026-12-08, `debian-s10`)

1. **Compositor (`keel` / `phoc`) up**:
   - Wayland socket `/run/user/1000/wayland-0` active; `mobi.phosh.Phoc.DebugControl` registered on user D-Bus.
   - `WAYLAND_DISPLAY=wayland-0 wlr-randr`:
     `HEADLESS-1 "Headless output 1"`, `Enabled: yes`, `720x1440 px (current)`, `Scale: 2.000000`.
   - `phoc` journal: `Running compositor on wayland display 'wayland-0'`, `Output 'HEADLESS-1' added`, `Enabling shell mode`.
2. **Shell (`deck` / `phosh`) up**:
   - Registered `org.gnome.Shell` (`ShellVersion = "44 (phosh 0.59.0)"`), `mobi.phosh.Shell.DebugControl`, `mobi.phosh.Shell.Portal`, `org.freedesktop.Notifications`, `org.gnome.Mutter.DisplayConfig`, `org.gnome.ScreenSaver`.
   - `phosh` journal: `Phosh ready after 0.96s`.
3. **On-screen keyboard (`rudder` / `phosh-osk-stevia`) shown**:
   - Registered `sm.puri.OSK0` on user D-Bus.
   - When a focused GTK3 Wayland text-entry client (`Omnipha Debian Session` / `Debian trixie arm64`) opened and `busctl --user call sm.puri.OSK0 /sm/puri/OSK0 sm.puri.OSK0 SetVisible b true` was invoked:
     - `phosh-osk-stevia` mapped layer surface `osk` (`360x200` logical, `720x400` at scale 2) and `busctl --user get-property sm.puri.OSK0 /sm/puri/OSK0 sm.puri.OSK0 Visible` returned `b true`.
4. **Headless output screenshot**:
   - Captured via `WAYLAND_DISPLAY=wayland-0 grim`: [headless-session.png](headless-session.png) (`720 x 1440, 8-bit/color RGB`, showing `deck` top bar and home indicator, the focused Wayland GTK3 text-entry window, and `rudder` QWERTY on-screen keyboard).
5. **Stability / journal check**:
   - Observed continuous uptime from `2026-12-08 20:03:11 UTC` through `20:06:04 UTC` with `NRestarts=0` on all three units (`omnipha-keel.service` PID `29647` RSS `36776 KiB`, `omnipha-deck.service` PID `29650` RSS `85668 KiB`, `omnipha-rudder.service` PID `29661` RSS `65540 KiB`).
   - `journalctl --user --no-pager --since "2026-12-08 20:03:11" -p err` and `journalctl --no-pager --since "2026-12-08 20:03:11" -p err`: `-- No entries --`; zero core dumps in `/var/lib/systemd/coredump/`.
   - Host `/etc/os-release` remained `Nura edge`; host display and Phosh/Phoc session untouched.

![Headless Wayland session screenshot showing deck, a focused GTK3 entry, and rudder OSK on keel](headless-session.png)

## 4. Still missing for a real display session after a Debian boot

Per issue scope, none of the following were performed or enabled here:

1. **GPU / DRM access (`panfrost`)**: Passing or running against `/dev/dri/card*` and `/dev/dri/renderD*` with Mesa Panfrost (`EGL`/`GLES2`/dmabuf) instead of `WLR_BACKENDS=headless` and `WLR_RENDERER=pixman`.
2. **Touch input**: Kernel/libinput event devices (`/dev/input/event*`), udev device tagging, and touchscreen-to-`DSI-1` output mapping.
3. **Seat and session handling**: `seatd` or `systemd-logind` VT/DRM master ownership, PAM session setup, and display-manager / systemd graphical target integration (`phosh.service` / `gnome-session@phosh`) for `uid 1000`.
4. **Debian bare-metal boot path**: Staging `/lib/modules/7.2.0-rc2-gc08cce262d6c`, `/etc/fstab`, SSH/network configuration, a separate Debian root or subdirectory-capable initramfs, and a non-default `/boot/loader/entries/debian-s10.conf` entry (see [README.md §6](README.md#6-deferred-bare-metal-boot-step-not-executed)).
