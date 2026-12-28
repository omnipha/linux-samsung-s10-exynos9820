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

1. **[`tools/s10-modem/s10modemd.py`](../../tools/s10-modem/s10modemd.py)**
   (installed byte-identically at `/usr/local/lib/s10-modem/s10modemd.py`):
   - `Modem.on_ipc()` handles `(0x05, 0x01)` directly (clearing `attach_sent`,
     `sim_aid`, and `_sim_efs_ready` via `_reset_sim_ef_cache()` when `pin ==
     0x80`, and invalidating `sim_aid` / `_sim_efs_ready` on `None`/`0x80` ->
     present or PIN-state transitions while arming bounded readiness retries),
     and marks `sim_dirty = True` on other unsolicited `0x05/*` (`typ != 2`,
     excluding `0x08`/`0x09`) notifications (`05/07`, `05/0c`, `05/0f`, `05/10`,
     also clearing `sim_aid` / `_sim_efs_ready` on `05/0f`).
   - Added `Modem.sim_ef_ready()` to re-read `EF_ICCID` (`0x2FE2`) via the
     AID-aware `05/05` (`rsim_access`) / `05/0f` (`get_sim_aid`) path (`SW=9000`
     with non-empty payload), caching `_sim_efs_ready = True` so steady-state
     loops and routine `05/07` notifications perform zero redundant `05/0f` or
     `05/05` IPC calls.
   - `Modem.check_sim_change(at, force_emit=False)` re-queries `0x05/0x01` when
     dirty (with bounded `0.5 s` `sim_recheck_at` retries via
     `_active_loop_deadlines()`, adding zero wakeups when idle), waits up to
     the retry budget for both `imsi_ready()` and AID-aware `sim_ef_ready()` on
     `absent -> present` (`None`/`0x80` -> `pin == 0`) transitions, only checks
     `send_attach_profile()` when state-check/refresh runs, and emits
     `\r\n+S10SIM: <0|1>\r\n` via `AT.emit_sim_state()` on presence transitions
     (`absent <-> present`), delayed boot init (`None -> present`), or
     `s10modemd` startup when SIM state is known (`pin != 0x80` or `pin == 0x80`).
     PIN unlock (`0x01 -> 0x00`) keeps `sim_present == True`, invalidates stale
     AID/EF state, and emits nothing.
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
     (ignoring duplicate URCs while a reprobe or swap check is in flight and
     ignoring `+S10SIM: 0` when already `FAILED / SIM_MISSING` with `sim == NULL`):
     - When `sim != NULL` and `+S10SIM: 1` arrives, calls
       `mm_iface_modem_check_for_sim_swap()` (`s10_sim_swap_check_ready()`
       clearing `sim_event_pending`) so `ModemManager` verifies `ICCID`
       (`AT+CRSM`) and `IMSI` (`AT+CIMI`) and avoids a full modem reprobe unless
       `ICCID`/`IMSI` changed.
     - When `sim == NULL` and `+S10SIM: 1` arrives (e.g., `failed (sim-missing)`),
       or when `sim != NULL` and `+S10SIM: 0` arrives (SIM removed), calls
       `mm_iface_modem_process_sim_event()` as required by `ModemManager`.
3. **[`tools/s10-modem/test-daemon.py`](../../tools/s10-modem/test-daemon.py):**
   - Added `test_absent_to_present_transition_rereads_aid_and_ef_before_emit`,
     `test_direct_05_01_absent_to_present_and_05_0f_aid_invalidation`,
     `test_sim_hot_insert_and_eject_state_machine`,
     `test_sim_appears_after_initial_pin_none`, and `sim_recheck_at` deadline
     coverage.

---

## 3. Automated & Live Verification (`measured` on `mb007`)

- **Unit tests & plugin build (`measured` on `7.3.8-gc24e4da98945`):**
  - `make -C tools/s10-modem check`: **`76/76 OK`** (`28` `test-daemon.py` + `20`
    `test-sms.py` + `20` `test-telephony-policy.py` + `8` `test-cp-boot.py`,
    plus `py_compile` + `sh -n`).
  - `tools/s10-modem/build-mm-plugin.sh` against Debian `modemmanager`
    `1.24.0-1+deb13u1` (`-Wall -Wextra -Werror`) compiled cleanly (`0`
    warnings) and was installed to
    `/usr/lib/aarch64-linux-gnu/ModemManager/libmm-plugin-s10.so` alongside
    `sudo make -C tools/s10-modem install` (`diff -u` on `s10modemd.py` empty).
