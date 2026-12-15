# AppArmor Userspace & Device Policy on `beyond2lte` (Issue #472)

Userspace AppArmor tooling (`4.1.0-1`), enforced device-service profiles, and
explicit confinement boundaries on Debian `trixie` (`keel` + `deck` + `rudder`)
for [omnipha/linux-samsung-s10-exynos9820#472](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/472)
(`beyond2lte`, unit `mb007`, kernel `7.3.8-g91626bb030c0`).

Every statement below is either **measured** (directly observed on `mb007`) or
**in-tree** (verified in repository files).

---

## 1. Kernel & Userspace Alignment (`measured`)

Kernel AppArmor LSM support was enabled in
[#468](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/468)
(`CONFIG_SECURITY_APPARMOR=y`, `CONFIG_DEFAULT_SECURITY_APPARMOR=y`), and the
matching Debian `trixie` (`arm64`) userspace packages are installed and enabled
on `mb007`:

- Packages (`dpkg -l`): `apparmor` `4.1.0-1`, `apparmor-utils` `4.1.0-1`,
  `python3-apparmor` `4.1.0-1`, `python3-libapparmor` `4.1.0-1`.
- Parser & kernel feature match: `/usr/sbin/apparmor_parser --version` reports
  `AppArmor parser version 4.1.0`; `aa-features-abi -x` matches all 16 kernel
  feature directories under `/sys/kernel/security/apparmor/features/`
  (`capability`, `caps`, `dbus`, `domain` `version 1.2`, `file`, `io_uring`,
  `mount`, `namespaces`, `network_v8`, `network_v9`, `policy`, `ptrace`,
  `query`, `rlimit`, `signal`).
- LSM state: `/sys/kernel/security/lsm` = `capability,landlock,yama,apparmor,bpf`;
  `/sys/module/apparmor/parameters/enabled` = `Y`.
- Boot integration: `apparmor.service` (`ExecStart=/lib/apparmor/apparmor.systemd
  reload`) is enabled and reaches `active (exited)` automatically on default
  boot (`debian-s10.conf`), with D-Bus AppArmor mediation active on both the
  system bus and `uid 1000` / `uid 10000` session buses.

---

## 2. Policy Decisions (`in-tree` + `measured`)

Policy artifacts live in [`tools/s10-debian/apparmor/`](../../tools/s10-debian/apparmor/README.md).

### 2.1 Enforced Profiles

| Profile / Override | Target / Attachment | Scope & Rationale |
|---|---|---|
| [`profiles/usr.sbin.avahi-daemon`](../../tools/s10-debian/apparmor/profiles/usr.sbin.avahi-daemon) | `/usr/sbin/avahi-daemon` | Confines mDNS/DNS-SD (`org.freedesktop.Avahi`, UDP mDNS sockets, `/etc/avahi/`, `@{run}/avahi-daemon/`, `chroot` helper signals) |
| [`profiles/usr.libexec.bluetooth.bluetoothd`](../../tools/s10-debian/apparmor/profiles/usr.libexec.bluetooth.bluetoothd) | `/usr/libexec/bluetooth/bluetoothd` | Confines BlueZ (`org.bluez`, Bluetooth/netlink/alg sockets, `/etc/bluetooth/`, `/var/lib/bluetooth/`, `/dev/rfkill`, `/dev/uinput`, `/dev/uhid`) |
| [`profiles/usr.libexec.iio-sensor-proxy`](../../tools/s10-debian/apparmor/profiles/usr.libexec.iio-sensor-proxy) | `/usr/libexec/iio-sensor-proxy` | Confines SSP IIO sensor bridge (`net.hadess.SensorProxy`, `/dev/iio:device*`, `/sys/devices/**/iio:device*/**`, `udev` data) |
| [`profiles/usr.libexec.feedbackd`](../../tools/s10-debian/apparmor/profiles/usr.libexec.feedbackd) | `/usr/libexec/feedbackd` | Confines haptic feedback daemon (`org.sigxcpu.Feedback`, `/dev/input/event*`, `/sys/class/leds/**`, `dconf`, `feedbackd` themes) |
| [`profiles/usr.local.bin.rudder`](../../tools/s10-debian/apparmor/profiles/usr.local.bin.rudder) | `/usr/local/bin/rudder` | Confines Wayland OSK (`sm.puri.OSK0`, Wayland/DRI/Mesa/fontconfig/dconf, `hunspell`/`presage`, `gst-plugin-scanner` `mrix`); silently denies `/sys/bus/media/{,**}` and `/sys/class/video4linux/{,**}` probes from GStreamer `gst_init()` since an OSK has no camera role |
| [`profiles/s10-gnss-geoclue`](../../tools/s10-debian/apparmor/profiles/s10-gnss-geoclue) + [`systemd/10-apparmor-s10-gnss-geoclue.conf`](../../tools/s10-debian/apparmor/systemd/10-apparmor-s10-gnss-geoclue.conf) | `/usr/local/sbin/s10-gnss-geoclue` | Confines the on-demand NMEA socket bridge (`@{run}/gps-share.sock`, `@{run}/s10-sensorhub/nv/.gps.interface.pipe.*`); attached via `AppArmorProfile=-s10-gnss-geoclue` because its `#!/usr/bin/env python3` shebang cannot attach reliably by executable path alone |
| [`local/usr.libexec.geoclue`](../../tools/s10-debian/apparmor/local/usr.libexec.geoclue) | `/usr/libexec/geoclue` (Debian packaged) | Extends Debian's enforced `geoclue` profile with `@{run}/gps-share.sock` stream socket connect/read/write access to talk to `s10-gnss-geoclue` |

Debian's pre-packaged profiles for `/usr/bin/evince*`, `/usr/bin/man`,
`man_filter`, `man_groff`, `lsb_release`, and `nvidia_modprobe*` are also
loaded in `enforce` mode by `apparmor.service`.

### 2.2 Intentionally Unconfined Components

| Component | Reason kept `unconfined` |
|---|---|
| `greetd` (`/usr/sbin/greetd`) | Login/session manager that spawns PAM sessions, opens VT/logind seat resources, and transitions to arbitrary user session binaries (`keel` / `gnome-session`); confining it duplicates PAM/logind privilege boundaries and risks locking out login |
| `keel` (`/usr/local/bin/keel`) | Wayland compositor (`wlroots`) managing DRM/KMS master, `libinput` evdev devices, XWayland/client spawning, and `gnome-session` child processes (`deck`, `rudder`, apps); confining the compositor root blocks general app/portal launching without a full desktop-session policy |
| `deck` (`/usr/local/libexec/deck`) | Mobile shell launcher (`Phosh` fork) responsible for spawning arbitrary user apps, portal/systemd user scopes, `gnome-control-center`, and quick-setting helpers (`systemd`, NetworkManager, BlueZ, ModemManager, GeoClue, UPower) |
| `chromium` (`/usr/lib/chromium/chromium`) | Uses Debian's packaged `/etc/apparmor.d/chromium` (`flags=(unconfined) { userns, }`) so Chromium keeps its own multi-process user-namespace/seccomp sandbox without breaking `userns_create` under `apparmor.service` |
| `ModemManager` (`/usr/sbin/ModemManager`) | Manages `/dev/ttyCP*`, `/dev/umts_*`, udev device enumeration, and dynamic modem plugin loading; left unconfined while cellular data/SIM testing (`#419`, `#429`) is still pending |
| `s10modemd` (`/usr/bin/python3 -I /usr/local/lib/s10-modem/s10modemd.py`) | Bridges Shannon CP IPC/RFS/AT over `/dev/umts_*`, `/dev/ttyCP*`, `/var/lib/s10-modem/rfs-root`, and `/sys/` CP power controls; launched via `/usr/bin/python3` and left unconfined while CP SIM/call paths (`#419`, `#429`) are pending |
| `s10-sensorhub` (`/usr/local/sbin/s10-sensorhub`) & `s10-gnss-gpsd` (`/usr/local/sbin/s10-gnss-gpsd`) | Execute proprietary Android `linker64` + `/opt/android-root/vendor/{lhd,gpsd}` binaries with `LD_PRELOAD` `lhd-libpropshim.so` inside the bind-mounted Android vendor runtime, accessing `/dev/ttyBCM`, `/sys/bbd/`, `/dev/bbd_*`, and IPC pipes; kept unconfined because the vendor binaries are device-only and out of scope for static path-based confinement |

---

## 3. Post-Reboot Verification on `mb007` (`measured`)

Measured after rebooting into the default `debian-s10.conf` entry on
`7.3.8-g91626bb030c0` (`boot_id=5d46c465-166d-4082-9f7a-61955d8153e1`):

- **Boot & service state**:
  - `systemctl is-system-running` = `running`; `0` failed units (`system` and
    `user@10000`; `user@1000` checked via `sudo -u debian` `0` failed units).
  - `systemctl status apparmor.service` = `active (exited)`
    (`ExecStart=/lib/apparmor/apparmor.systemd reload`, `status=0/SUCCESS`).
  - `sudo journalctl -b -p err..emerg` = `-- No entries --`.
  - `sudo /usr/local/sbin/debian-s10-boot-health-gate --dry-run --no-reboot` =
    `effective_default=debian-s10.conf last_result=healthy consecutive_unhealthy=0/5`.
- **Loaded profiles (`sudo aa-status`)**:
  - `118` profiles loaded (`19` in `enforce` mode, `23` in `complain` mode, `76`
    in `unconfined` mode, `0` stale `null-*` profiles).
  - `8` running processes with defined profiles, `8/8` in `enforce` mode
    (`0` in `complain`/`prompt`/`kill`/`mixed`, `0` unconfined with a defined
    profile): `avahi-daemon` (2 PIDs), `bluetoothd`, `iio-sensor-proxy`,
    `feedbackd`, `rudder`, `s10-gnss-geoclue`, and `/usr/libexec/geoclue`.
- **Subsystems under enforcement**:
  - `keel` (`-v -S -C /etc/deck/keel.ini`), `deck --unlocked`, `rudder`,
    `greetd`, `s10-sensorhub`, `s10-gnss-gpsd`, `s10-gnss-geoclue`, `geoclue`,
    `s10modemd`, `ModemManager`, `avahi-daemon`, `bluetoothd`,
    `iio-sensor-proxy`, and `feedbackd` all `active (running)`.
  - `sudo /usr/local/sbin/s10-bt-health --json` -> `status: "healthy"`,
    `powered: true`, `pairable: true`, `matches_target: "yes"`, `exit_code: 0`.
  - `getent hosts mb007-s10.local` resolved `mb007-s10.local` cleanly.
  - `gdbus call ... net.hadess.SensorProxy ... GetAll` returned live
    accelerometer (`'tilted-up'`), ambient light (`HasAmbientLight: true`), and
    proximity (`HasProximity: true`, `ProximityNear: false`) properties.
  - `mmcli -L` listed `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`.
  - `sm.puri.OSK0.SetVisible` `true` / `false` returned `()`.
  - `org.freedesktop.GeoClue2.Client` (`RequestedAccuracyLevel=8`) `Start()` ->
    `Stop()` triggered `s10-gnss-geoclue` (`Client connected (active=1)` ->
    `GNSS session started for GeoClue clients` -> `Client disconnected (active=0)`).
  - `@DEFAULT_AUDIO_SINK@` remained `Volume: 0.59 [MUTED]` (`0` audio output).
- **Post-reboot `rudder` `gst-plugin-scan` fix (`measured`)**:
  - Initial post-reboot `dmesg` showed `2` `apparmor="DENIED"` audit entries at
    `t=14.47 s` and `t=14.53 s` from `comm="gst-plugin-scan"` inside `profile="rudder"`
    reading `/sys/bus/media/devices/` and `/sys/class/video4linux/` while
    updating GStreamer's plugin registry during `rudder` startup.
  - Updated [`profiles/usr.local.bin.rudder`](../../tools/s10-debian/apparmor/profiles/usr.local.bin.rudder)
    with `deny /sys/bus/media/{,**} r,` and `deny /sys/class/video4linux/{,**} r,`,
    verified `make -C tools/s10-debian/apparmor test` (`4/4 OK` -> updated offline
    suite `5/5 OK`), `sudo apparmor_parser -Q -p` on all `6` profiles,
    `sudo make -C tools/s10-debian/apparmor install`, and
    `sudo systemctl reload apparmor.service`.
  - Verified live under the reloaded `rudder` profile: `aa-exec -p rudder -- ls
    /sys/bus/media/devices/` and `ls /sys/class/video4linux/` returned
    `Permission denied` silently, `aa-exec -p rudder -- gst-inspect-1.0` on
    `video4linux2`/`libcamera` and restarting `rudder.service` + toggling
    `sm.puri.OSK0.SetVisible` produced `0` new `DENIED` entries in `dmesg`.
- **Fresh-boot `0`-denial proof (`measured`, `boot_id=e5ea4ae1-5565-4612-9ee5-a7efd47cdb37`, `2026-12-15 21:49:34 UTC`)**:
  - After a full default reboot (`debian-s10.conf`, `7.3.8-g91626bb030c0`),
    `sudo dmesg | grep -E 'DENIED|ALLOWED'` returned empty (`0` denials),
    `apparmor.service` reached `active (exited)`, `sudo aa-status` reported
    `118` profiles loaded (`19` enforce, `23` complain, `76` unconfined) with
    `8/8` matching running processes in `enforce` mode, `systemctl
    is-system-running` = `running` (`0` failed units), `journalctl -b -p
    err..emerg` and `dmesg -l err,crit,alert,emerg` and `/sys/fs/pstore/` empty,
    `s10-bt-health --json` `healthy` (`exit_code=0`), `debian-s10-boot-health-gate`
    `healthy` (`0/5`), and `@DEFAULT_AUDIO_SINK@` `Volume: 0.59 [MUTED]`.
- **Protected boot state**:
  - `LoaderEntryDefault=debian-s10.conf`, `LoaderEntrySelected=debian-s10.conf`,
    `LoaderEntryOneShot` absent; `safemode.conf` (`51fb0408a791aa6c96e8a050e6105fbd`),
    `/boot/loader/loader.conf` (`d99dcde9b70c26e0a7ae28525cf562d7`), and
    `/boot/ubootefi.var` (`c9e9d904eae5f593dbe5621390ccee12`) untouched.

### Not Measured in This Session

- Interactive Wayland GUI launch of `chromium` / `omnipha-browser` (a temporary
  `chromium --headless --user-data-dir=... --dump-dom about:blank` probe
  returned `<html><head></head><body></body></html>`; interactive browser
  soak was already completed separately).
- Audio playback feedback (`fbcli` audio output disabled per policy) and
  physical SIM / outdoor GNSS fixes under the enforced profiles.

---

## 4. Install & Rollback (`in-tree`)

```sh
sudo apt-get update
sudo DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
  apparmor apparmor-utils
make -C tools/s10-debian/apparmor test
sudo make -C tools/s10-debian/apparmor install
sudo systemctl daemon-reload
sudo systemctl enable --now apparmor.service
sudo systemctl reload apparmor.service
```

To relax or roll back a single profile without disabling AppArmor globally:

```sh
sudo aa-complain /etc/apparmor.d/usr.local.bin.rudder   # switch one profile to complain mode
sudo aa-disable /etc/apparmor.d/s10-gnss-geoclue       # disable one profile
```
