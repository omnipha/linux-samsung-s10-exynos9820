# `beyond2lte`: ModemManager Low-Power State (`AT+CFUN=4`) & AT Fixes (Issue #561)

Fix for [`tools/s10-modem/mm-plugin-s10.c`](../../tools/s10-modem/mm-plugin-s10.c)
and [`tools/s10-modem/s10modemd.py`](../../tools/s10-modem/s10modemd.py) for
[omnipha/linux-samsung-s10-exynos9820#561](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/561)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-gc24e4da98945`,
Debian trixie + `ModemManager` `1.24.0-1+deb13u1`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured` / `in-tree`)

1. **Missing `MMIfaceModem` power-state hooks (`in-tree` + `measured`):**
   - `mm-plugin-s10.c` inherited `MMBroadbandModem` without overriding
     `modem_power_down` or `modem_power_up`. In `MMBroadbandModem`,
     `modem_power_down` is `NULL` and `modem_power_up` sends `+CFUN=1`
     fire-and-forget without awaiting completion.
   - Even with `nmcli radio wwan` `disabled` and `mmcli -m 0` reporting
     `state: disabled`, the modem stayed at `power state: on`.
   - `sudo mmcli -m 0 --set-power-state-low` failed with
     `GDBus.Error:org.freedesktop.ModemManager1.Error.Core.Unsupported:
     Unsupported: Requested power transition is not supported by this modem`,
     and disabling the modem logged `<wrn> [modem0] failed setting power state
     'low': Requested power transition is not supported by this modem`.
2. **Idempotent `AT+CFUN=4` timeout & `+CRSM=` error code (`measured` on `/dev/ttyCP0` + `in-tree`):**
   - On `/dev/ttyCP0` (`ModemManager` stopped), `AT+CFUN=4` (`1 -> 4`)
     completed in `52.5 ms` (`+CFUN: 4`, `+CPIN: READY`, `+CREG: 0,0`,
     `+CEREG: 0,0`) and `AT+CFUN=1` (`4 -> 1`) completed in `11.4 ms`.
     However, repeating `AT+CFUN=4` when the CP was already in radio-off state
     `0x01` blocked for **`1022.7 ms`** because `s10modemd.py` waited `1.0 s`
     for a `(0x01, 0x07, 3)` notification without tracking live `pwr_state`.
   - `s10modemd.py` checked `c in ('+CCID', '+ICCID', '+CRSM')` on the full AT
     string, so `AT+CRSM=176,12258,0,0,10` fell through to bare `ERROR`
     (`Unknown error` in `ModemManager`) instead of `+CME ERROR: 4`
     (`Operation not supported`).

---

## 2. Implementation (`in-tree`)

1. **[`tools/s10-modem/mm-plugin-s10.c`](../../tools/s10-modem/mm-plugin-s10.c):**
   - Implemented `modem_power_set()`, `modem_power_up()` (`+CFUN=1`),
     `modem_power_down()` (`+CFUN=4`, disabling CP RF via `IPC 01.07.01 01 00`
     while keeping SIM access active), and `modem_power_cmd_finish()`, wired
     in `modem_iface_init()`.
2. **[`tools/s10-modem/s10modemd.py`](../../tools/s10-modem/s10modemd.py)**
   (installed byte-identically at `/usr/local/lib/s10-modem/s10modemd.py`):
   - Tracked `self.pwr_state` from `(0x01, 0x07, 3)` notifications in
     `Modem.on_ipc()` and skipped redundant IPC / `1.0 s` waits in
     `Modem.set_radio()` when `self.pwr_state == pay[0]`.
   - Matched `c.split('=', 1)[0].rstrip('?') in ('+CCID', '+ICCID', '+CRSM')`
     so `AT+CRSM=...` returns `+CME ERROR: 4` (`Operation not supported`), and
     parsed `AT+CFUN=` with `self._parse_int()`.
3. **[`tools/s10-modem/test-daemon.py`](../../tools/s10-modem/test-daemon.py):**
   - Extended `test_set_radio_stops_waiting_on_pwr_noti_and_supports_no_wait`
     with `4` (`0x01`) transition and idempotent skip coverage, and added
     `test_cfun_and_crsm_unsupported_at_handlers`.

---

## 3. Verification on `mb007` (`measured` on `7.3.8-gc24e4da98945`)

- **Unit tests & plugin build:**
  - `make -C tools/s10-modem check`: **`73/73 OK`** (`25` `test-daemon.py` +
    `20` `test-sms.py` + `20` `test-telephony-policy.py` + `8`
    `test-cp-boot.py`, plus `py_compile` + `sh -n`).
  - `tools/s10-modem/build-mm-plugin.sh` compiled `libmm-plugin-s10.so`
    cleanly (`-Wall -Wextra -Werror`) against Debian `modemmanager`
    `1.24.0-1+deb13u1`, installed to
    `/usr/lib/aarch64-linux-gnu/ModemManager/libmm-plugin-s10.so`.
- **Live `ModemManager` & `NetworkManager` transitions (`PID 22369` `s10modemd`,
  `PID 22374` `ModemManager`):**
  - `mmcli -m any --set-power-state-low` (`disabled`, `on -> low`):
    succeeded (`state: disabled`, `power state: low`), `IPC noti 01/07 t3 01`
    in `50 ms` (`1798455962.503 -> 1798455962.553`).
  - `mmcli -m any --enable` (`low -> on`): succeeded (`state: enabled`,
    `power state: on`, `registration: idle`), `IPC noti 01/07 t3 02` in
    `3 ms` (`1798455964.572 -> 1798455964.575`).
  - `mmcli -m any --set-power-state-low` (`enabled -> disabled`, `on -> low`):
    succeeded (`state: disabled`, `power state: low`), `IPC noti 01/07 t3 01`
    in `49 ms` (`1798455968.071 -> 1798455968.120`).
  - `mmcli -m any --set-power-state-on` (`disabled`, `low -> on`): succeeded
    (`state: disabled`, `power state: on`), `IPC noti 01/07 t3 02` in `4 ms`.
  - `nmcli radio wwan on` -> `state: enabled`, `power state: on`;
    `nmcli radio wwan off` -> `state: disabled`, `power state: low`
    (`IPC noti 01/07 t3 01` in `49 ms`).
  - Repeat `mmcli -m any --set-power-state-low` while already `low`: succeeded
    cleanly (`state: disabled`, `power state: low`, `SIM/0`).
  - `journalctl -u ModemManager` recorded **`0`** `failed setting power state`
    warnings, and `AT+CRSM=176,12258,0,0,10` reported `Operation not
    supported` instead of `Unknown error`.
- **Idle & system invariants (`PID 22369`):**
  - `/proc/22369/fd/8 -> /dev/s10modem-evt` open; `60.0 s` idle window in
    `power state: low`: **`2` CPU ticks** (`utime 121 -> 122`, `stime 40 -> 41`),
    **`16` `voluntary_ctxt_switches`**, `3` `nonvoluntary_ctxt_switches`.
  - `uname -r == 7.3.8-gc24e4da98945`, `/proc/sys/kernel/tainted == 0`,
    `/sys/fs/pstore/` empty, `systemctl is-system-running == running`, `0`
    failed units, `dmesg -l err,crit,alert,emerg` empty, `s10-bt-health`
    `healthy`, `@DEFAULT_AUDIO_SINK@` `Volume: 0.53 [MUTED]`.

---

## 4. Not Measured

- Power-off transition (`mmcli --set-power-state-off`, `modem_power_off` left
  unimplemented as AT cannot remove Shannon CP rail power while keeping the
  AT/IPC bridge alive).
- Cellular data/call operation on a provisioned SIM (`#429` / `#419`) or
  audio output (`@DEFAULT_AUDIO_SINK@` remained `[MUTED]`).
