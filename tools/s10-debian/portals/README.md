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
