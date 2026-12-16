# `beyond2lte`: Event-Polled Shannon CP Bring-Up (`s10-cp-bringup.service`, Issue #507)

Optimization and live verification record for
[omnipha/linux-samsung-s10-exynos9820#507](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/507)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-g5b658a70cfdc`,
Debian trixie + `keel`/`deck`/`rudder`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured`)

Prior to `#507`, `s10-cp-bringup.service` took `15.310s` in
`systemd-analyze blame` (`[11.154s]` -> `[26.465s]`, delaying post-boot modem
availability until ~`26.5s` monotonic even after `#454`/`#455` deferred the
unit behind `s10-cp-bringup.timer`):

1. **`boot2.sh` + `run.sh` process and fixed-sleep overhead:** invoked `run.sh`
   15 times (15 separate `sh` -> `echo` -> `s10cp/ctl` writes), opened `s10cp/shm`
   via `dd` twice for `TOOB` / `0x900d` / `0x9f00`, and slept fixed `0.5 s` /
   `1.0 s` windows instead of polling the boot ring (`RB_PTRS_OFF` /
   `RB_C2A_BASE`) and `s10cp/mbox` (`ISSR1`).
2. **SBD `sleep 1` poll + unconditional `sleep 3`:** `s10-cp-bringup.sh`
   polled `ISSR1=000000c1` (`CP_INIT_START`) at `1 s` intervals and slept an
   unconditional `3 s` after `irq 0xcd` (`CMD_PIF_INIT_DONE`) before writing
   `magic`, `irq 0xc2`, and `irq_on`.

---

## 2. Implementation (`in-tree`)

Changes in [`tools/s10-modem/`](../../tools/s10-modem/):

1. **[`cp_boot.py`](../../tools/s10-modem/cp_boot.py):**
   - `run_boot2()` loads the radio regions via `load-radio.py`'s `load_radio()`,
     executes stage-1 `s10cp/ctl` commands (`mbox`, `zero`, `pktproc`,
     `TOOB` magic write at `IPC_OFF`, `ctrl`, `pwr`, `auth`, `cfg`) over a single
     persistent file descriptor, sends `0x900d` / `0x9f00`, polls `RB_C2A_BASE`
     every `5 ms` via `wait_boot_ack()`, and polls `s10cp/mbox` every `10 ms`
     via `wait_issr1()` for `CP_INIT_START` (`0x000000c1`).
   - `run_sbd()` polls `ISSR1=0x000000c1` via `wait_issr1()`, issues `mbrx`,
     `initsbd`, and `irq 0xcd`, and then polls `wait_issr1(mbox_path, CP_PHONE_START, timeout=5.0, poll_s=0.005)`
     for `CP_PHONE_START` (`0x000000c8`) instead of sleeping `3 s`
     unconditionally before zeroing `IPC_OFF + 8` (`0x3f8` bytes) and issuing
     `magic`, `irq 0xc2`, and `irq_on`.
2. **[`load-radio.py`](../../tools/s10-modem/load-radio.py):** exposes
   `load_radio(radio_path, dbg)` for in-process import without spawning a
   separate Python interpreter.
3. **[`boot2.sh`](../../tools/s10-modem/boot2.sh) & [`s10-cp-bringup.sh`](../../tools/s10-modem/s10-cp-bringup.sh):**
   call `python3 -I "${MODEMDIR}/cp_boot.py" boot2` and
   `python3 -I "${MODEMDIR}/cp_boot.py" sbd`.
4. **[`test-cp-boot.py`](../../tools/s10-modem/test-cp-boot.py) & [`Makefile`](../../tools/s10-modem/Makefile):**
   added `6` unit tests covering `run_boot2()`, `wait_boot_ack()`, `wait_issr1()`,
   `run_sbd()` (`0xc1 -> 0xc8` transition), and `CP_PHONE_START` timeout handling.

Installed files on `mb007` (`/usr/local/lib/s10-modem/{cp_boot.py,load-radio.py,boot2.sh}`
and `/usr/local/bin/s10-cp-bringup`) are byte-identical to the repository
copies (`diff -u` empty).

### Unit Tests (`measured`)

```text
make -C tools/s10-modem check
17 (test-daemon.py) + 20 (test-sms.py) + 20 (test-telephony-policy.py) + 6 (test-cp-boot.py) = 63/63 OK
py_compile + sh -n OK
```

---

## 3. Live Handshake Instrumentation & Final Verification (`measured` on `mb007`)

### 3.1 Handshake timing probe (`boot_id=839b0d3d-09a6-4ec7-9441-7e1be2e2b32e`, `6297183d73a6a`)

Instrumented with `cp_boot.py sbd --observe --settle 3.0`:

- `boot2.out`: `load=112.8ms`, `stage1=236.2ms`, `0xa00d=10.2ms`, `0xaf00=0.0ms`,
  `0xc1=768.4ms`, `total=1128.2ms` (`mbox=000000c1/00010000/00000022`).
- `sbd_observe`: `ISSR1=0x000000c1` ready in `0.4ms`; after `mbrx` + `initsbd` +
  `irq 0xcd`: `+0.0ms mbox=000000c1/00000000/00000022`, `+5.3ms
  mbox=000000c8/00010000/00000022` (`ISSR1=0xc8` = `CP_PHONE_START`), with `0`
  further `mbox` or `ctrl_head` changes through `+3000ms` (`sbd timing:
  total=3004.4ms`).

### 3.2 Final cold boot (`boot_id=3cbe0574-9a15-4ade-a6e2-2d04b6fec3cd`, `af85a2875ace2`)

Measured on `7.3.8-g5b658a70cfdc` (`debian-s10.conf`):

- **`systemd-analyze time`**: `16.566s (firmware) + 5.265s (loader) + 5.104s (kernel) + 5.332s (userspace) = 32.269s`
  (`graphical.target` reached after `4.784s` in userspace).
- **`systemd-analyze blame`**:
  - `s10-cp-bringup.service`: **`1.416s`** (`[10.986997]` -> `[12.403757]`),
    down **`13.894s`** (`10.8x` faster) from the `15.310s` baseline.
  - `s10modemd.service`: `3.564s` (`[12.410746]` -> `[15.975579]`).
  - `ModemManager.service`: `211ms` (`[7.919002]` -> `[8.129971]`); created
    `s10-modem` at `[16.391343]` and reached `sim-missing` at `[16.741029]`
    (~`10 s` faster end-to-end than the ~`26.5–30.7 s` baseline).
- **`boot2.out`**: `load=115.2ms`, `stage1=232.9ms`, `0xa00d=10.2ms`,
  `0xaf00=0.0ms`, `0xc1=762.4ms`, `total=1121.3ms`
  (`mbox=000000c1/00010000/00000022`).
- **`s10-cp-bringup.log` (SBD)**: `ISSR1=0x000000c1` ready in `0.5ms`,
  `ISSR1=0x000000c8` `phone_start` in `5.5ms`, `sbd timing: total=8.9ms`.
- **Modem state**:
  - `s10-cp-bringup.service` `active (exited)`, `s10modemd.service` `active (running)`,
    `ModemManager.service` `active (running)`.
  - `/dev/ttyCP0` and `/dev/ttyCP1` (`crw-rw---- root:dialout`).
  - `mmcli -L`: `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`.
  - `mmcli -m 0`: `firmware revision: G975FXXSGHWC2`, `primary port: ttyCP0`,
    `ports: rmnet0 (net), ttyCP0 (at)`, `state: failed`,
    `failed reason: sim-missing`, `power state: on`.
- **Restart safety**: `sudo systemctl restart s10-cp-bringup.service` exited `0`
  (`CP already powered (mbox=00000020), skipping boot2`,
  `s10-modem-tty already loaded, skipping SBD init`), keeping
  `s10-cp-bringup.service` `active (exited)`, `s10modemd.service`
  `active (running)`, `ModemManager.service` `active (running)`,
  `/dev/ttyCP{0,1}`, and `mmcli -L` `[Samsung] SM-G975F`.
- **System health invariants**:
  - `uname -r == 7.3.8-g5b658a70cfdc`, `/proc/sys/kernel/tainted == 0`,
    `/sys/fs/pstore/` empty.
  - `systemctl is-system-running == running`, `0` failed units (`system`,
    `debian@1000`, `user@10000`).
  - `dmesg -l err,crit,alert,emerg` and `journalctl -b -p err..emerg` empty;
    `journalctl -b -p warning` has only the `3` expected `sim-missing` lines
    (`ModemManager` x2, `gnome-calls` x1); `0` `Avahi client failure` lines in
    `journalctl -b -1`.
  - `debian-s10-boot-health-gate` `healthy` (`healthy_boots_total=146`),
    `s10-bt-health --json` `status=healthy` (`exit_code=0`).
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
