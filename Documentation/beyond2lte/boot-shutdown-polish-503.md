# `beyond2lte`: Boot & Shutdown Warning Polish (`gnome-keyring`, `geoclue`/`bluetooth`, `gnome-software`, Issue #503)

Elimination of the remaining boot and shutdown user-session/D-Bus warnings on
Galaxy S10+ (`beyond2lte`, unit `mb007`): duplicate `gnome-keyring-daemon`
D-Bus activation (`discover_other_daemon: 1` / `The Secret Service was already
initialized`), `geoclue.service` / `dbus-org.bluez.service` `Refusing activation,
D-Bus is shutting down` errors during session teardown, and `gnome-software`
background autostart warnings on Debian `trixie`.

For
[omnipha/linux-samsung-s10-exynos9820#503](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/503).

Every statement below is either **measured** (directly observed on `mb007`) or
**in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured`)

Baseline boots prior to `#503` (`315308d8`, `f0262477`, `0a4bc3af`, and
`af0baedc`, kernels `7.3.8-gbb4498a8b1bd` and `7.3.8-g5b658a70cfdc`) logged:

1. **`gnome-keyring-daemon` D-Bus activation race (`user@10000` / `debian@1000`).**
   Debian's `/usr/share/dbus-1/services/org.freedesktop.secrets.service` and
   `org.gnome.keyring.service` omit `SystemdService=gnome-keyring-daemon.service`.
   When D-Bus activates `org.freedesktop.secrets` while `gnome-keyring-daemon.service`
   is managed by `systemd --user`, `dbus-daemon` spawns a second process that logs
   `discover_other_daemon: 1` and `The Secret Service was already initialized`
   (observed on `0a4bc3af` at `19:37:30Z` & `19:41:34Z`, `f0262477` at
   `17:47:10Z` & `19:10:45Z`, and `af0baedc` at `20:04:55Z`).
2. **`geoclue.service` and `dbus-org.bluez.service` shutdown D-Bus refusals.**
   During shutdown, system services `geoclue.service` and `bluetooth.service`
   exited while `user@1000.service` clients (`gsd-color` requesting
   `org.freedesktop.GeoClue2`, `wireplumber` requesting `org.bluez`) were still
   stopping, triggering `Refusing activation, D-Bus is shutting down` (observed
   on `315308d8` at `17:03:50Z`, `f0262477` at `19:10:45Z`, and `0a4bc3af` at
   `19:41:34Z`).
3. **`gnome-software` background autostart.**
   `org.gnome.Software.desktop` autostarted in the `debian` session, consumed
   `~7.5 s` CPU / `172.8 MB` peak RSS, emitted `3` boot warnings (`Failed to
   reload changed app filter: App filtering is globally disabled`, `Only 0 apps
   for recent list, hiding`, `Only 0 apps for curated list, hiding`), and logged
   `lost session service` on shutdown (`315308d8`, `f0262477`, `0a4bc3af`).

---

## 2. Implementation (`in-tree`)

Five configuration updates across
[`tools/s10-debian/systemd/`](../../tools/s10-debian/systemd/) and
[`tools/s10-debian/kiosk-session/`](../../tools/s10-debian/kiosk-session/):

| Repo file | Installed to |
|---|---|
| `tools/s10-debian/systemd/org.freedesktop.secrets.service` | `/usr/local/share/dbus-1/services/org.freedesktop.secrets.service` |
| `tools/s10-debian/systemd/org.gnome.keyring.service` | `/usr/local/share/dbus-1/services/org.gnome.keyring.service` |
| `tools/s10-debian/systemd/10-beyond2lte-geoclue-shutdown.conf` | `/etc/systemd/system/geoclue.service.d/10-beyond2lte-shutdown.conf` |
| `tools/s10-debian/systemd/10-beyond2lte-bluetooth-shutdown.conf` | `/etc/systemd/system/bluetooth.service.d/10-beyond2lte-shutdown.conf` |
| `tools/s10-debian/kiosk-session/omnipha-ui-session` | `/usr/local/libexec/omnipha-ui-session` |