- **`ModemManager` swap check without full reprobe (`measured` on `mb007`, `7.3.8-gc24e4da98945`, no reboot):**
  - With `ModemManager` (`PID 27371`) running `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F` (`state: disabled`, `power state: low`, `SIM/0` populated), restarting `s10modemd.service` emitted `AT> +S10SIM: 1` (`1798459792.478`).
  - `ModemManager[27371]` logged `[modem0] (s10) +S10SIM: 1 -> checking SIM swap without full reprobe`, queried `AT+CRSM=176,12258,0,0,10` and `AT+CIMI`, kept `Modem/0` (`SIM/0` intact, `PID 27371` unchanged, `0` `gsd-wwan` `object_removed_cb` warnings), and avoided a full modem reprobe.
  - Confirmed `mmcli -m any --set-power-state-on` -> `--set-power-state-low` restored `state: disabled`, `power state: low` without enabling the modem or triggering attach/registration attempts.
- **Prior `s10modemd` restart from cold-state reprobe (`measured` on `mb007`, `7.3.8-g8574ae720285`, no reboot):**
  - `sudo systemctl restart s10modemd.service` (`0.299 s`) with `ModemManager` (`PID 11390`) running triggered `mm_iface_modem_process_sim_event()` and exposed `/org/freedesktop/ModemManager1/Modem/1 [Samsung] SM-G975F` with `SIM/1` `active: yes` (`IMSI=[REDACTED]`) in **`3.480 s`** (`<= 10 s`) without restarting `ModemManager`.
- **`>= 10 min` live stability watch (`measured` on `mb007`, `7.3.8-gc24e4da98945`, `SIM` inserted, `state: disabled`, `power state: low`):**
  - Window: `2026-12-28T12:10:10Z -> 12:20:28Z` (**`618 s`**), `s10modemd` `PID 27416` (`/dev/s10modem-evt` open on fd `8`), `ModemManager` `PID 27371`.
  - **`s10modemd` deltas:** **`23` CPU ticks** (`utime 20 -> 38`, `stime 6 -> 11`; `0.23 s` CPU / `~0.037%`), **`+126` `voluntary_ctxt_switches`** (`96 -> 222`), `+8` `nonvoluntary_ctxt_switches` (`30 -> 38`).
  - **Spurious events & warnings:** **`0`** new lines in `/var/log/s10-modem/s10modemd.log` (`14153 -> 14153`), **`0`** `ModemManager` log entries during the `618 s` window, **`0`** `couldn't load SIM identifier` / `could not load SIM identifier` warnings, and **`0`** attach/registration attempts.
  - **Post-soak `mmcli` & invariants:** `mmcli -m any` remains `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F` (`state: disabled`, `power state: low`, `primary sim path: /org/freedesktop/ModemManager1/SIM/0`); `mmcli -i any` remains populated (`active: yes`, `imsi: [REDACTED]`, `iccid: [REDACTED]`, `operator id: [REDACTED]`); `uname -r == 7.3.8-gc24e4da98945`, `/proc/sys/kernel/tainted == 0`, `/sys/fs/pstore/` empty, `systemctl is-system-running == running`, `0` failed units, `dmesg -l err,crit,alert,emerg` & `journalctl -b -p err..emerg` empty, `wlp1s0` connected (`MINDSTORMS`), `ttyCP0` `gsm` `unavailable`, `@DEFAULT_AUDIO_SINK@` `Volume: 0.53 [MUTED]`, `LoaderEntryDefault == debian-s10.conf`, `safemode.conf` md5 `51fb0408a791aa6c96e8a050e6105fbd`.

---

## 4. Remaining Physical Verification (Owner-Measured)

Physical tray ejection is not available remotely and remains an owner-measured step:

1. With `mb007` booted and `s10modemd.service` + `ModemManager.service` running (`mmcli -m any` showing `SIM/0` populated), eject the physical SIM tray without rebooting or restarting either daemon.
   - Expected: `s10modemd` receives `05/xx` / `05/01 pin=0x80`, emits `+S10SIM: 0`, and `mm-plugin-s10` calls `mm_iface_modem_process_sim_event()` so `mmcli -m any` moves to `failed (sim-missing)` with `SIM` unavailable.
2. Re-insert the physical SIM tray while the system stays running.
   - Expected: `s10modemd` wakes via `/dev/s10modem-evt` on `05/xx`, clears stale `sim_aid`, re-reads `05/0f` + `05/05` `EF_ICCID` and `IMSI`, emits `+S10SIM: 1`, and `mm-plugin-s10` calls `mm_iface_modem_process_sim_event()` so `mmcli -m any` + `mmcli -i any` repopulate within `<= 30 s` without restarting `ModemManager` or rebooting.
   - If a cellular data connection was active beforehand (requires a provisioned SIM per `#429`), verify NetworkManager re-establishes data automatically.
3. Also not measured here: audio output (`@DEFAULT_AUDIO_SINK@` remained `[MUTED]`).
