# `beyond2lte`: Retry-Storm-Free Automatic Modem Bring-Up (`#429`)

Automatic modem enable and registration-gated `NetworkManager` `gsm` profile
activation without retry loops on unprovisioned SIMs, for
[omnipha/linux-samsung-s10-exynos9820#429](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/429)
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

## 5. Not Measured (Blocked on Provisioned SIM)

- **Bearer activation, IP assignment, cellular download, and `ping` over
  `rmnet0` are NOT measured** because the inserted physical SIM is not
  provisioned on the operator network (network-side **3GPP MM Reject `#2`
  `IMSI unknown in HLR`** and **GMM Reject `#7` `GPRS services not allowed`**;
  only the owner can provision an active SIM so registration reaches
  `State >= 8`).
- Audio output (`@DEFAULT_AUDIO_SINK@` remained `[MUTED]`).