1. **`org.freedesktop.secrets.service` & `org.gnome.keyring.service`** add
   `SystemdService=gnome-keyring-daemon.service` in `/usr/local/share/dbus-1/services/`
   (which takes precedence over `/usr/share/dbus-1/services/`) so D-Bus
   activation routes through the single systemd user unit instead of spawning a
   racing daemon.
2. **`10-beyond2lte-geoclue-shutdown.conf` & `10-beyond2lte-bluetooth-shutdown.conf`**
   add `Before=user@1000.service` to `geoclue.service` and `bluetooth.service`,
   so systemd stops `user@1000.service` (`wireplumber`, `gsd-color`, `deck`)
   before tearing down `geoclue` and `bluetoothd`. Because `geoclue` is static
   D-Bus-activated on demand, `Before=user@1000.service` adds no boot delay.
3. **`omnipha-ui-session`** adds `mask_xdg_autostart org.gnome.Software.desktop`
   via `~/.config/autostart/org.gnome.Software.desktop` (`Hidden=true`),
   leaving `/usr/share/applications/org.gnome.Software.desktop` and manual/D-Bus
   launch intact.

All five installed files on `mb007` are byte-identical to the repository copies
(`diff -u` empty for all five).

---

## 3. Unit Tests (`in-tree`)

[`tools/s10-debian/systemd/test-systemd-configs.py`](../../tools/s10-debian/systemd/test-systemd-configs.py)
adds three unit tests covering all `#503` changes:

- `test_keyring_dbus_services_bind_systemd_unit`
- `test_geoclue_and_bluetooth_shutdown_order_dropins`
- `test_kiosk_session_masks_gnome_software_autostart`

```
make -C tools/s10-debian/systemd test
Ran 8 tests in 0.015s
OK
```

---

## 4. Verification (`measured` on `mb007`)

### 4.1 Whole-boot cold->shutdown cycle (`6dbbd529-5a1c-44a1-92e0-809a66e06eb5`)

Boot `b-1` (`6dbbd529-5a1c-44a1-92e0-809a66e06eb5`, `7.3.8-g5b658a70cfdc`,
`debian-s10.conf`, `2026-12-16 20:19:17Z` -> `20:29:58Z`) was the first full
cold-boot -> shutdown lifecycle with all five `#503` files installed before boot.
Whole-boot `sudo journalctl -b -1 --no-pager` counts:

```
discover_other_daemon                         -> 0
The Secret Service was already initialized    -> 0
dbus-org.bluez.service.*Refusing activation   -> 0
geoclue.service.*Refusing activation          -> 0
Refusing activation, D-Bus is shutting down   -> 0
gnome-software                                -> 0
pw.core:.*leaked proxy                        -> 0
ssh-agent.service: Failed with result 'exit-code' -> 0
feedbackd.*Tried to end non-existing event    -> 0
```

### 4.2 Fresh cold boot verification (`36d0b6c4-5e37-442f-9b8d-d96d8d2e5bf6`)

Boot `b-0` (`36d0b6c4-5e37-442f-9b8d-d96d8d2e5bf6`, `7.3.8-g5b658a70cfdc`,
`debian-s10.conf`, `2026-12-16 20:30:28Z`):

- `systemd-analyze`: `32.260s` (`16.573s` firmware + `5.266s` loader + `5.003s`
  kernel + `5.416s` userspace; `graphical.target reached after 4.774s in userspace`).
- `/proc/sys/kernel/tainted`: `0`; `/sys/fs/pstore/`: empty.
- `dmesg -l err,crit,alert,emerg` & `journalctl -b -p err..emerg`: empty.
- `sudo journalctl -b -p warning --no-pager`: **only** the `3` expected
  `sim-missing` lines (`ModemManager` x2, `gnome-calls` x1); `0` kernel warnings,
  `0` `gnome-software` warnings, `0` `gnome-keyring-daemon` warnings.
