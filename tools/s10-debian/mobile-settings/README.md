# Phosh Mobile Settings (`phosh-mobile-settings` 0.55.0) for Galaxy S10+ (`samsung,beyond2lte`)

Debian `trixie`'s packaged `phosh-mobile-settings` (`0.46.0-1`) depends on distro `phoc`, `phosh`, and `xdg-desktop-portal-phosh`, which would overwrite or conflict with the `/usr/local` `keel` / `deck` / `rudder` (`0.59.0`) stack.

## Evaluation (`0.55.0` vs `0.56.0`–`0.59.0` & `xdg-desktop-portal-phosh`)

- **`phosh-mobile-settings` `v0.56.0`–`v0.59.0`**: bumped `gtk4` to `>= 4.22.0` and `libadwaita-1` to `>= 1.9` (`AdwShortcutsDialog`, `AdwSpinnerPaintable`), whereas Debian `trixie` ships `gtk4 4.18.6` and `libadwaita-1 1.7.6`.
- **`xdg-desktop-portal-phosh` `v0.55.0`–`v0.59.0`**: requires `gdk-pixbuf-2.0 >= 2.44` (Debian `trixie` ships `2.42.12`) and Rust `pfs`, while `xdg-desktop-portal-gtk` (`1.15.3-1`), `xdg-desktop-portal-wlr` (`0.7.1-2`), `gnome-keyring.portal`, and `deck`'s `phosh-shell.portal` already cover all active portal interfaces (`Settings`, `Location`, `FileChooser`, `AppChooser`, `Notification`, `ScreenCast`, `Screenshot`, `OpenURI`, `Secret`, `Access`; only the optional lockscreen wallpaper picker button uses `Wallpaper`).
- **`phosh-mobile-settings` `v0.55.0`** (GPL-3.0-or-later, upstream tag `v0.55.0`, commit `4de29669a8f6bed1e800dbd063cd7d4b1abe1695`): builds natively against Debian `trixie`'s `glib 2.84.4`, `gtk4 4.18.6`, and `libadwaita-1 1.7.6` (with the `libcellbroadcast` `v0.0.2` Meson wrap `daemon=false` for the Alerts panel schema/types) and already supports `rudder`'s `mobi.phosh.osk*` schemas and `keel`'s `sm.puri.phoc*` / `zphoc_layer_shell_effects_v1` interfaces.

## Local Adaptation ([phosh-mobile-settings-beyond2lte.patch](phosh-mobile-settings-beyond2lte.patch))

1. `meson.build`: link against `deck-plugins` and `deck-settings` (`0.59.0`), point plugin icon dir to `/usr/local/share/deck/plugins/icons`, and point OSK layout/completer paths to `/usr/local/share/rudder/{layouts.json,completers}`.
2. `src/ms-osk-panel.c`: recognize `/rudder` and `/rudder (deleted)` alongside `/phosh-osk-stevia` when inspecting the active `sm.puri.OSK0` PID, and use `mobi.phosh.shell` (`osk-unfold-delay`).
3. `src/ms-debug-info.c`, `ms-plugin-list-box.c`, `ms-sensor-panel.c`, `ms-topbar-panel.c`, `ms-features-panel.c`, `ms-feedback-panel.c`, `ms-overview-panel.c`, `ms-lockscreen-panel.c`, `tests/test-tweaks-backend-gsettings.c`: migrate `sm.puri.phosh*` schemas/enums to `mobi.phosh.shell*` (`deck 0.59.0`) and invoke `deck-session --version`.
4. `src/ms-lang-panel.c`: check async `G_IO_ERROR_CANCELLED` / failure before `MS_LANG_PANEL(data)` type-check casts in `on_set_locale_ready()`, `on_localed_proxy_ready()`, and `on_acquire_set_locale_perm_ready()`, fixing the `--list` teardown `SIGSEGV` when `MsWindow` is destroyed before `localed` replies.
5. `src/ui/ms-window.ui`: bind the content `AdwNavigationPage:title` via `stack_child_to_tile` so `libadwaita` does not emit missing-title warnings on launch.
6. `src/ms-alerts-panel.c`: check `g_dbus_proxy_get_name_owner()` before reading initial `CbsSupported` and treat `G_DBUS_ERROR_SERVICE_UNKNOWN` / `G_DBUS_ERROR_NAME_HAS_NO_OWNER` from `lcb_cbd_get_messages_finish()` as `g_debug` when `org.freedesktop.cbd` (`daemon=false`, and MM `1.24.*` blacklisted upstream) is not running.

## Build & Install

```sh
sudo apt-get install -y --no-install-recommends \
  libportal-dev libportal-gtk4-dev libaccountsservice-dev \
  libgsound-dev libgnome-desktop-4-dev libsensors-dev
PKG_CONFIG_PATH=/usr/local/lib/aarch64-linux-gnu/pkgconfig \
  meson setup _build --prefix=/usr/local --libdir=lib/aarch64-linux-gnu -Dman=false
ninja -C _build
xvfb-run -a meson test -C _build
sudo meson install -C _build
sudo ldconfig
sudo glib-compile-schemas /usr/local/share/glib-2.0/schemas/
```
