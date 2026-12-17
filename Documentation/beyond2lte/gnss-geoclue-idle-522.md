# `beyond2lte`: Zero-Idle-Poll `s10-gnss-geoclue` Event Loop (Issue #522)

Optimization and live verification record for
[omnipha/linux-samsung-s10-exynos9820#522](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/522)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-g5b658a70cfdc`,
Debian trixie + `keel`/`deck`/`rudder`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured`)

On `boot_id=88404296-2a90-45c2-9c92-4d36b7c65447` (`7.3.8-g5b658a70cfdc`,
`~21.3 h` uptime), `s10-gnss-geoclue.service` (`s10-gnss-geoclue --stop-grace 5
--min-session 5`, PID `6036`) accumulated **`2,240` CPU ticks** (`22.40 s` CPU,
`22.472 s` reported by `systemd` on stop) and **`76,672`
`voluntary_ctxt_switches`** while idle with zero connected GeoClue clients:

- **`60 s` idle baseline (`/proc/6036/stat`, `/proc/6036/status`):** **`3` CPU
  ticks** and **`60` `voluntary_ctxt_switches`** (`1.00 Hz`, `0` nonvoluntary
  switches).
- **Root cause (`in-tree` in
  [`tools/s10-gnss/s10-gnss-geoclue.py`](../../tools/s10-gnss/s10-gnss-geoclue.py)):**
  `main()` looped `bridge.step(timeout=1.0)`, passing a fixed `1.0 s` timeout to
  `self.sel.select()` even when zero clients were connected to
  `/run/gps-share.sock` (`self.clients` empty), `self.gnss_active` was
  `False`, and `self.fd_r` was `None`.

---

## 2. Implementation (`in-tree`)

Changes in [`tools/s10-gnss/`](../../tools/s10-gnss/):

1. **[`s10-gnss-geoclue.py`](../../tools/s10-gnss/s10-gnss-geoclue.py):**
   - Added a non-blocking wakeup self-pipe (`_stop_r` / `_stop_w` registered in
     `self.sel` as `"stop"` and closed in `close()`) plus `request_stop()`,
     invoked by the `SIGINT`/`SIGTERM` handler so `select()` exits immediately
     without relying on a periodic poll timeout.
   - Added `_next_step_timeout(now=None)`:
     - Returns `None` when idle (`not self.clients and not self.gnss_active and
       self.fd_r is None`) or when clients are connected and `self.fd_r` is
       open, blocking on `/run/gps-share.sock`, client sockets, `gnss_rx`, and
       the stop pipe with zero timer wakeups.
     - Returns the `1.0 s` pipe-open retry deadline (`last_connect_attempt +
       1.0`) when clients are waiting on `gpsd` pipes (`self.clients and
       self.fd_r is None`).
     - Returns the holdover stop deadline (`last_client_left_at + stop_grace_s`
       and `first_rx_at + min_session_s` or `session_started_at +
       max(startup_timeout_s, min_session_s)` with `+1 ms` hrtimer slack) when
       waiting to send `gps_stop` after the last client disconnects.
   - Updated `step(timeout=None)` and `main()` (`bridge.step()`) so
     `select()` uses `_next_step_timeout()` directly (or `min(timeout, ...)`
     when a caller passes an explicit `timeout` bound).
2. **[`test-phase9-clients.py`](../../tools/s10-gnss/test-phase9-clients.py):**
   - Added `test_next_step_timeout_idle_retry_and_holdover_deadlines` and
     `test_idle_step_blocks_until_request_stop_and_single_step_holdover`.

Installed `/usr/local/sbin/s10-gnss-geoclue` (and sibling `s10-gnss` scripts /
systemd units) are byte-identical to the repository (`diff -u` empty).

### Unit Tests (`measured`)

```text
make -C tools/s10-gnss check
py_compile OK
test-bbd-probe (unit): 13/13 OK
test-phase9-clients: 16/16 OK
test-bbd-probe (PTY mock): 6/6 OK
sh -n: 4/4 OK
```

---

## 3. Live Verification (`measured` on `mb007`)

Measured on `mb007` (`7.3.8-g5b658a70cfdc`,
`boot_id=88404296-2a90-45c2-9c92-4d36b7c65447`, no reboot) after installing
`/usr/local/sbin/s10-gnss-geoclue`:

- **Restart latency & AppArmor confinement:**
  - `sudo systemctl restart s10-gnss-geoclue.service` completed in **`218.3 ms`**
    (`MainPID=27480`).
  - `aa-status`: `s10-gnss-geoclue` enforced on `/usr/bin/python3.13 (27480)`,
    `0` AppArmor `DENIED` entries in `journalctl -b`.
- **`60 s` idle window (`MainPID=27480`, `/proc/27480/stat` &
  `/proc/27480/status`):**
  - **`0` CPU ticks** and **`0` `voluntary_ctxt_switches`** (`0` nonvoluntary
    switches), down from `3` ticks / `60` switches in `60 s`.
- **Live on-demand `/run/gps-share.sock` & `GeoClue2` session:**
  - Connecting a client to `/run/gps-share.sock` woke `s10-gnss-geoclue`
    immediately (`Client connected (active=1)` -> `GNSS session started`),
    transitioned `/sys/bbd/bbd` from `gps_core_on=0` (`ESW:READY`) to
    `gps_core_on=1` (`last_cmd=GPSD:CORE_ON`), and delivered `5` standard NMEA
    sentences (`$GPGGA`, `$GPGSA`, `$GNGSA`).
  - After disconnect, `s10-gnss-geoclue` held `5 s` and logged `Stopped GNSS
    session (no active clients)`, `/sys/bbd/bbd` settled back to `gps_core_on=0`
    (`last_cmd=GPSD:CORE_OFF`), and a post-session `10 s` idle window on
    `PID 27480` returned **`0` CPU ticks / `0` `voluntary_ctxt_switches`**.
  - `Geoclue.Simple.new("org.gnome.Maps", EXACT)` succeeded
    (`accuracy=25000.0`, `ipf fallback (from GeoIP data)`).
- **System health & invariants:**
  - `s10-sensorhub.service`, `s10-gnss-gpsd.service`, `s10-gnss-geoclue.service`,
    and `geoclue.service` all `active`.
  - `systemctl is-system-running == running`, `0` failed units (`system`,
    `debian@1000`, `user@10000`), `tainted=0`, `/sys/fs/pstore/` empty,
    `dmesg -l err,crit,alert,emerg` & `journalctl -b -p err..emerg` empty,
    `@DEFAULT_AUDIO_SINK@` `Volume: 0.59 [MUTED]`, exact `3` loader entries
    (`safemode.conf` `51fb0408a791aa6c96e8a050e6105fbd`, `debian-s10.conf`
    `e2e4a3830092f7d345b5c15bfa380b5f`, `/boot/loader/loader.conf`
    `d99dcde9b70c26e0a7ae28525cf562d7`, `/boot/ubootefi.var`
    `c9e9d904eae5f593dbe5621390ccee12`).

---

## 4. Not Measured

- Outdoor 3D GNSS PVT fix (remains tracked under `#8`).
- Multi-hour idle CPU accumulation across a full reboot cycle.
- Audio output, physical SIM, and external peripherals.
