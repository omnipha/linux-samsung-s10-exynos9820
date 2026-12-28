# `beyond2lte`: `s10-cp-boot` NULL-Deref Fix & `s10modemd` `request`/`trace` Fix (Issue #557)

Kernel debugfs mapping safety fix in `drivers/misc/s10-cp-boot.c` and modem IPC
request/trace fixes in `tools/s10-modem/s10modemd.py` for
[omnipha/linux-samsung-s10-exynos9820#557](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/557)
(exposed during [`#429`](mobile-data-429.md) investigation on unit `mb007`,
Galaxy S10+ `SM-G975F`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Causes (`in-tree` / `measured` on `7.3.8-g8574ae720285`)

1. **`drivers/misc/s10-cp-boot.c` NULL dereference & `spare` unmap omission:**
   - `shm_write()`, `shm_read()`, `spare_write()`, and `spare_read()` passed
     `shm` / `spare` by value (`NULL` after a fresh `modprobe s10-cp-boot`)
     into `cp_io_write()` / `cp_io_read()` before `ensure_maps()` ran, causing a
     kernel NULL pointer dereference `Oops` whenever `/sys/kernel/debug/s10cp/shm`
     or `/sys/kernel/debug/s10cp/spare` was accessed before `s10cp/ctl` or
     `s10cp/mbox`.
   - `s10cp_exit()` unmapped `shm`, `pmu`, `mbox`, and `cfg`, omitting
     `if (spare) iounmap(spare);` and pointer resets.
2. **`tools/s10-modem/s10modemd.py` `request()` matching & `AT+S10IPC=` trace slicing:**
   - `Modem.request()` returned the first `typ == 2` response keyed by `seq`
     without verifying `(main, sub)` (or `0x80` `GEN_PHONE_RES` target
     `(pl[0], pl[1])`) and treated any `0x80` (`GEN_PHONE_RES`) response as `b''`
     without checking `pl[3:5] == 0x00 0x80` (`OK`) vs error codes.
   - `AT+S10IPC=` sliced `m.trace[n0:]` with `n0 = len(m.trace)`, returning `[]`
     once the `200`-entry `m.trace` ring buffer reached capacity (`del self.trace[:-200]`).

---

## 2. Implementation (`in-tree`)

1. **[`drivers/misc/s10-cp-boot.c`](../../drivers/misc/s10-cp-boot.c):**
   - Updated `cp_io_write()` and `cp_io_read()` to take `void __iomem **basep`,
     call `ensure_maps()` first, then read `base = *basep` (returning `-ENODEV`
     if still `NULL`).
   - Updated `shm_write()`, `shm_read()`, `spare_write()`, and `spare_read()`
     to pass `&shm` and `&spare`.
   - Added `if (spare) iounmap(spare);` and `shm = pmu = mbox = cfg = spare = NULL;`
     to `s10cp_exit()`.
2. **[`tools/s10-modem/s10modemd.py`](../../tools/s10-modem/s10modemd.py)**
   (installed byte-identically at `/usr/local/lib/s10-modem/s10modemd.py`,
   `diff -u` empty):
   - Added monotonic `self.trace_seq` incremented on every `on_ipc()` frame and
     `Modem._trace_since(seq0)` used by `AT+S10IPC=` even when `len(m.trace) == 200`.
   - Added `Modem._resp_matches()`, `Modem._gen_res_ok()` (`len(pl) >= 5 and pl[3] == 0x00 and pl[4] == 0x80`),
     and `raw=False` parameter in `Modem.request()` so `raw=True` returns
     `(m, s, pl)` for `AT+S10IPC=` (`+S10IPC: ok (80/01 ...)` vs
     `+S10IPC: error (80/01 ...)`), while normal IPC callers receive `b''` on
     `0x8000` `GEN_PHONE_RES` and `None` on non-`0x8000` errors.
3. **[`tools/s10-modem/test-daemon.py`](../../tools/s10-modem/test-daemon.py):**
   - Added `test_request_matches_main_sub_and_gen_phone_res` and
     `test_s10ipc_trace_slice_and_gen_phone_res_when_ring_full`.

---

## 3. Verification on `mb007` (`measured` on `7.3.8-gc24e4da98945`)

### 3.1 Unit tests & kernel boot invariants (`debian-s10-test.conf` -> promoted to `debian-s10.conf`)

- `make -C tools/s10-modem check`: **`70/70 OK`** (`24` `test-daemon.py` + `20`
  `test-sms.py` + `20` `test-telephony-policy.py` + `6` `test-cp-boot.py`, plus
  `py_compile` + `sh -n`).
- Booted `uname -r == 7.3.8-gc24e4da98945` (`boot_id=50ea070b-f8f3-4cc8-a20a-5fab119f627a`):
  - `/proc/sys/kernel/tainted == 0`, `/sys/fs/pstore/` empty,
    `systemctl is-system-running == running`, `0` failed units (`system`,
    `debian@1000`, `user@10000`), `dmesg -l err,crit,alert,emerg` and
    `journalctl -b -p err..emerg` empty.
  - `debian-s10-boot-health-gate --dry-run --no-reboot`: `last_result=healthy`
    (`consecutive_unhealthy=0/5`); `s10-bt-health`: `status=healthy`;
    `debian-s10-gpu-probe`: `STATUS=PASS` (`Mali-G76 (Panfrost)`, `5.886 ms`);
    `@DEFAULT_AUDIO_SINK@`: `Volume: 0.53 [MUTED]`; `mmcli -L`:
    `/org/freedesktop/ModemManager1/Modem/1 [Samsung] SM-G975F`.

### 3.2 Live `s10-cp-boot` debugfs & unload/reload test

With `ModemManager.service`, `s10modemd.service`, and `s10-cp-bringup.service`
stopped and `rmmod s10_modem_tty s10_cp_boot`:

1. Fresh `modprobe s10-cp-boot` -> read `16` bytes from
   `/sys/kernel/debug/s10cp/shm` **before** any `mbox`/`ctl`/`spare` access:
   succeeded (`00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00`), `rmmod s10_cp_boot` clean.
2. Fresh `modprobe s10-cp-boot` -> read `16` bytes from
   `/sys/kernel/debug/s10cp/spare` **before** any `mbox`/`ctl`/`shm` access:
   succeeded (`00 01 00 50 00 20 00 00 00 00 10 50 00 00 00 00`), `rmmod s10_cp_boot`
   exercised `if (spare) iounmap(spare);` cleanly, followed by clean `modprobe s10-cp-boot`.
3. `/proc/sys/kernel/tainted == 0` and `0` Oopses/`BUG`/`NULL pointer` lines in `dmesg`.

### 3.3 Live `AT+S10IPC=` & `ModemManager` restoration

After restarting `s10-cp-bringup.service` and `s10modemd.service` (with
`ModemManager.service` briefly stopped to query `/dev/ttyCP0` directly):

- `AT+S10IPC=08,0a,03,0b` -> `+S10IPC: ok (80/01 08 0a 03 00 80)` +
  `frame 80/01 t2 ack39 08 0a 03 00 80`.
- `AT+S10IPC=08,0a,03,04` -> `+S10IPC: error (80/01 08 0a 03 01 80)` +
  `frame 80/01 t2 ack41 08 0a 03 01 80`.
- `AT+S10IPC=08,0a,03,0b` -> `+S10IPC: ok (80/01 08 0a 03 00 80)` (restored auto mode).
- Restarted `ModemManager.service`: reprobed `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`
  (`G975FXXSGHWC2`, `ttyCP0`, `rmnet0`, `SIM/0`, `state: disabled`, `power-state: on`) in `6 s`.

### 3.4 Loader promotion

Promoted `7.3.8-gc24e4da98945` to `/boot/loader/entries/debian-s10.conf`,
removed `debian-s10-test.conf` and stale `7.3.8-g8574ae720285` `/boot` +
`/usr/lib/modules` files (`/boot` `176M` / `9%` used), and preserved
`safemode.conf` (`51fb0408a791aa6c96e8a050e6105fbd`),
`pmos-s10-prod-c08cce262.conf` (`2a916458013012642660872258d48794`),
`/boot/loader/loader.conf` (`d99dcde9b70c26e0a7ae28525cf562d7`), and
`/boot/ubootefi.var` (`c9e9d904eae5f593dbe5621390ccee12`, `LoaderEntryOneShot` absent).

---

## 4. Not Measured

- `shm_write()` and `spare_write()` after fresh `modprobe` without prior
  `mbox`/`ctl` reads (share the identical `cp_io_write(&base, ...)`
  `ensure_maps()` path as `cp_io_read()`).
- End-to-end `GEN_PHONE_RES` error-code propagation across every non-`AT+S10IPC`
  IPC request type (covered by `test_request_matches_main_sub_and_gen_phone_res`
  unit tests).
