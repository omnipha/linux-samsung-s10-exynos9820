# `beyond2lte`: Asynchronous `s10modemd.service` Startup (Issue #511)

Optimization and live verification record for
[omnipha/linux-samsung-s10-exynos9820#511](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/511)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-g5b658a70cfdc`,
Debian trixie + `keel`/`deck`/`rudder`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured`)

On `boot_id=0d69115bb3d545539a6520a58cc8de86` (`7.3.8-g5b658a70cfdc`),
after `#507` reduced `s10-cp-bringup.service` to `~1.4s`, `s10modemd.service`
remained at `3.583s` in `systemd-analyze blame` (`[12.408327]` ->
`[15.991726]`; `3.479s` daemon startup in `/var/log/s10-modem/s10modemd.log`
from `1797463100.909` to `1797463104.388`) because `main()` executed two
fixed blocking waits before creating `AT(m)` (`/dev/ttyCP0`) and calling
`_sd_notify_ready()`:

1. **`Modem.set_radio(1)` unconditional `1.0s` loop:** transmitted IPC PWR
   (`0x01/0x07/01`) and looped `self.pump(); self.wait_evt(0.05)` for a full
   `1.0s` regardless of when the PWR notification arrived.
2. **`Modem.refresh_static()` blocking `2.0s` RSSI wait:** transmitted
   `0x07/0x06` (`type=2`) and blocked up to `2.0s` polling `self.asu == 99`
   when no SIM was inserted or before an RSSI notification arrived.

On `sudo systemctl restart s10modemd.service` (already-booted CP), the same
sleeps made restart take `1.305s` (`1797464545.867 -> 1797464546.915`, `1.048s`
daemon startup).

---

## 2. Implementation (`in-tree`)

Changes in [`tools/s10-modem/`](../../tools/s10-modem/):

1. **[`s10modemd.py`](../../tools/s10-modem/s10modemd.py):**
   - Added `self.pwr_seq` in `Modem.__init__()`, incremented in
     `Modem.on_ipc()` on `(1, 7, 3)` (`PWR` notification).
   - Updated `Modem.set_radio(self, cfun, wait=1.0)` to exit early as soon as
     `self.pwr_seq != pwr_before`, and skip waiting when `wait <= 0`.
   - Updated `Modem.refresh_static(self, wait_rssi=0.0)` to send the initial
     `0x0a/0x03` request with `timeout=3.0` (so RFS/IPC traffic pumps until
     `AST_POWERON` and IMEI/SW version arrive) and issue the `0x07/0x06` RSSI
     request asynchronously without blocking when `wait_rssi <= 0`.
   - Updated `main()` to invoke `m.set_radio(1, wait=0.0)` and
     `m.refresh_static(wait_rssi=0.0)`.
2. **[`test-daemon.py`](../../tools/s10-modem/test-daemon.py):**
   - Added `test_set_radio_stops_waiting_on_pwr_noti_and_supports_no_wait` and
     `test_refresh_static_does_not_block_for_rssi_when_wait_rssi_zero`.

Installed `/usr/local/lib/s10-modem/s10modemd.py` is byte-identical to
`tools/s10-modem/s10modemd.py` (`diff -u` empty).

### Unit Tests (`measured`)

```text
make -C tools/s10-modem check
19 (test-daemon.py) + 20 (test-sms.py) + 20 (test-telephony-policy.py) + 6 (test-cp-boot.py) = 65/65 OK
py_compile + sh -n OK
```

---

## 3. Live Cold-Boot & Restart Verification (`measured` on `mb007`)

Measured on fresh cold boot `boot_id=92c30d59-2c81-4f32-b727-18446c40e93d`
(`7.3.8-g5b658a70cfdc`, `debian-s10.conf`):

- **`systemd-analyze time`**: `16.572s (firmware) + 5.266s (loader) + 5.085s (kernel) + 5.311s (userspace) = 32.236s`
  (`graphical.target` reached after `4.702s` in userspace).
- **`systemd-analyze blame`**:
  - `s10modemd.service`: **`1.526s`** (`[12.295716]` -> `[13.822148]`),
    down **`2.057s`** (`57.4%` faster) from the `3.583s` baseline.
  - `s10-cp-bringup.service`: `1.387s` (`[10.901858]` -> `[12.289240]`).
  - `ModemManager.service`: `202ms` (`[7.824211]` -> `[8.026328]`); probed
    `/dev/ttyCP0` at `[14.259906]`, created `s10-modem` at `[16.258938]`,
    and reached `sim-missing` at `[16.591584]`.
- **`/var/log/s10-modem/s10modemd.log`**:
  - `1797464647.875 s10modemd start` -> `1797464649.308 AT on /dev/ttyCP0 -> /run/s10modem/at`
    (**`1.433s`** daemon startup vs `3.479s` baseline), with `AST_POWERON` at
    `1797464649.295` and `imei ok ver G975FXXSGHWC2`.
- **Modem state**:
  - `s10-cp-bringup.service` `active (exited)`, `s10modemd.service` `active (running)`,
    `ModemManager.service` `active (running)`.
  - `/dev/ttyCP0` and `/dev/ttyCP1` (`crw-rw---- root:dialout`).
  - `mmcli -L`: `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`.
  - `mmcli -m 0`: `firmware revision: G975FXXSGHWC2`, `primary port: ttyCP0`,
    `ports: rmnet0 (net), ttyCP0 (at)`, `state: failed`,
    `failed reason: sim-missing`, `power state: on`, valid IMEI.
- **Restart latency & health**:
  - `sudo systemctl restart s10modemd.service` completed in **`292 ms`**
    wall-clock (`1797465897.614` -> `1797465897.630`, **`16 ms`** daemon
    startup vs `1.305s` / `1.048s` baseline), keeping `mmcli -L` / `mmcli -m 0`
    at `[Samsung] SM-G975F` (`ttyCP0`, `rmnet0`, `sim-missing`, `power state: on`).
- **System health invariants**:
  - `uname -r == 7.3.8-g5b658a70cfdc`, `/proc/sys/kernel/tainted == 0`,
    `/sys/fs/pstore/` empty.
  - `systemctl is-system-running == running`, `0` failed units (`system`,
    `debian@1000`, `user@10000`).
  - `dmesg -l err,crit,alert,emerg` and `journalctl -b -p err..emerg` empty;
    `journalctl -b -p warning` has only the `3` expected `sim-missing` lines
    (`ModemManager` x2, `gnome-calls` x1); `0` `Avahi client failure` lines in
    `journalctl -b -1`.
  - `debian-s10-boot-health-gate` `healthy` (`healthy_boots_total=149`),
    `s10-bt-health --json` `status=healthy` (`exit_code=0`),
    `WAYLAND_DISPLAY=wayland-0 debian-s10-gpu-probe` (`10.762 ms`) &
    `EGL_PLATFORM=gbm debian-s10-gpu-probe` (`7.624 ms`) `PASS`
    (`Mali-G76 (Panfrost)`).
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

- Cellular network registration, voice calls, SMS, and mobile data bearer
  (require a physical SIM card and tower test).
- Any audio output test.
