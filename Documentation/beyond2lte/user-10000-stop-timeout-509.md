# `beyond2lte`: `user@10000.service` Stop Timeout & Clean `/home/user` Mountpoint (Issue #509)

Fix for the shutdown `SIGKILL` cascade on `user@10000.service`, the resulting
`EBUSY` unmount failure on `home-user.mount`, and the shadowed non-empty
rootfs `/home/user` mountpoint warning on Galaxy S10+ (`beyond2lte`, unit
`mb007`).

For
[omnipha/linux-samsung-s10-exynos9820#509](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/509).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured`)

On shutdown of boot `3cbe0574` (`2026-12-16 22:45:44Z -> 22:47:44Z`, and
previously on `2026-12-15 05:29:42Z` and `2026-12-16 08:12:43Z`),
`user@10000.service` timed out after `120 s` and failed to unmount `/home/user`:

```text
Dec 16 22:45:44 mb007-s10 systemd[1]: Stopping user@10000.service - User Manager for UID 10000...
Dec 16 22:45:44 mb007-s10 systemd[6213]: Stopping openclaw-gateway.service - OpenClaw Gateway...
Dec 16 22:47:44 mb007-s10 systemd[1]: user@10000.service: State 'stop-sigterm' timed out. Killing.
Dec 16 22:47:44 mb007-s10 systemd[1]: user@10000.service: Main process exited, code=killed, status=9/KILL
Dec 16 22:47:44 mb007-s10 systemd[1]: user@10000.service: Failed with result 'timeout'.
Dec 16 22:47:44 mb007-s10 systemd[1]: home-user.mount: Mount process exited, code=exited, status=32/n/a
Dec 16 22:47:44 mb007-s10 systemd[1]: Failed unmounting home-user.mount - /home/user.
```

Two issues caused the failure and recurring mount warning:

1. **Inverted stop budget (`user@10000.service` `120s` < `openclaw-gateway.service` `330s`).**
   `openclaw-gateway.service` (user unit under UID `10000`) configures
   `TimeoutStopSec=330` and `KillMode=mixed`, while `/usr/lib/systemd/system/user@.service`
   gave `user@10000.service` only the default `TimeoutStopSec=120s`
   (`KillMode=mixed`). Whenever `openclaw-gateway` cleanup did not finish
   within `120 s`, `systemd[1]` sent `SIGKILL` to `systemd --user` and active
   child processes mid-teardown and immediately attempted `umount /home/user`,
   failing with `EBUSY` (`status=32`).
2. **Shadowed provisioning files in the underlying rootfs `/home/user`.**
   The rootfs `/home/user` directory shadowed by `home-user.mount` contained
   leftover provisioning files, causing `home-user.mount: Directory /home/user
   to mount over is not empty, mounting anyway.` on every boot (`2393d59e`
   and prior boots).

---

## 2. Implementation (`in-tree` & Device State)

1. **[`tools/s10-debian/systemd/10-beyond2lte-home-mount.conf`](../../tools/s10-debian/systemd/10-beyond2lte-home-mount.conf)**
   (installed at `/etc/systemd/system/user@10000.service.d/10-beyond2lte-home-mount.conf`,
   byte-identical via `diff -u`):
   - Keeps `[Unit] RequiresMountsFor=/home/user`.
   - Adds `[Service] TimeoutStopSec=360s` (`6min`, strictly above
     `openclaw-gateway.service`'s `330s` stop budget so `systemd --user` waits
     for `openclaw-gateway` to drain or hit its own `330s` limit before
     unmounting `/home/user`).
2. **[`tools/s10-debian/systemd/test-systemd-configs.py`](../../tools/s10-debian/systemd/test-systemd-configs.py):**
   - Added `test_user_10000_home_mount_and_stop_timeout_dropin` verifying
     `RequiresMountsFor=/home/user` and `TimeoutStopSec >= 340s`.
3. **Device mountpoint cleanup (`mb007`):**
   - Archived the 5 shadowed rootfs `/home/user` provisioning files to
     `/var/backups/rootfs-home-user-20261216.tar.gz` (`3034` bytes, mode `0600`)
     and cleared the underlying rootfs `/home/user` mountpoint directory.

### Unit Tests (`measured`)

```text
make -C tools/s10-debian/systemd test
Ran 9 tests in 0.015s
OK
```

---

## 3. Verification (`measured` on `mb007`)

### 3.1 Clean Shutdown Cycle (`boot_id=2393d59eba994a25b64122b6b79fc3ff`, `b-1`)

With `10-beyond2lte-home-mount.conf` installed, `systemctl daemon-reload`
applied, and the shadowed mountpoint cleared, shutting down `2393d59e`
(`2026-12-16 23:17:37Z -> 23:17:39Z`):

```text
Dec 16 23:17:37 mb007-s10 systemd[1]: Stopping user@10000.service - User Manager for UID 10000...
Dec 16 23:17:37 mb007-s10 systemd[6224]: Stopping openclaw-gateway.service - OpenClaw Gateway...
Dec 16 23:17:39 mb007-s10 systemd[6224]: Stopped openclaw-gateway.service - OpenClaw Gateway.
Dec 16 23:17:39 mb007-s10 systemd[1]: user@10000.service: Deactivated successfully.
Dec 16 23:17:39 mb007-s10 systemd[1]: Stopped user@10000.service - User Manager for UID 10000.
Dec 16 23:17:39 mb007-s10 systemd[1]: Unmounting home-user.mount - /home/user...
Dec 16 23:17:39 mb007-s10 systemd[1]: home-user.mount: Deactivated successfully.
Dec 16 23:17:39 mb007-s10 systemd[1]: Unmounted home-user.mount - /home/user.
```

- `sudo journalctl -b -1 _PID=1 --no-pager`: `0` `State 'stop-sigterm' timed out`,
  `0` `Failed with result 'timeout'`, `0` `Failed unmounting home-user.mount`.

### 3.2 Fresh Cold Boot (`boot_id=0d69115bb3d545539a6520a58cc8de86`, `b-0`)

Measured on `7.3.8-g5b658a70cfdc` (`debian-s10.conf`):

- `sudo journalctl -b --no-pager | grep -c "Directory /home/user to mount over is not empty"` == `0`.
- `systemctl show user@10000.service -p TimeoutStopUSec -p RequiresMountsFor -p KillMode`:
  `TimeoutStopUSec=6min`, `KillMode=mixed`, `RequiresMountsFor=/home/user`.
- `systemctl --user is-active openclaw-gateway.service`: `active` (logs
  `shutdown budget at startup: drain=315000ms shutdown=325000ms reserve=10000ms
  exitMargin=5000ms; source=systemd user openclaw-gateway.service TimeoutStopUSec=330000ms`).
- `systemd-analyze`: `16.558s (firmware) + 5.266s (loader) + 5.046s (kernel) + 5.378s (userspace) = 32.248s` (`graphical.target reached after 4.765s in userspace`).
- System & hardware parity:
  - `uname -r`: `7.3.8-g5b658a70cfdc`, `/proc/sys/kernel/tainted`: `0`,
    `/sys/fs/pstore/`: empty.
  - `systemctl is-system-running`: `running`; `0` failed units (`system`,
    `debian@1000`, `user@10000`).
  - `dmesg -l err,crit,alert,emerg`: empty; `journalctl -b -p err..emerg`:
    `0` boot/system errors; `journalctl -b -p warning`: only the `3` expected
    `sim-missing` lines (`ModemManager` x2, `gnome-calls` x1).
  - `mmcli -L`: `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`
    (`ttyCP0`).
  - `debian@1000` `WAYLAND_DISPLAY=wayland-0 debian-s10-gpu-probe`: `PASS`
    (`9.700 ms`, `Mali-G76 (Panfrost)`); `EGL_PLATFORM=gbm debian-s10-gpu-probe`:
    `PASS` (`8.286 ms`, `Mali-G76 (Panfrost)`).
  - `s10-bt-health --json`: `healthy` (`exit_code=0`).
  - `debian-s10-boot-health-gate --dry-run --no-reboot`: `last_result=healthy`,
    `consecutive_unhealthy=0/5`.
  - Loader intact: exact `3` entries (`debian-s10.conf`
    `e2e4a3830092f7d345b5c15bfa380b5f`, `pmos-s10-prod-c08cce262.conf`
    `2a916458013012642660872258d48794`, `safemode.conf`
    `51fb0408a791aa6c96e8a050e6105fbd`), `/boot/loader/loader.conf`
    (`d99dcde9b70c26e0a7ae28525cf562d7`), `/boot/ubootefi.var`
    (`c9e9d904eae5f593dbe5621390ccee12`), `LoaderEntryDefault=debian-s10.conf`,
    `LoaderEntrySelected=debian-s10.conf`, `LoaderEntryOneShot` absent.
  - `@DEFAULT_AUDIO_SINK@`: `Volume: 0.59 [MUTED]`.

---

## 4. Not Measured / Out of Scope

- Forced `> 120 s` `openclaw-gateway` drain during shutdown (verified the
  configured `TimeoutStopUSec=6min` budget on `user@10000.service` and a clean
  shutdown/unmount/remount cycle; did not artificially stall `openclaw-gateway`
  past `120 s`).
- Audio output, outdoor GNSS fix, and physical SIM card tests.