- Live D-Bus secret probe on `user@10000` (`gdbus call --session --dest
  org.freedesktop.secrets --object-path /org/freedesktop/secrets --method
  org.freedesktop.DBus.Peer.Ping`): succeeded (`()`) with single
  `gnome-keyring-daemon` PIDs (`6620` on `debian@1000`, `8848` on `user@10000`)
  and `0` warnings added to `journalctl -b -p warning`.
- `systemctl is-system-running`: `running`; `0` failed units (`system`,
  `debian@1000`, `user@10000`); `pgrep -af gnome-software` empty.
- Parity:
  - `debian-s10-boot-health-gate`: `healthy`
  - `s10-bt-health --json`: `healthy`
  - `mmcli -L`: `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`
  - `WAYLAND_DISPLAY=wayland-0 debian-s10-gpu-probe`: `PASS` (`12.999 ms`, `Mali-G76 (Panfrost)`)
  - `EGL_PLATFORM=gbm debian-s10-gpu-probe`: `PASS` (`9.523 ms`, `Mali-G76 (Panfrost)`)
  - `15` IIO devices (`6` SSP sensors), `/run/gps-share.sock`, and `Geoclue.Simple.new("sm.puri.Phosh", EXACT)` (`/org/freedesktop/GeoClue2/Client/2`, `active: True`)
  - `make -C tools/s10-gnss check`: `33/33` (`13 + 14 + 6`) `OK`
  - `@DEFAULT_AUDIO_SINK@`: `Volume: 0.59 [MUTED]`

### 4.3 Loader invariants (`measured`)

```
/boot/loader/entries/            -> exactly 3 entries
  debian-s10.conf                 e2e4a3830092f7d345b5c15bfa380b5f
  pmos-s10-prod-c08cce262.conf    2a916458013012642660872258d48794
  safemode.conf                   51fb0408a791aa6c96e8a050e6105fbd  (unchanged)
/boot/loader/loader.conf          d99dcde9b70c26e0a7ae28525cf562d7
/boot/ubootefi.var                c9e9d904eae5f593dbe5621390ccee12
LoaderEntryDefault                debian-s10.conf
LoaderEntrySelected               debian-s10.conf
LoaderEntryOneShot                absent
```

---

## 5. Not measured / out of scope

- **No audio output, outdoor GNSS fix, or multi-hour soak was tested.**
  `@DEFAULT_AUDIO_SINK@` stays at `Volume: 0.59 [MUTED]`.
- `1` `geoclue` `Avahi client failure: Daemon connection failed` line per
  shutdown (`af0baedc` `20:18:40Z`, `6dbbd529` `20:29:29Z`) remained because
  `avahi-daemon.service` stopped before `geoclue.service`; that is a separate
  mechanism from `#503`'s D-Bus `Refusing activation` error and is tracked in
  [omnipha/linux-samsung-s10-exynos9820#505](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/505).
- Interactive manual launch of `gnome-software` from the app grid was not
  re-tested in this session; only the removal of its background XDG autostart
  launcher (`~/.config/autostart/org.gnome.Software.desktop` `Hidden=true`) and
  the preservation of `/usr/share/applications/org.gnome.Software.desktop` were
  verified.

---

## 6. Links

- Issue: [omnipha/linux-samsung-s10-exynos9820#503](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/503)
- Related: [user-session-shutdown-498.md](user-session-shutdown-498.md),
  [sensorhub-shutdown-496.md](sensorhub-shutdown-496.md),
  [warning-sweep-492.md](warning-sweep-492.md)
- Files: [`tools/s10-debian/systemd/`](../../tools/s10-debian/systemd/),
  [`tools/s10-debian/kiosk-session/omnipha-ui-session`](../../tools/s10-debian/kiosk-session/omnipha-ui-session)
- Tests: [`tools/s10-debian/systemd/test-systemd-configs.py`](../../tools/s10-debian/systemd/test-systemd-configs.py)
