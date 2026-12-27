# `beyond2lte`: Cold-Boot SIM Race Fix & Mobile Data Blocker (`#429`)

Cold-boot SIM initialization race fix (`Refs #429`) and over-the-air cellular
registration / mobile data diagnosis for
[omnipha/linux-samsung-s10-exynos9820#429](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/429)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-g8574ae720285`,
Debian trixie + `ModemManager` `1.24.0-1+deb13u1`).

All subscriber, operator, and equipment identifiers (`IMSI`, `ICCID`, `IMEI`,
device ID, MCC/MNC PLMN codes, phone numbers, APN names/credentials) are
omitted or marked `[REDACTED]`.

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Cold-Boot SIM Boot-Race Baseline & Fix

### Baseline (`measured` on `7.3.8-g8574ae720285`)

On `boot_id=5d7a0deb-edc5-4a35-8f19-3ee6d2f68ddd` (`11:45:32 UTC`), `s10modemd`
queried `0x05/0x01` (`SEC_PIN_STATUS`) at startup (`1798371933.924`) while the
CP was still initializing the SIM (`pin None plmn 000000`). `ModemManager`
(`PID 6164`) probed `/dev/ttyCP0`, sent `AT+CPIN?` (`1798371936.633`), received
`+CME ERROR: 10`, and placed `modem0` in `failed (sim-missing)` at
`[16.122586]`–`[16.253097]`. The CP finished SIM initialization `~8.16 s` after
the initial query (`1798371942.081`, emitting `05/0c`, `05/10`, `05/07`,
`01/07`, `05/07`). While
[`#552`](sim-hot-insert-552.md) added unsolicited `0x05/*` tracking and
`libmm-plugin-s10.so` hot-swap reprobing, `s10modemd` did not poll `0x05/0x01`
if initial `pin` was `None` and no unsolicited `0x05/*` notification triggered
a re-query.

### Implementation (`in-tree` in `tools/s10-modem/`)

1. **[`tools/s10-modem/s10modemd.py`](../../tools/s10-modem/s10modemd.py)**
   (installed byte-identically at `/usr/local/lib/s10-modem/s10modemd.py`):
   - Added bounded initial `pin is None` polling (`SIM_INIT_WINDOW = 24.0`,
     `SIM_INIT_POLL_INTERVAL = 3.0`, max `8` polls) in `Modem.check_sim_change()`,
     integrating `sim_recheck_at` with `_active_loop_deadlines()` so idle wakeups
     stop permanently as soon as `self.pin is not None` or the `24 s` window
     expires.
   - Armed up to `3` `0.5 s` retries (`_sim_recheck_left`) if `pin` transitions
     `None -> 0` before `imsi_ready()` so `+S10SIM: 1` waits until IMSI is
     readable.
2. **[`tools/s10-modem/test-daemon.py`](../../tools/s10-modem/test-daemon.py):**
   - Added `test_sim_appears_after_initial_pin_none` covering startup with
     `pin=None`, bounded `3 s` polling, `+S10SIM: 1` emission once `pin=0` and
     `imsi_ready()`, and permanent stop after `8` polls (`24 s`) if `pin`
     remains `None`.

### Cold-Boot & Unit Verification (`measured` on `mb007`)

- **Unit tests:** `make -C tools/s10-modem check` -> **`68/68 OK`** (`22`
  `test-daemon.py` + `20` `test-sms.py` + `20` `test-telephony-policy.py` + `6`
  `test-cp-boot.py`, plus `py_compile` + `sh -n`).
- **Pre-reboot `#511`/`#518` non-regression:** `systemctl restart
  s10modemd.service` `295 ms`; `60 s` idle `s10modemd` (`PID 13132`): `utime +4`,
  `stime +1` (`5` ticks), `voluntary_ctxt_switches +24`,
  `nonvoluntary_ctxt_switches +0`.
- **Cold boot on `7.3.8-g8574ae720285` (`boot_id=9aca8510-9fd5-46b4-b3eb-b943ea0e1e27`, `/boot` untouched):**
  - `[10.854015]` / `1798375423.423`: `s10modemd` started; initial `0x05/0x01`
    returned `pin None plmn 000000` (`1798375424.874`).
  - `[15.100928]`–`[15.272574]`: `ModemManager[6135]` hit `failed (sim-missing)`
    on `modem0` after `AT+CPIN?` (`1798375427.568`).
  - `[20.963321]` / `1798375433.442` (`~8.57 s` after initial `pin None`,
    `~5.69 s` after `sim-missing`): `s10modemd` emitted `AT> +S10SIM: 1`.
  - `[20.963321]` -> `[23.937310]` (`2.974 s`): `ModemManager[6135]` logged
    `[modem0] (s10) +S10SIM: 1 -> reprobing modem for SIM change`, created
    `/org/freedesktop/ModemManager1/Modem/1 [Samsung] SM-G975F`, and reached
    `state: disabled` with `/org/freedesktop/ModemManager1/SIM/0` (`active: yes`,
    `IMSI=[REDACTED]`) without restarting `s10modemd` or `ModemManager`.

