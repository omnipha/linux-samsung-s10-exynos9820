# `beyond2lte`: Retry-Storm-Free Automatic Modem Bring-Up (`#429`)

Automatic modem enable and registration-gated `NetworkManager` `gsm` profile
activation without retry loops on unprovisioned SIMs, for
[omnipha/linux-samsung-s10-exynos9820#429](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/429)
and repeatability verification
[omnipha/linux-samsung-s10-exynos9820#567](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/567)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-gc24e4da98945`,
Debian trixie + `ModemManager` `1.24.0-1+deb13u1` + `NetworkManager`
`1.52.1-1`).

All subscriber, operator, and equipment identifiers (`IMSI`, `ICCID`, `IMEI`,
device ID, MCC/MNC PLMN codes, phone numbers, APN names/credentials, IP
addresses, SSIDs, MACs) are omitted or marked `[REDACTED]`.

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Prior Baseline & `nm-dispatcher` Limitation (`measured` on `mb007`)

1. **Autoconnect retry storm (`measured`, `2026-12-28 11:14 UTC`):**
   - `NetworkManager` exposes `Modem/0` (`rmnet0 (net), ttyCP0 (at)`) under
     device `ttyCP0:gsm`. A `gsm` profile with
     `connection.interface-name=rmnet0` failed to match `ttyCP0`.
   - With `connection.autoconnect=yes` on `ttyCP0`, `NetworkManager` activated
     `Simple.Connect()` immediately (`AT+COPS=0`), timed out after `60 s` on
     the unprovisioned SIM (`MM Reject #2` / `GMM #7`), and re-started
     `Simple.Connect()` in the same second (`11:11:24`) with periodic
     `300 s` `autoconnect` re-arms indefinitely.
2. **`NetworkManager-dispatcher` cannot observe registration transitions (`measured` on `mb007`):**
   - On `network-manager 1.52.1-1`, `NetworkManager-dispatcher` only emits
     interface/connection lifecycle actions (`pre-up`, `up`, `pre-down`,
     `down`, `connectivity-change`, `dns-change`, `hostname`, etc.).
   - An empirical probe in `/etc/NetworkManager/dispatcher.d/` across
     `nmcli radio wwan off -> on -> mmcli --disable -> --enable -> off` logged
     **`0` dispatcher invocations** (`-- No entries --`). Because
     `nm-dispatcher` cannot observe `ModemManager` registration state while
     `ttyCP0` is unregistered/disconnected, the activation gate uses an
     event-driven system D-Bus watcher instead of forcing `nm-dispatcher`.

---

## 2. Bounded Implementation (`in-tree` in `tools/s10-modem/`)

1. **Idempotent one-shot boot enable ([`s10-modem-enable.py`](../../tools/s10-modem/s10-modem-enable.py), [`s10-modem-enable.service`](../../tools/s10-modem/s10-modem-enable.service)):**
   - `Type=oneshot`, `RemainAfterExit=yes`, `DefaultDependencies=no`,
     `WantedBy=multi-user.target` (`After=sysinit.target basic.target
     multi-user.target graphical.target ModemManager.service
     NetworkManager.service`), with no `Restart=`, no `.timer`, and no
     `Wants=s10modemd.service` (preserving `s10-cp-bringup.timer` deferral
     without creating a `multi-user.target` ordering cycle).
   - Subscribes to `org.freedesktop.ModemManager1` D-Bus signals
     (`InterfacesAdded`, `PropertiesChanged`, `StateChanged`) with a single
     bounded `35 s` cold-boot SIM-probe deadline (no periodic polling).
   - Calls `Modem.Enable(True)` **once** when `State == DISABLED (3)` and
     `Sim != "/"`, handling concurrent `NetworkManager` enable races cleanly.
     Acts as an immediate no-op when already enabled (`State >= ENABLING (5)`),
     PIN-locked (`State == 2`), or SIM-absent (`Sim == "/"` or timeout). Never
     activates data or calls `Simple.Connect()` / `+CGACT`.
2. **Non-autoconnect NM profile ([`s10-mobile.nmconnection`](../../tools/s10-modem/s10-mobile.nmconnection)):**
   - Installed at `/etc/NetworkManager/system-connections/s10-mobile.nmconnection`
     (`0600`) with `type=gsm`, `interface-name=ttyCP0`, `autoconnect=false`,
     and `gsm.auto-config=true` (no hardcoded APN).
3. **Registration-gated D-Bus watcher ([`s10-modem-autoconnect.py`](../../tools/s10-modem/s10-modem-autoconnect.py), [`s10-modem-autoconnect.service`](../../tools/s10-modem/s10-modem-autoconnect.service)):**
   - Listens purely to D-Bus signals (`org.freedesktop.ModemManager1` and
     `org.freedesktop.NetworkManager`) with zero polling timers.
   - Calls `NetworkManager.ActivateConnection()` for `s10-mobile` **only** when
     `Modem.State >= MM_MODEM_STATE_REGISTERED (8)`, `WwanEnabled == true`,
     and `ttyCP0` is available, with a single-attempt latch per registration
     session (`attempted_for_reg`) so even a failed activation cannot loop.
   - While unregistered (`State < 8`), makes zero activation attempts and calls
     `DeactivateConnection()` if `s10-mobile` was active.
4. **Unsolicited registration URCs ([`s10modemd.py`](../../tools/s10-modem/s10modemd.py)):**
   - Emits `\r\n+CREG: <stat>\r\n` (`dom=2`) and `\r\n+CGREG: <stat>\r\n` /
     `\r\n+CEREG: <stat>\r\n` (`dom=3`) via `AT.flush_reg()` when unsolicited
     `0x08/0x05` notifications change `reg_stat()`, deduplicating against
     `_last_reg_stat` and honoring `+CREG`/`+CGREG`/`+CEREG=0` suppression.
5. **Unit tests & installer ([`test-modem-auto.py`](../../tools/s10-modem/test-modem-auto.py), [`test-daemon.py`](../../tools/s10-modem/test-daemon.py), [`Makefile`](../../tools/s10-modem/Makefile)):**
   - `make -C tools/s10-modem check`: **`83/83 OK`** (`29` `test-daemon.py` +
     `20` `test-sms.py` + `20` `test-telephony-policy.py` + `8`
     `test-cp-boot.py` + `6` `test-modem-auto.py`, plus `py_compile` and
     `sh -n`).

---

## 3. Pre-Reboot Live Verification (`measured` on `mb007`, `7.3.8-gc24e4da98945`)

- Installed via `sudo make -C tools/s10-modem install` (`diff -u` empty across
  all installed scripts, systemd units, and `s10-mobile.nmconnection`),
  `systemd-analyze verify` clean (`0` warnings), `nmcli con show s10-mobile`
  confirmed `connection.interface-name: ttyCP0`, `connection.autoconnect: no`,
  `gsm.auto-config: yes`.
- `sudo systemctl start s10-modem-enable.service`: transitioned `Modem/0` from
  `disabled` to `enabled` (`power state: on`, `SIM/0` populated) with
  `s10-modem-enable: enabled /org/freedesktop/ModemManager1/Modem/0 (SIM present)`.
- `sudo systemctl restart s10-modem-enable.service`: immediate no-op
  (`s10-modem-enable: /org/freedesktop/ModemManager1/Modem/0 already enabled (state=6); no-op`).
- `sudo systemctl start s10-modem-autoconnect.service` + `sudo nmcli radio wwan on`:
  `ttyCP0` transitioned `unavailable -> disconnected`, `s10-mobile` stayed
  unactivated, `0` data-connect/attach attempts occurred, and a `10 s` idle
  window on `s10-modem-autoconnect` (`PID 30568`) measured **`0` CPU ticks**
  (`utime 16 -> 16`, `stime 4 -> 4`) and **`0` context switches** (`30 -> 30`).

---

## 4. Post-Reboot Cold-Boot & 10-Minute Soak Verification (`measured` on `mb007`, `7.3.8-gc24e4da98945`)

- **Cold boot (`boot_id=ec8bcf1b-e72b-4a22-9e0e-6da7130d34cc`, `debian-s10.conf`):**
  - `uname -r == 7.3.8-gc24e4da98945`, `tainted == 0`, `/sys/fs/pstore/` empty, `systemctl is-system-running == running`, `0` failed units (`system`, `debian@1000`, `user@10000`), `dmesg -l err,crit,alert,emerg` & `journalctl -b -p err..emerg` empty (`0` systemd ordering-cycle messages), `graphical.target` reached at `3.594 s` in userspace, `3` loader entries (`safemode.conf` md5 `51fb0408a791aa6c96e8a050e6105fbd`), `@DEFAULT_AUDIO_SINK@` `Volume: 0.53 [MUTED]`.
  - With **zero manual `mmcli` or `nmcli` calls**: `s10-modem-autoconnect.service` started at `3.601 s` (`active (running)`), `s10-cp-bringup.service` ran deferred behind `s10-cp-bringup.timer` (`+1.508 s`), `s10modemd` emitted `+S10SIM: 1`, `ModemManager` reprobed `Modem/1` (`state: disabled -> enabling -> enabled`, `power state: on`, `SIM/0` `active: yes`), `s10-modem-enable.service` finished (`status=0/SUCCESS`, `s10-modem-enable: enabled /org/freedesktop/ModemManager1/Modem/1 (SIM present)`), `rmnet0` was present, `ttyCP0` stayed `gsm disconnected` (`s10-mobile` not activated), and `0` `Simple.Connect` / `+CGACT` / `+CGATT=1` attempts occurred across `ModemManager`, `NetworkManager`, `s10-modem-enable`, `s10-modem-autoconnect`, and `/var/log/s10-modem/s10modemd.log`.
- **10-minute stability soak (`611.2 s`, `2026-12-28T13:26:45Z -> 13:36:56Z`):**
  - `wlp1s0` kept the default route continuously (`40/40` checks, `0` route hijacks onto `rmnet0`; `39/40` gateway ping, `38/40` external host ping).
  - `s10-modem-autoconnect.service` (`PID 6253`) recorded **`0` CPU ticks** (`utime 110 -> 110`, `stime 16 -> 16`), **`0` voluntary context switches** (`726 -> 726`), and **`0` nonvoluntary context switches** (`172 -> 172`).
  - `s10modemd.service` (`PID 6507`) recorded `25` CPU ticks (`utime 101 -> 119`, `stime 46 -> 53`), `+135` voluntary context switches (`1614 -> 1749`), and `9` passive CP unsolicited notification lines in `/var/log/s10-modem/s10modemd.log` (`07/01` signal updates and `0e/03` SAT proactive event; `0` AT commands).
  - `ModemManager`, `NetworkManager`, `s10-modem-enable`, and `s10-modem-autoconnect` emitted **`0` journal entries** during the soak; `Modem/1` stayed `state: enabled`, `power state: on`, `registration: idle`, `packet service state: detached`, and `ttyCP0` stayed `disconnected`.

---

## 5. Multi-Boot, `>= 2 h` Idle & Service-Restart Repeatability (`#567`, `measured` on `mb007`, `7.3.8-gc24e4da98945`)

Three consecutive cold boots into `debian-s10.conf` (`7.3.8-gc24e4da98945`,
unprovisioned SIM inserted, Wi-Fi connected throughout, zero manual
`mmcli`/`nmcli` calls), a `>= 2 h` idle soak, and live restarts of
`s10modemd.service` and `ModemManager.service` all met every `#567` invariant:

- **Boot #1 (`boot_id=ec8bcf1b-e72b-4a22-9e0e-6da7130d34cc`, booted `2026-12-28 13:01:11Z`):**
  - Cold boot + `611.2 s` soak recorded in Section 4 above.
  - **`>= 2 h` idle window (`13:26:45Z -> 15:28:16Z`, `2 h 01 m 31 s` measured; `2 h 27 m` since boot):** `s10-modem-autoconnect.service` (`PID 6253`) recorded **`0` CPU ticks drift** (`utime 110 -> 110`, `stime 16 -> 16`) and **`0` context switches** (`voluntary 726 -> 726`, `nonvoluntary 172 -> 172`); `ModemManager`, `NetworkManager`, `s10-modem-enable`, and `s10-modem-autoconnect` emitted **`0` journal entries**; `0` `Simple.Connect` / `+CGACT` / `+CGATT=1` entries occurred across the entire boot and `/var/log/s10-modem/s10modemd.log` (`14853 -> 14921`, `68` passive `07/01` signal notifications only); `wlp1s0` kept the default route with external host ping `4/4` (`0%` loss); `rmnet0` stayed `DOWN`; `ttyCP0` stayed `gsm disconnected`; `tainted=0`, `/sys/fs/pstore/` empty, `systemctl is-system-running == running`, `0` failed units, `dmesg -l err..emerg` & `journalctl -b -p err..emerg` empty.
  - **Live service restarts (`15:28:27Z` & `15:28:40Z`):**
    - `systemctl restart s10modemd.service`: `ModemManager` logged `[modem1] (s10) +S10SIM: 1 -> checking SIM swap without full reprobe`, `Modem/1` stayed `enabled` (`power state: on`, `SIM/0`, `registration: idle`), `ttyCP0` stayed `disconnected`, `0` attach attempts, `0` errors.
    - `systemctl restart ModemManager.service`: `ModemManager` probed `ttyCP0` and brought up `Modem/0` (`disabled -> enabling -> enabled`, `power state: on`, `SIM/0`, `registration: idle`, `packet service state: detached`), `ttyCP0` stayed `disconnected` (`s10-mobile` not activated), `s10-modem-enable.service` did not re-run (`NRestarts=0`, `ExecMainStatus=0`), `s10-modem-autoconnect` (`PID 6253`) handled D-Bus transitions cleanly (`utime 110 -> 215`, `stime 16 -> 26`, `voluntary 726 -> 974`, `nonvoluntary 172 -> 216`) and returned to **`0` drift** over a `15 s` settle, `journalctl -b -p err..emerg` remained empty, and `make -C tools/s10-modem check` passed **`83/83 OK`**.
- **Boot #2 (`boot_id=fdff559f-58a9-4e0c-b201-08d3d7e260fb`, booted `2026-12-28 15:30:53Z`):**
  - **Cold-boot invariants:** `uname -r == 7.3.8-gc24e4da98945`, `tainted == 0`, `/sys/fs/pstore/` empty, `systemctl is-system-running == running`, `0` failed units (`system`, `debian@1000`, `user@10000`), `dmesg -l err,crit,alert,emerg` & `journalctl -b -p err..emerg` empty (`0` systemd ordering-cycle messages), `graphical.target` reached at `3.647 s` in userspace, `3` loader entries (`safemode.conf` md5 `51fb0408a791aa6c96e8a050e6105fbd`, `debian-s10.conf` `617021b59879ae17ab770f72989d74bc`, `loader.conf` `d99dcde9b70c26e0a7ae28525cf562d7`, `ubootefi.var` `c9e9d904eae5f593dbe5621390ccee12`), `@DEFAULT_AUDIO_SINK@` `Volume: 0.53 [MUTED]`.
  - **Modem bring-up:** `s10-modem-autoconnect.service` started at `15:31:02Z`, `s10-cp-bringup.service` finished at `15:31:04Z`, `s10modemd.service` started at `15:31:06Z`, `+S10SIM: 1` reprobed `Modem/1` at `15:31:14Z`, and `s10-modem-enable.service` enabled `Modem/1` and exited `0` once at `15:31:18Z` (`NRestarts=0`, `ExecMainStatus=0`); `Modem/1` stayed `state: enabled`, `power state: on`, `SIM/0` `active: yes`, `registration: idle`, `packet service state: detached`, `rmnet0` `DOWN`, `ttyCP0` `gsm disconnected` (`s10-mobile` unactivated), `0` `Simple.Connect` / `+CGACT` / `+CGATT=1` entries across journals and `/var/log/s10-modem/s10modemd.log`, `make -C tools/s10-modem check` **`83/83 OK`**.
  - **`10 min` soak (`610.1 s`, `15:58:52Z -> 16:09:03Z`):** `wlp1s0` kept the default route (`42/42` checks, `0` flips to `rmnet0`; `42/42` gateway ping, `41/42` external host ping); `s10-modem-autoconnect.service` (`PID 6260`) recorded **`0` CPU ticks drift** (`utime 104 -> 104`, `stime 14 -> 14`) and **`0` context switches** (`voluntary 724 -> 724`, `nonvoluntary 150 -> 150`); `s10modemd.service` (`PID 6503`) recorded `20` CPU ticks (`utime 119 -> 133`, `stime 46 -> 52`, `voluntary 1688 -> 1809`, `nonvoluntary 131 -> 136`) and `1` passive `0e/03` SAT notification line (`15180 -> 15181`); `0` soak journal entries across `ModemManager`, `NetworkManager`, `s10-modem-enable`, and `s10-modem-autoconnect`; post-soak `tainted=0`, `/sys/fs/pstore/` empty, `0` failed units, `0` `err..emerg` logs.
- **Boot #3 (`boot_id=4189d4df-41c9-456b-86d5-9525983dd223`, booted `2026-12-28 16:12:08Z`):**
  - **Cold-boot invariants:** `uname -r == 7.3.8-gc24e4da98945`, `tainted == 0`, `/sys/fs/pstore/` empty, `systemctl is-system-running == running`, `0` failed units (`system`, `debian@1000`, `user@10000`), `dmesg -l err,crit,alert,emerg` & `journalctl -b -p err..emerg` empty (`0` systemd ordering-cycle messages), `graphical.target` reached at `3.445 s` in userspace (`46.638 s` total), `3` loader entries (`safemode.conf` md5 `51fb0408a791aa6c96e8a050e6105fbd`, `debian-s10.conf` `617021b59879ae17ab770f72989d74bc`, `pmos-s10-prod-c08cce262.conf` `2a916458013012642660872258d48794`, `loader.conf` `d99dcde9b70c26e0a7ae28525cf562d7`, `ubootefi.var` `c9e9d904eae5f593dbe5621390ccee12`), `@DEFAULT_AUDIO_SINK@` `Volume: 0.53 [MUTED]`.
  - **Modem bring-up:** `s10-modem-autoconnect.service` started at `16:12:16.849Z`, `s10-modem-enable.service` started at `16:12:16.852Z`, `s10-cp-bringup.service` finished at `16:12:19.416Z`, `s10modemd.service` started at `16:12:20.932Z`, `+S10SIM: 1` reprobed `Modem/1` at `16:12:29.209Z`, and `s10-modem-enable.service` enabled `Modem/1` (`16:12:33.058Z`) and exited `0` once at `16:12:33.128Z` (`NRestarts=0`, `ExecMainStatus=0`); `Modem/1` stayed `state: enabled`, `power state: on`, `SIM/0` `active: yes`, `registration: idle`, `packet service state: detached`, `rmnet0` `DOWN`, `ttyCP0` `gsm disconnected` (`s10-mobile` unactivated), `0` `Simple.Connect` / `+CGACT` / `+CGATT=1` entries across journals and `/var/log/s10-modem/s10modemd.log`, `make -C tools/s10-modem check` **`83/83 OK`**.
  - **`10 min` soak (`610.1 s`, `16:27:09Z -> 16:37:19Z`):** `wlp1s0` kept the default route (`42/42` checks, `0` flips to `rmnet0`; `38/42` gateway ping, `40/42` external host ping); `s10-modem-autoconnect.service` (`PID 6263`) recorded **`0` CPU ticks drift** (`utime 95 -> 95`, `stime 15 -> 15`) and **`0` context switches** (`voluntary 747 -> 747`, `nonvoluntary 101 -> 101`); `s10modemd.service` (`PID 6515`) recorded `19` CPU ticks (`utime 94 -> 107`, `stime 46 -> 52`, `voluntary 1428 -> 1548`, `nonvoluntary 176 -> 187`) and `1` passive `0e/03` SAT notification line (`15322 -> 15323`, `0` AT commands); `0` soak journal entries across `ModemManager`, `NetworkManager`, `s10-modem-enable`, and `s10-modem-autoconnect`; post-soak `tainted=0`, `/sys/fs/pstore/` empty, `0` failed units, `0` `err..emerg` logs.

---

## 6. Signal, Operator Selection, EMM Reject & Attach Fixes + Bare-CP Isolation (`#429`, `measured` on `mb007`, `7.3.8-gc24e4da98945`)

- **Userspace fixes ([`s10modemd.py`](../../tools/s10-modem/s10modemd.py), [`test-daemon.py`](../../tools/s10-modem/test-daemon.py)):**
  - Added LTE RSRP/RSRQ/RSSNR and GSM RSSI caching from `07/06` alongside `07/01` bar notifications and implemented `AT+CESQ=?` / `AT+CESQ` / `AT+CSQ`.
  - Fixed `08/02` PLMN selection to send the 8-byte `S5000AP` layout for `AT+COPS=0/1/?` (`COPS_ACT_TO_IPC` LTE `0x21`) and added startup `sync_plmn_auto()` so stale manual PLMN state is reset to `AUTO (0x02)` when NV state differs.
  - Wired `08/05` `dom=1` EMM state/cause and `dom=3` `fail_cause` rejects into `+CREG`/`+CGREG`/`+CEREG` status `3` (`denied`), and wired bounded `AT+CGDCONT=1` to `0d/14` LTE attach profile (`make -C tools/s10-modem check`: **`87/87 OK`**).
  - Live `mmcli -m 0` after cold boot on `7.3.8-gc24e4da98945`: `state: enabled`, `power state: on`, `registration: denied`, `packet service state: detached`, `rmnet0` `DOWN`.
- **Bare-CP SIPC & SIM isolation (`measured` on `mb007` with `s10modemd`, `ModemManager`, and `s10-modem-autoconnect` stopped):**
  - SIM/IMEI sanity (`05/0f`, `05/05`, `0a/02`, `0a/03`, `05/09`): active USIM AID present, `EF_IMSI` matches `0a/02` (`15` digits, matching `[REDACTED]` MCC/MNC), valid Luhn `IMEI` + `SV=01`, and `05/09` USIM AKA APDU path responds cleanly.
  - Over-the-air NAS behavior driven directly over raw `/dev/s10modem-evt` + `rfsd`: domestic non-EHPLMN GSM networks return `MM Reject #11` (`PLMN not allowed`), EHPLMN GSM returns `MM Reject #2` (`IMSI unknown in HLR`) and `GMM Reject #7` (`GPRS services not allowed`), LTE Band 20 returns `EMM Reject #15` (`No suitable cells in tracking area`), and LTE Band 1 toggles `st=7 <-> st=1` (`cause=0`, `0d/19 = 00 0a 00 00`).
  - Reproduces identically across tested `08/0a` RAT masks (`0x0b`, `0x08`, `0x01`, `0x02`), `08/08` service domains (`CS+PS` and `PS-only`), `0a/2d` `DeviceCapa`, `0d/1d` `MobileDataSetting`, `0d/14` LTE attach profile (`f[0x85]=2`), and `0d/03` `PsAttach`.

---

## 7. Not Measured (Blocked on Over-The-Air NAS Rejection)

- **Registration (`State >= 8`), bearer activation, IP assignment, cellular download, and `ping` over `rmnet0` are NOT measured:** per operator test the physical SIM works in another phone, while on `mb007` bare `S5000AP` over-the-air NAS registration is still rejected (`MM #2` / `GMM #7` on GSM, `EMM #15` on LTE Band 20, `st=7 <-> st=1 cause=0` on LTE Band 1). Untested low-level candidates if deeper CP-firmware tracing is pursued next include `ISSR2` `sys_rev`/`dev_type` in `drivers/misc/s10-cp-boot.c` (currently `0`) and remaining `/efs`/`/cpefs` vs `rfs-root` NV parity.
- Audio output (`@DEFAULT_AUDIO_SINK@`).
