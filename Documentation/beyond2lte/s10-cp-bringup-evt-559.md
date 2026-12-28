# `beyond2lte`: Restore `/dev/s10modem-evt` and Preserve Active SBD Link on `s10-cp-bringup` Restart (Issue #559)

Fix for [`s10-cp-bringup`](../../tools/s10-modem/s10-cp-bringup.sh),
[`cp_boot.py`](../../tools/s10-modem/cp_boot.py),
[`boot-link.sh`](../../tools/s10-modem/boot-link.sh), and
[`s10modemd.py`](../../tools/s10-modem/s10modemd.py) for
[omnipha/linux-samsung-s10-exynos9820#559](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/559)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-gc24e4da98945`,
Debian trixie + `keel`/`deck`/`rudder`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured` / `in-tree`)

During `#557` module unload/reload testing (`rmmod s10_modem_tty s10_cp_boot`
followed by `modprobe s10-cp-boot` while the Shannon CP remained powered),
`s10modemd.service` (PID `9774`) was observed burning **~29% CPU**:

- **`s10modemd` baseline (`PID 9774`, ~10 min uptime):** `17,509` CPU ticks
  (`175.09 s` CPU; `2m32.341s` at `8 min`), `119,785` `voluntary_ctxt_switches`,
  and `7,285` `nonvoluntary_ctxt_switches`.
- **Missing event device:** `/dev/s10modem-evt` was absent (`/proc/9774/fd`
  lacked `/dev/s10modem-evt`), forcing `s10modemd.py` into its `evt is None`
  `5 ms` `select()` / `2 ms` `wait_evt()` polling fallback.
- **Root cause (`in-tree` + `/var/log/s10-modem/s10-cp-bringup.log`):**
  1. `s10cp_exit()` in `drivers/misc/s10-cp-boot.c` frees `evt_irq` and
     deregisters `/dev/s10modem-evt`, and `s10cp_init()` does not re-enable
     `irq_on` until userspace requests it.
  2. When `s10-cp-bringup` restarted with the CP powered (`mbox=00000020`,
     live SHM magic `(0xAA, 1)` at `0xb200000`, `s10cp/mbox = 00000083
     00010000 00000023`) and `s10_modem_tty` unloaded, `s10-cp-bringup.sh`
     ran `cp_boot.py sbd`, which waited 10 s for `ISSR1 == 0x000000c1` and
     raised `TimeoutError: timeout waiting for ISSR1=0x000000c1; last=(131, 0, 32)`
     without ever writing `irq_on`.
  3. `s10-cp-bringup.sh` ignored exit codes from `boot2.sh`, `cp_boot.py`, and
     `modprobe s10-modem-tty`, exiting `0` without `/dev/s10modem-evt`; when
     `s10_modem_tty` was already loaded, it also skipped `irq_on` completely.
  4. `boot-link.sh` shared the same blind `ISSR1=000000c1` / `initsbd` loop in
     its `CP already running` branch, and `s10modemd.py` did not log whether
     `/dev/s10modem-evt` was open at startup.

---

## 2. Implementation (`in-tree`)

1. **[`tools/s10-modem/cp_boot.py`](../../tools/s10-modem/cp_boot.py):**
   - Added `SBD_MAGIC = struct.pack('<2I', 0xAA, 1)`, `sbd_initialized(shm_fd)`,
     and `ensure_irq_on(dbg=DBG, evt_path='/dev/s10modem-evt')`.
   - Updated `run_sbd()` to check `sbd_initialized(shm_fd)` first: when SBD
     magic `(0xAA, 1)` is already active in SHM, it skips `wait_issr1(0xc1)`
     and `initsbd` (preserving active rings) and ensures `/dev/s10modem-evt`
     via `ensure_irq_on()`.
   - Added `irq-on` CLI subcommand (`--evt-path` optional) so `s10-cp-bringup`
     can restore `/dev/s10modem-evt` even when `s10_modem_tty` is already loaded.
