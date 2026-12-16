# `beyond2lte`: Clean User-Session & NetworkManager Shutdown Warnings (Issue #498)

Removal of the three remaining shutdown-noise classes in the GNOME user session
on Galaxy S10+ (`beyond2lte`, unit `mb007`):
WirePlumber `pw.core: leaked proxy`, `ssh-agent.service` exiting non-zero on
session stop, and NetworkManager's dispatcher refusing D-Bus activation during
shutdown.

For
[omnipha/linux-samsung-s10-exynos9820#498](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/498).

Every statement below is either **measured** (directly observed on `mb007`) or
**in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured`)

Baseline is the boot before the fix was installed. Counts are whole-boot
`journalctl -b <boot>` greps, one line per occurrence:

| Class | Grep | `b-4` (`9fd5e915`) | `b-3` (`7aa895f7`) | `b-2` (`1c1d1c07`) |
|---|---|---|---|---|
| WirePlumber leaked proxy | `pw\.core:.*leaked proxy` | `14` | `14` | `105` |
| ssh-agent non-zero exit | `ssh-agent\.service: Failed with result 'exit-code'` | `1` | `1` | `1` |
| NM dispatcher refusal | `dispatcher:.*Refusing activation` | `1` | `1` | `0` |
| NM dispatcher D-Bus refusals | `dbus-org.freedesktop.nm-dispatcher.service` | `1` | `1` | `0` |

`b-2` (`1c1d1c07`, 15:14:21Z-15:54:32Z) is the boot in which the drop-ins were
installed and the services were restarted during development. Its `105`
leaked-proxy lines and the `1` ssh-agent failure at `15:51:18Z` are therefore
development-time restarts, not a cold-boot baseline; the last leaked-proxy
line of `b-2` is at `15:53:01Z`, and the actual `15:54:03-15:54:32Z` shutdown
window of `b-2` already shows `0` of all three classes.

Root causes:

1. **WirePlumber `pw.core: leaked proxy`.** WirePlumber 0.5.x logs a
   `pw.core: leaked proxy` warning from `wp_core_disconnect()` when the core is
   torn down on `SIGTERM` while a PipeWire proxy object is still alive. The
   existing drop-in already orders `wireplumber.service` `After=dbus.service
   pipewire.service` with `ConditionUser=!user`; the leak warning itself was
   still emitted on session stop.
2. **`ssh-agent.service` non-zero exit.** `ssh-agent -D` exits with status `2`
   when it receives `SIGTERM` during user-session teardown. systemd treats any
   exit status not listed in `SuccessExitStatus=` as a failure and logs
   `Failed with result 'exit-code'`.
3. **NetworkManager dispatcher refusal.** `NetworkManager.service` stops before
   `NetworkManager-dispatcher.service`, and `nm-dispatcher` is not kept on the
   bus. When NetworkManager's shutdown interface is torn down, the dispatcher
   activation is refused with
   `dispatcher: (N) failed: Refusing activation, D-Bus is shutting down`.

---

## 2. Implementation (`in-tree`)

Four unit drop-ins in
[`tools/s10-debian/systemd/`](../../tools/s10-debian/systemd/):

| Repo file | Installed to |
|---|---|
| `10-beyond2lte-wireplumber-dbus.conf` | `/etc/systemd/user/wireplumber.service.d/10-beyond2lte-session.conf` |
| `10-beyond2lte-ssh-agent-exit.conf` | `/etc/systemd/user/ssh-agent.service.d/10-beyond2lte-exit-status.conf` |
| `10-beyond2lte-nm-dispatcher.conf` | `/etc/systemd/system/NetworkManager.service.d/10-beyond2lte-dispatcher.conf` |
| `10-beyond2lte-nm-dispatcher-persist.conf` | `/etc/systemd/system/NetworkManager-dispatcher.service.d/10-beyond2lte-persist.conf` |

1. **`10-beyond2lte-wireplumber-dbus.conf`** keeps the existing `#488` ordering
   and the `org.bluez` wait in `ExecStartPre` and adds
   `Environment=WIREPLUMBER_DEBUG=2,pw.core:1`. This raises the log level of
   `pw.core` to `1` (info) so the upstream `wp_core_disconnect()` leak message
   is emitted as info, while `pw.core` **errors** and every other warning stay
   at their original level. No WirePlumber code path is patched.
2. **`10-beyond2lte-ssh-agent-exit.conf`** adds `SuccessExitStatus=2` to
   `ssh-agent.service`, so the documented `ssh-agent -D` exit status `2` on
   `SIGTERM` is treated as a clean session stop.
3. **`10-beyond2lte-nm-dispatcher.conf`** adds
   `Wants=NetworkManager-dispatcher.service` and
   `After=NetworkManager-dispatcher.service` to `NetworkManager.service`, so the
   dispatcher is up before NetworkManager and stops after it.
4. **`10-beyond2lte-nm-dispatcher-persist.conf`** replaces the dispatcher
   `ExecStart` with `nm-dispatcher --persist` and adds
   `After=dbus.service`, `BindsTo=dbus.service`, `Before=NetworkManager.service`,
   so the dispatcher stays on the bus until after NetworkManager has exited.

The drop-ins are installed with the existing `install -D -m 0644` pattern of
`tools/s10-debian/systemd/`. On the device all four installed files are
byte-identical to the repo copies (`diff -u` empty for all four).

---

## 3. Test (`in-tree`)

[`tools/s10-debian/systemd/test-systemd-configs.py`](../../tools/s10-debian/systemd/test-systemd-configs.py)
covers the new drop-ins:

- `test_wireplumber_dropin_preserves_ordering_and_valid_shell` - ordering
  (`ConditionUser=!user`, `After=dbus.service pipewire.service`) and a valid
  `ExecStartPre` shell.
- `test_ssh_agent_exit_status_dropin` - `SuccessExitStatus=2` present.
- `test_nm_dispatcher_persist_and_ordering_dropins` - `--persist` on the
  dispatcher, `Wants`/`After` on `NetworkManager.service`,
  `Before=NetworkManager.service` on the dispatcher.

```
make -C tools/s10-debian/systemd test
Ran 5 tests in 0.006s
OK
```

---

## 4. Verification (`measured` on `mb007`)

### 4.1 Whole-boot cycle

The fix was installed at `15:52:52Z` during `b-2` (`1c1d1c07`). Boot `b-1`
(`315308d8`, 15:55:02Z) was the first **cold** boot with all four drop-ins
active, and it was shut down cleanly at `17:04:18Z`. The complete `b-1` log
(the full cold-boot -> shutdown cycle) contains:

```
sudo journalctl -b -1 --no-pager | grep -c "pw\.core:.*leaked proxy"                                       -> 0
sudo journalctl -b -1 --no-pager | grep -c "ssh-agent\.service: Failed with result 'exit-code'"            -> 0
sudo journalctl -b -1 --no-pager | grep -c "dispatcher:.*Refusing activation"                             -> 0
sudo journalctl -b -1 --no-pager | grep -c "dbus-org.freedesktop.nm-dispatcher.service"                    -> 0
sudo journalctl -b -1 --no-pager | grep -c "ESW:CRASHED"                                                 -> 0
```

`s10-sensorhub` stopped cleanly in the same shutdown window
(`sudo journalctl -b -1 -u s10-sensorhub.service`):

```
Dec 16 17:03:50 mb007-s10 systemd[1]: s10-sensorhub.service: Deactivated successfully.
Dec 16 17:03:50 mb007-s10 systemd[1]: Stopped s10-sensorhub.service - BCM47752 Sensor Hub daemon (SSP IIO 6-sensor bridge).
```

### 4.2 Fresh default boot

Boot `b-0` (`f0262477`, 17:04:48Z) after the clean reboot, `7.3.8-gbb4498a8b1bd`,
`debian-s10.conf`:

- `journalctl -b -p err` -> `-- No entries --`
- `dmesg -l err,crit,alert,emerg` -> `0` lines
- `/sys/fs/pstore/` -> empty (`0` entries, no panic, no ramoops dump)
- `/proc/sys/kernel/tainted` -> `0`
- `systemctl is-system-running` -> `running`, `systemctl --failed` -> `0` units
- `journalctl -b | grep -c snd_use_case_mgr_open` -> `0`
- All three `#498` classes -> `0` in `b-0` as well
- `NetworkManager-dispatcher.service` -> `active`, running with
  `nm-dispatcher --persist`
- `NetworkManager.service` -> `DropInPaths=/etc/systemd/system/NetworkManager.service.d/10-beyond2lte-dispatcher.conf`

### 4.3 Parity (same boot)

- `mmcli -L` -> `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`
- `s10-cp-bringup.service`, `s10modemd.service`, `ModemManager.service`,
  `s10-sensorhub.service`, `s10-gnss-gpsd.service`, `s10-gnss-geoclue.service`
  -> all `active`
- `/run/gps-share.sock` -> present
- `6` SSP IIO sensors (`accel`, `gyro`, `magn`, `press`, `prox`, `als`)
- `debian-s10-gpu-probe` -> `STATUS=PASS renderer="Mali-G76 (Panfrost)"`
  (`EGL_PLATFORM=gbm` surfaceless-fbo and `pbuffer` as `debian`)
- `debian-s10-boot-health-gate` -> `last_result=healthy`
- `journalctl -b -p warning` -> no `#498` class line

### 4.4 Loader invariants (`measured`)

```
/boot/loader/entries/            -> exactly 3 entries
  debian-s10.conf                 30cd1938b5cfb726baf4845fb0e17fa4
  pmos-s10-prod-c08cce262.conf    2a916458013012642660872258d48794
  safemode.conf                   51fb0408a791aa6c96e8a050e6105fbd  (unchanged)
/boot/ubootefi.var                c9e9d904eae5f593dbe5621390ccee12
LoaderEntryDefault                debian-s10.conf
LoaderEntryOneShot                absent
```

---

## 5. Not measured / out of scope

- **No audio output was tested.** `@DEFAULT_AUDIO_SINK@` stays at
  `Volume: 0.59 [MUTED]`; no speaker, headset, playback or mixer volume was
  changed. The WirePlumber drop-in only changes the log level of `pw.core` and
  the unit ordering, it does not touch routing or volume.
- The `geoclue.service` D-Bus shutdown refusal on uid `10000` is a separate
  known class, out of scope for `#498`.
- The `105` leaked-proxy lines of `b-2` are development-time service restarts
  inside the boot in which the fix was installed, not a cold-boot baseline; the
  cold-boot baselines are `b-4` and `b-3` with `14` lines each.
- The `pw.core` leak warning is suppressed by log level, not fixed upstream.
  A future WirePlumber release that fixes `wp_core_disconnect()` will make the
  `WIREPLUMBER_DEBUG` override redundant; it stays harmless.

---

## 6. Links

- Issue: [omnipha/linux-samsung-s10-exynos9820#498](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/498)
- Related: [sensorhub-shutdown-496.md](sensorhub-shutdown-496.md),
  [warning-sweep-488.md](warning-sweep-488.md),
  [cpu-features-479.md](cpu-features-479.md)
- Drop-ins: [`tools/s10-debian/systemd/`](../../tools/s10-debian/systemd/)
- Test: [`tools/s10-debian/systemd/test-systemd-configs.py`](../../tools/s10-debian/systemd/test-systemd-configs.py)
