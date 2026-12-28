# `beyond2lte`: `AT+CRSM` SIM EF Access via IPC `05/05` (`SEC_RSIM_ACCESS`) (Issue #563)

Implementation and live verification of `AT+CRSM` in
[`tools/s10-modem/s10modemd.py`](../../tools/s10-modem/s10modemd.py) for
[omnipha/linux-samsung-s10-exynos9820#563](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/563)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-gc24e4da98945`,
Debian trixie + `ModemManager` `1.24.0-1+deb13u1`).

All subscriber, operator, and equipment identifiers (`IMSI`, `ICCID`, `IMEI`,
operator ID) are omitted or marked `[REDACTED]`.

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured` / `in-tree`)

- Previously (`#561`), `tools/s10-modem/s10modemd.py` returned `+CME ERROR: 4`
  (`Operation not supported`) for all `AT+CRSM` requests.
- On every probe and modem enable on `mb007`, `ModemManager` (`1.24.0-1+deb13u1`)
  queried `EF_ICCID` (`AT+CRSM=176,12258,0,0,10`), `EF_AD` (`28589`), `EF_SPN`
  (`28486`), `EF_ECC` (`28599`), `EF_GID1` (`28478`), and `EF_GID2` (`28479`),
  logged `<wrn> [modem0/sim0] couldn't load SIM identifier: Operation not
  supported` plus `3`-retry warning bursts (`could not load SIM identifier`),
  and omitted `iccid` and `operator id` in `mmcli -i 0`.
- Live IPC `05/05` (`IPC_SEC_RSIM_ACCESS`) probes on `mb007` showed that
  `EF_ICCID` (`0x2FE2`) fails with `SW=6986` when sent with an empty AID, and
  succeeds with `SW=9000` (`10` bytes) when sent with the active USIM AID from
  IPC `05/0f` (`IPC_SEC_SIM_APPS_INFO`).

---

## 2. Implementation (`in-tree`)

1. **[`tools/s10-modem/s10modemd.py`](../../tools/s10-modem/s10modemd.py)**
   (installed byte-identically at `/usr/local/lib/s10-modem/s10modemd.py`):
   - Added `Modem.get_sim_aid()` to query IPC `05/0f` (`24`-byte app entries),
     preferring `typ == 0` (USIM) with `1 <= aid_len <= 16`, caching `self.sim_aid`
     while the SIM is present, and clearing `self.sim_aid` whenever `pin == 0x80`
     (SIM absent/removed).
   - Added `Modem.rsim_access()` for read-only SIM commands (`0xB0` READ BINARY,
     `0xB2` READ RECORD, `0xC0` GET RESPONSE, `0xF2` STATUS) over IPC `05/05`
     (`37`-byte `SEC_RSIM_ACCESS` request packing `<cmd, 0, aid_len, aid[16],
     fid, path_len, path[5], 0, 0, p1, p2, p3>`), returning `(sw1, sw2, data)`.
   - Added `AT._handle_crsm()` and `AT+CRSM=?` (`OK`) handling: validates
     arguments, supports optional 7th `<pathid>` hex path (defaulting to
     `[0x3F00]` for `0x2Fxx`/`0x3Fxx` and `[0x3F00, 0x7FFF]` otherwise), rejects
     writes (`0xD6`/`0xDC`), non-empty data, and bad arguments with `+CME ERROR: 4`,
     returns `+CME ERROR: 10` when no SIM is inserted, and formats responses as
     `+CRSM: <sw1>,<sw2>,"<HEX>"` (or `+CRSM: <sw1>,<sw2>` when empty).
2. **[`tools/s10-modem/test-daemon.py`](../../tools/s10-modem/test-daemon.py):**
   - Added `test_crsm_reads_sim_ef_via_rsim_access_and_validates_args` covering
     `AT+CRSM=?`, `05/0f` AID lookup & caching, `0x2FE2` (`EF_ICCID`), `0x6FAD`
     (`EF_AD`) with explicit `"3F007FFF"` `<pathid>`, empty `SW=6981` payload,
     write/arg validation (`+CME ERROR: 4`), SIM absent (`+CME ERROR: 10`), and
     AID cache invalidation on `05/01` `0x80`.

---

## 3. Verification on `mb007` (`measured` on `7.3.8-gc24e4da98945`)

- **Unit tests:** `make -C tools/s10-modem check`: **`74/74 OK`** (`26`
  `test-daemon.py` + `20` `test-sms.py` + `20` `test-telephony-policy.py` + `8`
  `test-cp-boot.py`, plus `py_compile` + `sh -n`).
- **Live IPC `05/05` probe on `mb007` (with active USIM AID from `05/0f`,
  `app[0]: typ=0 aid_len=12`):**
  - `EF_ICCID` (`0x2FE2`, `0xB0`, `p3=10`): `SW=9000`, `dlen=10` (`SW=6986` when
    AID omitted).
  - `EF_AD` (`0x6FAD`, `0xB0`, `p3=4`): `SW=9000`, `dlen=4`.
  - `EF_SPN` (`0x6F46`, `0xB0`, `p3=17`): `SW=9000`, `dlen=17`.
  - `EF_ECC` (`0x6FB7`, `0xB0`, `p3=15`): `SW=6981`, `dlen=0`.
  - `EF_GID1` (`0x6F3E`) & `EF_GID2` (`0x6F3F`): `0xB0` (`p3=0`) `SW=9000`,
    `dlen=20`; `0xC0` (`p3=15`) `SW=9000`, `dlen=29`.
- **Live `ModemManager` after `make install` & `systemctl restart s10modemd
  ModemManager` (`PID 25003` `s10modemd`):**
  - `mmcli -L`: `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`
    (`SIM/0`).
  - `mmcli -i any`: populated `active: yes`, `imsi: [REDACTED]`,
    `iccid: [REDACTED]` (`19` digits, `isdigit: True`), `operator id: [REDACTED]`,
    `gid1: 010901FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF`, and
    `gid2: FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF`.
  - `mmcli -m any --set-power-state-low` -> `--enable` -> `--set-power-state-low`
    all succeeded (`state: disabled`, `power state: low`), and
    `journalctl -u ModemManager` recorded **`0`** `couldn't load SIM
    identifier` / `could not load SIM identifier` warnings across startup, probe,
    enable, and low-power transitions.
  - `/var/log/s10-modem/s10modemd.log` recorded no subscriber/SIM EF payload
    values.
- **Idle & system invariants (`PID 25003`):**
  - `/proc/25003/fd/8 -> /dev/s10modem-evt` open; `60.0 s` idle window in
    `power state: low`: **`2` CPU ticks** (`utime +1`, `stime +1`), **`16`
    `voluntary_ctxt_switches`**, `1` `nonvoluntary_ctxt_switches`.

---

## 4. Not Measured

- `AT+CRSM` SIM swap AID invalidation with physical tray swap (`#552`), cellular
  data/call operation on a provisioned SIM (`#429` / `#419`), and audio output
  (`@DEFAULT_AUDIO_SINK@` remained `[MUTED]`).