2. **[`tools/s10-modem/s10-cp-bringup.sh`](../../tools/s10-modem/s10-cp-bringup.sh):**
   - Checked and propagated non-zero exit codes from `modprobe s10-cp-boot`,
     `boot2.sh`, `cp_boot.py`, and `modprobe s10-modem-tty`.
   - Invoked `cp_boot.py irq-on` when `s10_modem_tty` is already loaded so
     reloading `s10-cp-boot` alone still restores `/dev/s10modem-evt`.
3. **[`tools/s10-modem/boot-link.sh`](../../tools/s10-modem/boot-link.sh):**
   - Replaced the blind `ISSR1=000000c1` / `initsbd` loop in the `CP already
     running` branch with `cp_boot.py sbd`.
4. **[`tools/s10-modem/s10modemd.py`](../../tools/s10-modem/s10modemd.py):**
   - Logged `'evt ok'` vs `'evt missing (polling fallback)'` on startup in
     `main()`.
5. **[`tools/s10-modem/test-cp-boot.py`](../../tools/s10-modem/test-cp-boot.py):**
   - Added `test_run_sbd_skips_reinit_and_arms_irq_when_magic_present` and
     `test_ensure_irq_on_noop_when_evt_exists_and_writes_when_missing`.

Installed files (`/usr/local/lib/s10-modem/{cp_boot.py,s10modemd.py}`,
`/usr/local/bin/s10-cp-bringup`) are byte-identical to the repository
(`diff -u` empty).

---

## 3. Verification on `mb007` (`measured` on `7.3.8-gc24e4da98945`)

- **Unit tests:** `make -C tools/s10-modem check`: **`72/72 OK`**
  (`24` `test-daemon.py` + `20` `test-sms.py` + `20` `test-telephony-policy.py`
  + `8` `test-cp-boot.py`, plus `py_compile` + `sh -n`).
- **Live Scenario 1 (`rmmod s10_modem_tty s10_cp_boot`, `modprobe s10-cp-boot`,
  `systemctl start s10-cp-bringup.service`):**
  - `s10-cp-bringup.log`: `sbd: link already active (magic ok), skipping
    initsbd` -> `sbd: enabled /dev/s10modem-evt via irq_on` ->
    `s10cp: CP mailbox irq 181 enabled, /dev/s10modem-evt`.
  - `/dev/s10modem-evt`, `/dev/s10modem-{at0,at1,net0}`, and `/dev/ttyCP{0,1}`
    created cleanly.
- **Live Scenario 2 (`rmmod s10_cp_boot` with `s10_modem_tty` still loaded,
  `modprobe s10-cp-boot`, `systemctl start s10-cp-bringup.service`):**
  - Confirmed `/dev/s10modem-evt` absent before bringup, then recreated via
    `sbd: enabled /dev/s10modem-evt via irq_on` -> `CP mailbox irq 181 enabled`.
- **Live `s10modemd` (`MainPID=13544`) & `ModemManager`:**
  - `/proc/13544/fd/8 -> /dev/s10modem-evt` open; `s10modemd.log` logged
    `s10modemd start evt ok`.
  - `60.0 s` idle window on `PID 13544`: **`3` CPU ticks** (`0.03 s` / `60 s`),
    **`16` `voluntary_ctxt_switches`**, `1` `nonvoluntary_ctxt_switches`
    (down from `17,509` CPU ticks / `119,785` voluntary context switches in
    ~10 min at ~29% CPU).
  - `ModemManager` detected `/org/freedesktop/ModemManager1/Modem/0 [Samsung]
    SM-G975F` (`SIM/0`, `state: disabled`, `power state: on`) within `6 s`.
- **System invariants:** `/proc/sys/kernel/tainted == 0`, `/sys/fs/pstore/`
  empty, `systemctl is-system-running == running`, `0` failed units,
  `dmesg -l err,crit,alert,emerg` and `journalctl -b -p err..emerg` empty,
  `@DEFAULT_AUDIO_SINK@` `Volume: 0.53 [MUTED]`.

---

## 4. Not Measured

- Cold CP boot path in `s10-cp-bringup.sh` after this edit (unchanged logic
  gated on `sbd_initialized(shm_fd) == False`, verified by existing
  `test_run_sbd_sequence_writes_ctrl_clear_and_magic` and
  `test_run_boot2_sequence` unit tests).
- Standalone `boot-link.sh` execution on device (`sh -n` syntax checked).
