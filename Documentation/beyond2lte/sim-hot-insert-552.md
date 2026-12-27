# `beyond2lte`: SIM Presence Detection & Hot-Swap Reprobe (`#552`)

Runtime SIM presence detection and ModemManager hot-swap reprobe without
restarting `ModemManager` or rebooting, for
[omnipha/linux-samsung-s10-exynos9820#552](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/552)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-g8574ae720285`,
Debian trixie + `ModemManager` `1.24.0-1+deb13u1`).

All subscriber/equipment identifiers (`IMSI`, `ICCID`, `IMEI`, operator IDs,
phone numbers, APN names/credentials) are omitted or marked `[REDACTED]`.

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured`)

On `7.3.8-g8574ae720285` (`boot_id=5d7a0deb-edc5-4a35-8f19-3ee6d2f68ddd`):

1. At boot (`11:45:33`), `s10modemd` queried `0x05/0x01` (`SEC_PIN_STATUS`)
   before the CP finished initializing the SIM (`pin None`), so `ModemManager`'s
   `AT+CPIN?` probe at `11:45:36` received `+CME ERROR: 10` (`SIM not
   inserted`) and put `modem0` into `failed (sim-missing)`. When the CP
   finished SIM init `~5.4 s` later (`11:45:42`, emitting `05/0c`, `05/10`,
   `05/07` notifications), `s10modemd` did not re-query `0x05/0x01` or emit any
   AT URC, and `ModemManager` never re-probed.
2. Restarting `s10modemd.service` (`12:04:15`, `pin 0`) left `ModemManager`
   (`PID 6164`) stuck in `failed (sim-missing)` until `ModemManager.service`
   itself was restarted (`12:09:51`).

---

## 2. Implementation (`in-tree`)

1. **[`tools/s10-modem/s10modemd.py`](../../tools/s10-modem/s10modemd.py):**
   - `Modem.on_ipc()` handles `(0x05, 0x01)` directly (resetting
     `attach_sent = False` when `pin == 0x80`) and marks `sim_dirty = True`
     on other unsolicited `0x05/*` (`typ != 2`, excluding `0x08`/`0x09`)
     notifications (`05/07`, `05/0c`, `05/10`, etc.).
   - `Modem.check_sim_change(at, force_emit=False)` re-queries `0x05/0x01` when
     dirty (with bounded `0.5 s` `sim_recheck_at` retries via
     `_active_loop_deadlines()`, adding zero wakeups when idle), waits up to
     the retry budget for `imsi_ready()` when `pin == 0`, sends the attach
     profile when ready, and emits `\r\n+S10SIM: <0|1>\r\n` via
     `AT.emit_sim_state()` on presence transitions (`absent <-> present`),
     delayed boot init (`None -> present`), or `s10modemd` startup when SIM
     state is already known (`pin != 0x80` or `pin == 0x80`). PIN unlock
     (`0x01 -> 0x00`) keeps `sim_present == True` and emits nothing.
   - `main()` calls `m.check_sim_change(at, force_emit=True)` at startup and
     `m.check_sim_change(at)` after every `m.pump()` and `30 s`
     `m.refresh_dynamic()`.
2. **[`tools/s10-modem/mm-plugin-s10.c`](../../tools/s10-modem/mm-plugin-s10.c):**
   - Enabled `MM_IFACE_MODEM_SIM_HOT_SWAP_SUPPORTED, TRUE` in `create_modem()`
     and implemented `MMIfaceModem::setup_sim_hot_swap`,
     `setup_sim_hot_swap_finish`, and `cleanup_sim_hot_swap` using
     `mm_broadband_modem_sim_hot_swap_ports_context_init()` / `_reset()` so
     `/dev/ttyCP0` remains open for URCs even in `failed (sim-missing)`.
   - `s10_sim_unsolicited_handler()` parses `\r\n+S10SIM:\s*([0-1])\r\n`
     (ignoring duplicate URCs while a reprobe is in flight and ignoring
     `+S10SIM: 0` when already `FAILED / SIM_MISSING`) and triggers
     `mm_iface_modem_process_sim_event()` so `ModemManager` reprobes cleanly
     without restarting `ModemManager.service`.
3. **[`tools/s10-modem/test-daemon.py`](../../tools/s10-modem/test-daemon.py):**
   - Added `test_sim_hot_insert_and_eject_state_machine` and extended
     `test_loop_select_timeout_deadline_and_no_evt_fallback` for
     `sim_recheck_at`.

---

## 3. Automated & Live Verification (`measured` on `mb007`)

- **Unit tests & plugin build (`measured`):**
  - `make -C tools/s10-modem check`: **`67/67 OK`** (`21` `test-daemon.py` + `20`
    `test-sms.py` + `20` `test-telephony-policy.py` + `6` `test-cp-boot.py`,
    plus `py_compile` + `sh -n`).
  - `tools/s10-modem/build-mm-plugin.sh` against Debian `modemmanager`
    `1.24.0-1+deb13u1` (`-Wall -Wextra -Werror`) compiled cleanly (`0`
    warnings) and was installed to
    `/usr/lib/aarch64-linux-gnu/ModemManager/libmm-plugin-s10.so` alongside
    `sudo make -C tools/s10-modem install`.
- **`systemctl restart s10modemd.service` without restarting `ModemManager` (`measured` on `mb007`, `7.3.8-g8574ae720285`):**
  - Initial `ModemManager` (`PID 11390`) state: `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`, `SIM/0` `active: yes`, `IMSI=[REDACTED]`.
  - Ran `sudo systemctl restart s10modemd.service` (completed in `0.299 s`):
    - `ModemManager[11390]` logged `[modem0] (s10) +S10SIM: 1 -> reprobing modem for SIM change`.
    - `ModemManager` (`PID 11390` unchanged) created `/org/freedesktop/ModemManager1/Modem/1 [Samsung] SM-G975F` with `/org/freedesktop/ModemManager1/SIM/1` `active: yes` (`state: disabled`, `power state: on`, `ttyCP0`, `rmnet0`) in **`3.480 s`** (`<= 10 s` target).
- **`60 s` idle CPU/wakeup check (`#518` regression check, `s10modemd` `PID 11446`):**
  - `60.0 s` idle window: **`4` CPU ticks**, **`16` `voluntary_ctxt_switches`** (`mmcli -L` `/org/freedesktop/ModemManager1/Modem/1 [Samsung] SM-G975F`, `nmcli d` `ttyCP0 gsm unavailable`).

---

## 4. Not Measured (Pending Physical Tray Test)

- Physical tray ejection and re-insertion while the system runs (owner-assisted
  tray swap in `#552` Done-when #3), including automatic re-establishment of an
  active cellular data connection across eject/re-insert.
- Audio output (`@DEFAULT_AUDIO_SINK@` remained `[MUTED]`).
