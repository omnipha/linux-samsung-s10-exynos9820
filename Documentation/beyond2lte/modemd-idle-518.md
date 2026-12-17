# `beyond2lte`: Deadline-Bounded `s10modemd` Event Loop (Issue #518)

Optimization, 60 s idle measurement, and 10-minute stability verification for
[omnipha/linux-samsung-s10-exynos9820#518](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/518)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-g5b658a70cfdc`,
Debian trixie + `keel`/`deck`/`rudder`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured`)

On `boot_id=88404296-2a90-45c2-9c92-4d36b7c65447` (`7.3.8-g5b658a70cfdc`,
`~20 h` uptime, no SIM inserted), `s10modemd.service` (PID `6487`) accumulated
**`6 min 53.116 s`** CPU time (`412.9 s`, `155,080` `voluntary_ctxt_switches`):

- **`60 s` idle baseline:** **`28` CPU ticks** (`~0.28 s` CPU / `60 s`,
  `~0.47%` of one core) and **`130` `voluntary_ctxt_switches`** (`~2.2/s`).
- **Root cause (`in-tree` in [`tools/s10-modem/s10modemd.py`](../../tools/s10-modem/s10modemd.py)):**
  `main()` passed a fixed `0.5 s` timeout to `select.select(fds, [], [], 0.5
  if m.evt is not None else 0.005)` even though `/dev/s10modem-evt` (`m.evt`)
  was already in `fds` to wake the loop on CP interrupts, causing `2 Hz`
  periodic wakeups while waiting for the `30 s` `m.refresh_dynamic()` cadence.

---

## 2. Implementation (`in-tree`)

Changes in [`tools/s10-modem/`](../../tools/s10-modem/):

1. **[`s10modemd.py`](../../tools/s10-modem/s10modemd.py):**
   - Defined `REFRESH_INTERVAL = 30.0`, `_active_loop_deadlines(m, last_refresh,
     refresh_interval=REFRESH_INTERVAL)`, and `_loop_select_timeout(evt, now,
     last_refresh, refresh_interval=REFRESH_INTERVAL, extra_deadlines=())`.
   - Preserved the exact `0.005` (`5 ms`) polling timeout when `evt is None`.
   - When `evt is not None`, `select.select()` sleeps until the earliest
     active monotonic deadline (`last + 30.0` for `m.refresh_dynamic()`, plus
     any active `voice.call` ring, `sms.input`/`sms.pending`, or
     `telephony.applied_at` deadlines, with `+1 ms` hrtimer slack so the
     post-select `now - last >= REFRESH_INTERVAL` check fires cleanly on a
     single wakeup).
   - Initialized `last = time.monotonic()` before entering the loop (right
     after `m.refresh_static(wait_rssi=0.0)` already refreshed dynamic state).
2. **[`test-daemon.py`](../../tools/s10-modem/test-daemon.py):**
   - Added `test_loop_select_timeout_deadline_and_no_evt_fallback` covering
     `evt is None` (`5 ms`), `evt` open (`30 s` `refresh_dynamic()` deadline +
     `1 ms` slack), and earlier active voice/SMS/telephony deadlines.

Installed `/usr/local/lib/s10-modem/s10modemd.py` is byte-identical to
`tools/s10-modem/s10modemd.py` (`diff -u` empty).

### Unit Tests (`measured`)

```text
make -C tools/s10-modem check
20 (test-daemon.py) + 20 (test-sms.py) + 20 (test-telephony-policy.py) + 6 (test-cp-boot.py) = 66/66 OK
py_compile + sh -n OK
```

---

## 3. Live Restart, `60 s` Idle & `10-Minute` Watch (`measured` on `mb007`)

Measured on `mb007` (`7.3.8-g5b658a70cfdc`,
`boot_id=88404296-2a90-45c2-9c92-4d36b7c65447`, no reboot) after
`sudo make -C tools/s10-modem install` + `sudo systemctl daemon-reload`:

- **Restart latency & startup:**
  - `sudo systemctl restart s10modemd.service` completed in **`231.9 ms`**
    (`MainPID=21163`, vs `~292 ms` in `#511`).
  - `/var/log/s10-modem/s10modemd.log`: `1797540173.864 s10modemd start` ->
    `1797540173.877 imei ok ver G975FXXSGHWC2 pin 128 plmn 26203` ->
    `1797540173.877 AT on /dev/ttyCP0 -> /run/s10modem/at` (`13 ms` daemon
    startup).
- **`60 s` idle window (`MainPID=21163`, `/proc/21163/stat` & `/proc/21163/status`):**
  - **`1` CPU tick** (`~0.01 s`, down **`96.4%`** from `28` ticks).
  - **`10` `voluntary_ctxt_switches`** (down **`92.3%`** from `130` switches,
    matching two `30 s` `refresh_dynamic()` IPC cycles).
- **`10-minute` (`600 s`) continuous watch (`MainPID=21163`):**
  - `NRestarts=0` (same PID `21163` across all `10` minute samples, zero
    restart loops).
  - `10-min` totals: **`22` CPU ticks** (`~0.22 s` total across `10 min`,
    `~0.037%` of one core) and **`110` `voluntary_ctxt_switches`** (`11/min`).
- **Modem & system health post-watch:**
  - `s10modemd.service`, `s10-cp-bringup.service`, `ModemManager.service`, and
    `beyond2lte-wifi-watchdog.service` all `active`.
  - `mmcli -L`: `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`;
    `mmcli -m 0`: `firmware revision: G975FXXSGHWC2`, `primary port: ttyCP0`,
    `ports: rmnet0 (net), ttyCP0 (at)`, `state: failed`,
    `failed reason: sim-missing`, `power state: on`.
  - `tainted=0`, `/sys/fs/pstore/` empty, `systemctl is-system-running == running`,
    `0` failed units (`system`, `debian@1000`, `user@10000`),
    `dmesg -l err,crit,alert,emerg` & `journalctl -b -p err..emerg` empty,
    `@DEFAULT_AUDIO_SINK@` `Volume: 0.59 [MUTED]`.
  - Loader intact: exact `3` entries (`debian-s10.conf`
    `e2e4a3830092f7d345b5c15bfa380b5f`, `pmos-s10-prod-c08cce262.conf`
    `2a916458013012642660872258d48794`, `safemode.conf`
    `51fb0408a791aa6c96e8a050e6105fbd`), `/boot/loader/loader.conf`
    (`d99dcde9b70c26e0a7ae28525cf562d7`), `/boot/ubootefi.var`
    (`c9e9d904eae5f593dbe5621390ccee12`), `LoaderEntryDefault=debian-s10.conf`,
    `LoaderEntrySelected=debian-s10.conf`, `LoaderEntryOneShot` absent.

---

## 4. Not Measured

- Cellular network registration, voice calls, SMS, and mobile data bearer
  (require a physical SIM card; `no-evt` `5 ms` fallback path is verified by
  unit test rather than disabling `/dev/s10modem-evt` on `mb007`).
- Multi-hour idle CPU accumulation beyond the `10-minute` watch.
- Audio output (forbidden without owner authorization).
