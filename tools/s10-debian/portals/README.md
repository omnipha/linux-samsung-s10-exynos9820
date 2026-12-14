# `xdg-desktop-portal-wlr` ScreenCast Chooser (`beyond2lte`)

`xdg-desktop-portal-wlr` defaults to `chooser_type=default` when no config file is
present, which launches `slurp -f %o -or` when `slurp` is installed. On a touch
phone (`DSI-1`), `slurp` puts up a silent fullscreen overlay with no prompt,
display label, or Cancel control.

## Files
- `xdg-desktop-portal-wlr.conf` -> `/etc/xdg/xdg-desktop-portal-wlr/config`
  Configures `chooser_type=dmenu`, `chooser_cmd=/usr/local/libexec/beyond2lte-screencast-chooser`,
  and `max_fps=30`.
- `beyond2lte-screencast-chooser` -> `/usr/local/libexec/beyond2lte-screencast-chooser`
  Libadwaita/GTK4 display confirmation & selection dialog (`Share` / `Cancel` / `Esc`)
  reading newline-separated output names from `stdin` and printing the chosen
  output name to `stdout` (or empty `stdout` when declined).
- `test-beyond2lte-screencast-chooser`
  Unit and headless GTK4/Libadwaita window action tests (`xvfb-run -a`).

## Install & Test
```sh
sudo install -D -m 0755 beyond2lte-screencast-chooser /usr/local/libexec/beyond2lte-screencast-chooser
sudo install -D -m 0644 xdg-desktop-portal-wlr.conf /etc/xdg/xdg-desktop-portal-wlr/config
xvfb-run -a python3 test-beyond2lte-screencast-chooser -v
```

---

# `xdg-desktop-portal` 1.20.3 `pidfd` PID-Namespace Patch (`Linux 7.3.8`)

Debian `trixie` packages `xdg-desktop-portal` `1.20.3+ds-1`. In `1.20.3`,
`xdp_app_info_get_pidns()` passes an actual `pidfd` to `xdp_pidfd_get_namespace()`,
which calls `fstatat(pidfd, "ns/pid", &st, 0)`. On Linux `7.3.8`, `pidfd`s live on
`pidfs` rather than `/proc/<pid>` directory fds, so `fstatat(pidfd, "ns/pid", ...)`
fails with `ENOTDIR` (breaking `org.freedesktop.portal.Realtime.MakeThreadRealtimeWithPID`
with `Could not fstatat ns/pid: Not a directory (4)`).

`xdg-desktop-portal-pidfd-pidns.patch` backports upstream `flatpak/xdg-desktop-portal`
(`LGPL-2.1-or-later`) commits `dd08d451e301` (`utils: Differentiate between pidfd and
/proc/$pid dirfds`) and `522236e41043` (`utils: Add new function to get the pidns from
an actual pidfd`) onto `1.20.3` (`23a76c392170dbbd26230f85ef56c3a57e52b857`), adding
`xdp_pidfd_get_pidns()` using `ioctl(pidfd, PIDFD_GET_PID_NAMESPACE, 0)` + `fstat()`
while keeping `xdp_pid_dirfd_get_pidns()` for `/proc/<pid>` dirfds.

## Build & Install (must configure with `/usr` system paths)
Configure with `--prefix=/usr --sysconfdir=/etc --libexecdir=/usr/libexec` so the
compiled-in `DATADIR`, `SYSCONFDIR`, and `LIBEXECDIR` paths still resolve Debian's
`/usr/share/xdg-desktop-portal/portals`, `/etc/xdg-desktop-portal`, and helper binaries,
then divert `/usr/libexec/xdg-desktop-portal` to `/usr/local/libexec/xdg-desktop-portal`:

```sh
git clone --branch 1.20.3 --depth 1 https://github.com/flatpak/xdg-desktop-portal.git
cd xdg-desktop-portal
git apply /path/to/xdg-desktop-portal-pidfd-pidns.patch
meson setup _build \
  --prefix=/usr \
  --sysconfdir=/etc \
  --libexecdir=/usr/libexec \
  -Dflatpak-interfaces=disabled \
  -Ddocumentation=disabled \
  -Dman-pages=disabled \
  -Dtests=disabled
ninja -C _build src/xdg-desktop-portal
sudo install -D -m 0755 _build/src/xdg-desktop-portal /usr/local/libexec/xdg-desktop-portal
sudo dpkg-divert --local --rename \
  --divert /usr/libexec/xdg-desktop-portal.distrib \
  --add /usr/libexec/xdg-desktop-portal
sudo ln -sf /usr/local/libexec/xdg-desktop-portal /usr/libexec/xdg-desktop-portal
systemctl --user restart xdg-desktop-portal.service
```