---

## 2. Mobile Data Blocker: Network Rejects SIM (`measured` on `mb007`)

Both before reboot (`5d7a0deb`) and on the fresh cold boot (`9aca8510`), the
inserted physical SIM is unlocked and readable, and the modem reaches the radio
access network, but the operator network rejects registration:

- **SIM & signal:** `05/01` = `00 00` (`pin=0`), `AT+CIMI` / `0a/02` returns a
  valid 15-digit numeric IMSI (`IMSI=[REDACTED]`), and signal strength reads
  `AT+CSQ = 18,99` (`{"asu": 18}` pre-reboot) / `{"asu": 16}` (`9aca8510`).
- **ModemManager enable (`9aca8510`):** `sudo mmcli -m any --enable` runs
  `AT+CIMI`, `AT+CREG=2`, `AT+CGREG=2`, `AT+CEREG=2`, `AT+CGCONTRDP=1`,
  `AT+CREG?`, `AT+CGREG?`, `AT+CEREG?` and transitions `Modem/1` (`[Samsung]
  SM-G975F`, `G975FXXSGHWC2`, `ttyCP0`, `rmnet0`) to `state: enabled`, `power
  state: on`, **`3GPP | registration: denied`**, **`packet service state:
  detached`**.
- **Over-the-air reject causes:**
  - Pre-reboot (`5d7a0deb`): LTE Attach and 2G CS Location Update reached the
    serving PLMN `[REDACTED]` (`08/03`, LTE `act=0x21` and 2G `act=0x03`) and
    received **3GPP MM Reject Cause `#2` (`IMSI unknown in HLR`)** (`08/05 dom=2
    st=4 cause=0x02`) and **GMM Reject Cause `#7` (`GPRS services not
    allowed`)** (`08/05 dom=3 st=1 cause=0x07`). Manual PLMN scan/select
    (`08/04` -> `80/01 64 00` / `NoNetwork`, `08/02` restored `0x02` AUTO
    verified via `08/02 GET -> 02`) also stayed `registration: denied`.
  - Fresh cold boot (`9aca8510`): CP diagnostics recorded fresh `MM Reject #2`
    entries at `2026-12-27 12:44:27Z` in
    `/var/lib/s10-modem/rfs-root/err/csdiag_mmrj_Info.dat` (`[REDACTED] 000000 1
    1 2 0000 5605 1 5206` / `5406` / `0000`) and `csdiag_nosvc_Info.dat` at
    `12:44:43Z`.

### System Health (`measured` on `mb007`, `9aca8510`)

- `uname -r == 7.3.8-g8574ae720285`, `/proc/sys/kernel/tainted == 0`,
  `/sys/fs/pstore/` empty, `systemctl is-system-running == running`, `0` failed
  units (`system`, `debian@1000`, `user@10000`), `dmesg -l err,crit,alert,emerg`
  and `journalctl -b -p err..emerg` empty, `wlp1s0:wifi:connected`,
  `s10-bt-health` `healthy`, `debian-s10-boot-health-gate` `healthy`,
  `@DEFAULT_AUDIO_SINK@` `Volume: 0.53 [MUTED]`, and exact `3` loader entries
  (`debian-s10.conf`, `pmos-s10-prod-c08cce262.conf`, `safemode.conf`
  `51fb0408a791aa6c96e8a050e6105fbd`).

---

## 3. Not Measured (Blocked on Provisioned SIM)

- PS attach (`+CGATT=1` / `0d/03`), PDP/PDN context activation (`+CGDCONT`,
  `+CGACT=1`), `rmnet0` IP assignment, and cellular ping/download throughput
  cannot be measured until an active, operator-provisioned SIM (not rejected
  with 3GPP MM `#2` `IMSI unknown in HLR`) is inserted.
- Audio output (`@DEFAULT_AUDIO_SINK@` remained `[MUTED]`).
