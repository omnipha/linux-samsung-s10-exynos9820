# `beyond2lte`: Eliminate Idle `1 Hz` Sysfs Polling in `beyond2lte-wifi-watchdog` (Issue #516)

Optimization and live verification record for
[omnipha/linux-samsung-s10-exynos9820#516](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/516)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-g5b658a70cfdc`,
Debian trixie + `keel`/`deck`/`rudder`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured`)

On `boot_id=88404296-2a90-45c2-9c92-4d36b7c65447` (`7.3.8-g5b658a70cfdc`),
`beyond2lte-wifi-watchdog.service` (`beyond2lte-wifi-watchdog --watch`, PID
`6189`) accumulated **`18 s`** CPU time over `~30 min` (`1822 s`) of idle
uptime (`20.384s` total CPU time reported by `systemd` at stop around
`~38 min`), making it the largest background daemon CPU consumer on `mb007`:

- **`10 s` idle window (`/proc/6189/stat`, `/proc/6189/status`):** **`9`** CPU
  ticks (`~90 ms`) and **`10`** `voluntary_ctxt_switches` (`1 Hz`).
- **Root cause (`in-tree` in [`tools/s10-wifi/beyond2lte-wifi-watchdog`](../../tools/s10-wifi/beyond2lte-wifi-watchdog)):**
  `watch_journal()` unconditionally passed `timeout=poll_interval_sec` (`1.0 s`)
  to `sel.select()` and ran `detect_brcmf_iface()` (`os.listdir("/sys/class/net")`
  plus `os.path.realpath()` on every interface's `device/driver` symlink) and
  `read_iface_operstate()` on every tick, even when
  `detector.resume_pending_since is None`.

---

## 2. Implementation (`in-tree`)

Changes in [`tools/s10-wifi/`](../../tools/s10-wifi/):

1. **[`beyond2lte-wifi-watchdog`](../../tools/s10-wifi/beyond2lte-wifi-watchdog):**
   - Added `_setup_stop_pipe()` (non-blocking self-pipe `_STOP_WAKE_R` /
     `_STOP_WAKE_W` registered in `selectors` and woken directly by
     `_handle_signal()`) so `watch_journal()` wakes immediately on
     `SIGTERM`/`SIGINT` without needing a periodic `select()` timeout.
   - Added `_watch_select_timeout()` and `_resume_check_due()`:
     - When `detector.resume_pending_since is None` (or
       `detector.connected_since_resume` is `True`), `sel.select(timeout=None)`
       blocks indefinitely on the `journalctl` pipe and wakeup pipe with zero
       sysfs lookups.
     - When a post-resume check is armed, `sel.select()` sleeps until just past
       `resume_pending_since + resume_timeout_sec` (or `max(poll_interval_sec,
       0.05)` if still in reload cooldown), and `detect_brcmf_iface()` +
       `read_iface_operstate()` run only when `_resume_check_due()` is `True`.
2. **[`test-beyond2lte-wifi-watchdog`](../../tools/s10-wifi/test-beyond2lte-wifi-watchdog):**
   - Added `test_watch_select_timeout_and_idle_zero_sysfs_polling`,
     `test_watch_mode_idle_blocks_without_sysfs_poll_and_exits_fast_on_sigterm`,
     and `test_watch_mode_mock_resume_timeout_triggers_reload`.

Installed `/usr/local/sbin/beyond2lte-wifi-watchdog` (and `90-beyond2lte-wifi.conf`,
`beyond2lte-wifi-watchdog.service`, `beyond2lte-wifi-resume.service`) are
byte-identical to the repository (`diff -u` empty).

### Unit Tests (`measured`)

```text
python3 -m py_compile tools/s10-wifi/beyond2lte-wifi-watchdog tools/s10-wifi/test-beyond2lte-wifi-watchdog
python3 tools/s10-wifi/test-beyond2lte-wifi-watchdog
Ran 17 tests in 1.832s — OK
```

---

## 3. Live Verification (`measured` on `mb007`)

Measured on `mb007` (`7.3.8-g5b658a70cfdc`,
`boot_id=88404296-2a90-45c2-9c92-4d36b7c65447`) after `sudo
./tools/s10-wifi/install-beyond2lte-wifi-watchdog`:

- **Service restart latency:** `sudo systemctl restart beyond2lte-wifi-watchdog.service`
  completed in **`124.4 ms`** (`MainPID=10390`), confirming immediate `SIGTERM`
  wakeup.
- **Idle CPU & wakeups (`MainPID=10390`, `/proc/10390/stat` & `/proc/10390/status`):**
  - `10 s` idle window: **`0` CPU ticks** and **`0` `voluntary_ctxt_switches`**
    (down from `9` ticks / `10` switches in `10 s`).
  - `30 s` idle window: **`0` CPU ticks** and **`0` `voluntary_ctxt_switches`**.
- **Watchdog & Wi-Fi state:**
  - `systemctl is-active beyond2lte-wifi-watchdog.service`: `active`.
  - `sudo /usr/local/sbin/beyond2lte-wifi-watchdog --status`:
    `beyond2lte_dt=yes`, `nm_conf=configured`,
    `brcm_modules=brcmfmac_wcc,brcmfmac,brcmutil`, `iface=wlp1s0`,
    `iface_present=yes`, `iface_operstate=up`.
  - `nmcli -t -f DEVICE,STATE device`: `wlp1s0:connected`.
- **System health:**
  - `systemctl is-system-running == running`, `0` failed units (`system`,
    `debian@1000`, `user@10000`), `dmesg -l err,crit,alert,emerg` empty,
    `journalctl -b -p err..emerg` empty, `debian-s10-boot-health-gate`
    `healthy`, `@DEFAULT_AUDIO_SINK@` `Volume: 0.59 [MUTED]`.

---

## 4. Not Measured

- Live post-`s2idle` resume timeout recovery on `mb007` (suspend remains paused
  under `#14`; covered in unit tests via `test_watch_mode_mock_resume_timeout_triggers_reload`).
- Multi-hour idle CPU accumulation across a full reboot cycle.
- Audio output, outdoor GNSS, physical SIM, and external peripherals.
