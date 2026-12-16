# `beyond2lte`: In-Tree `s10-cp-boot` & `s10-modem-tty` (Issue #494)

Elimination of the last remaining boot kernel taint (`TAINT_OOT_MODULE`, `4096`)
and kernel boot warning on Galaxy S10+ (`beyond2lte`, unit `mb007`) for
[omnipha/linux-samsung-s10-exynos9820#494](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/494).

Every statement below is either **measured** (directly observed on `mb007`) or
**in-tree** (verified in repository source).

---

## 1. Baseline (`measured`)

On baseline `7.3.8-g0d5ad8d1314a` (`boot_id=e05e4726-e436-4a26-a253-b3314072a5f7`,
booted `2026-12-16 11:41:45Z`, default `debian-s10.conf` after `#492` / `PR #493`):

- `/proc/sys/kernel/tainted` == `4096` (`TAINT_OOT_MODULE` only).
- Both `/sys/module/s10_cp_boot/taint` and `/sys/module/s10_modem_tty/taint`
  reported `O` (loaded at boot by `s10-cp-bringup.service`).
- `sudo journalctl -b -p warning --no-pager` emitted `7` boot lines: `6`
  SIM/app-filter userspace warnings (`3` `gnome-software`, `2` `ModemManager`,
  `1` `gnome-calls`) plus the sole kernel warning:
  `s10_cp_boot: loading out-of-tree module taints kernel.`
- `mmcli -L` listed `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`
  (`ports: rmnet0 (net), ttyCP0 (at)`, `state: failed`, `failed reason: sim-missing`,
  `power state: on`), with `/dev/ttyCP{0,1}`, `/dev/s10modem-{at0,at1,evt,net0}`,
  and `rmnet0` active.

---

## 2. Implementation (`in-tree`)

1. **Moved both modem bring-up modules in-tree (GPL-2.0-only):**
   - Moved `tools/s10-modem/boot/s10-cp-boot.c` ->
     [`drivers/misc/s10-cp-boot.c`](../../drivers/misc/s10-cp-boot.c) and
     `tools/s10-modem/tty/s10-modem-tty.c` ->
     [`drivers/misc/s10-modem-tty.c`](../../drivers/misc/s10-modem-tty.c)
     (both are loaded at boot by `s10-cp-bringup`, so moving both is required
     to clear `TAINT_OOT_MODULE`).
   - Removed `tools/s10-modem/boot/Makefile` and `tools/s10-modem/tty/Makefile`
     so `s10-install-kernel.sh` no longer builds them as `extra/` out-of-tree
     modules.
   - Kept module names `s10_cp_boot` and `s10_modem_tty` and `/sys/kernel/debug/s10cp/`
     interfaces unchanged; zero pinctrl/pinmux/gpio debugfs reads (`#112`).
2. **Kconfig & Makefile wiring ([`drivers/misc/Kconfig`](../../drivers/misc/Kconfig), [`drivers/misc/Makefile`](../../drivers/misc/Makefile)):**
   - Added `CONFIG_S10_CP_BOOT` and `CONFIG_S10_MODEM_TTY` (`tristate`,
     `default m if ARCH_EXYNOS && ARM64`, preserving `=m` for `/proc/modules`
     and `boot.params` parity).
3. **Bring-up unit & tooling ([`tools/s10-modem/s10-cp-bringup.service`](../../tools/s10-modem/s10-cp-bringup.service), [`tools/s10-modem/s10-cp-bringup.timer`](../../tools/s10-modem/s10-cp-bringup.timer), [`tools/s10-modem/Makefile`](../../tools/s10-modem/Makefile), [`tools/s10-modem/README.md`](../../tools/s10-modem/README.md), [`tools/s10-modem/s10cp.py`](../../tools/s10-modem/s10cp.py)):**
   - Added `ConditionPathExistsGlob=|/lib/modules/%v/kernel/drivers/misc/s10-cp-boot.ko*`
     alongside the `extra/` fallback in `s10-cp-bringup.service` and
     `s10-cp-bringup.timer`, and updated `tools/s10-modem` docs/build rules.

---

## 3. Verification on `mb007` (`measured`)

### 3.1 Build, offline checks & one-shot boot (`debian-s10-test.conf`, `7.3.8-gbb4498a8b1bd`)

- `make O=out ARCH=arm64 LLVM=1 -j6 Image modules dtbs`: `0` compiler warnings
  on `drivers/misc/s10-cp-boot.o` and `drivers/misc/s10-modem-tty.o`.
- `make -C tools/s10-modem check`: `57/57` unit tests + `py_compile` + `sh -n` OK;
  `make -C tools/s10-debian/systemd test`: `3/3` OK.
- One-shot boot (`boot_id=9fd5e915-6a1f-4bc6-a980-89229a08622e`,
  `2026-12-16 13:28:45Z`, `uname -r == 7.3.8-gbb4498a8b1bd`,
  `LoaderEntrySelected=debian-s10-test.conf`, `LoaderEntryDefault=debian-s10.conf`,
  `LoaderEntryOneShot` consumed cleanly):
  - `/proc/sys/kernel/tainted == 0`, `/sys/module/s10_cp_boot/taint` &
    `/sys/module/s10_modem_tty/taint` empty, `0` out-of-tree `dmesg` lines,
    `/sbin/modinfo` reports `intree: Y` for both modules under
    `/lib/modules/7.3.8-gbb4498a8b1bd/kernel/drivers/misc/`.
  - `sudo journalctl -b -p warning --no-pager`: `6` boot lines (`3`
    `gnome-software`, `2` `ModemManager`, `1` `gnome-calls`; `0` kernel
    warnings), plus `1` later session `gnome-keyring-daemon` line.
  - Modem parity (`s10-cp-bringup.service`, `s10modemd.service`,
    `ModemManager.service` `active`, `/sys/kernel/debug/s10cp/{ctl,mbox,shm,spare}`,
    `/dev/s10modem-{at0,at1,evt,net0}`, `/dev/ttyCP{0,1}`, `rmnet0`, `mmcli -L`
    `SM-G975F` `sim-missing` `power state: on`) and system health (`running`,
    `0` failed units, `boot-health-gate` `healthy`, `s10-bt-health` `healthy`,
    `DSI-1` `connected`, `@DEFAULT_AUDIO_SINK@` `Volume: 0.59 [MUTED]`) all passed.

### 3.2 Fresh default boot (`debian-s10.conf`, `7.3.8-gbb4498a8b1bd`)

Promoted `7.3.8-gbb4498a8b1bd` to `/boot/loader/entries/debian-s10.conf`,
removed `debian-s10-test.conf` and superseded `7.3.8-g0d5ad8d1314a` artifacts,
and rebooted into the fresh default entry:

- **Boot & EFI state (`boot_id=7aa895f7-0f38-4ed8-964e-d186f4e27dc7`, `2026-12-16 13:59:04Z`):**
  - `uname -r == 7.3.8-gbb4498a8b1bd`.
  - `LoaderEntryDefault=debian-s10.conf`, `LoaderEntrySelected=debian-s10.conf`,
    `LoaderEntryOneShot` absent (`/boot/ubootefi.var` md5
    `c9e9d904eae5f593dbe5621390ccee12`).
  - Exact `3` entries in `/boot/loader/entries/`: `debian-s10.conf`
    (`30cd1938b5cfb726baf4845fb0e17fa4`), `pmos-s10-prod-c08cce262.conf`
    (`2a916458013012642660872258d48794`), and untouched `safemode.conf`
    (`51fb0408a791aa6c96e8a050e6105fbd`).
  - `systemd-analyze`: `16.569s (firmware) + 5.262s (loader) + 4.889s (kernel) + 4.714s (userspace) = 31.436s` (`graphical.target` reached after `4.695s` in userspace).
- **Taint & boot warnings:**
  - `/proc/sys/kernel/tainted == 0`.
  - `/sys/module/s10_cp_boot/taint` empty; `/sys/module/s10_modem_tty/taint` empty.
  - `sudo dmesg | grep -i out-of-tree` empty (`0` lines).
  - `/sbin/modinfo s10_cp_boot` -> `/lib/modules/7.3.8-gbb4498a8b1bd/kernel/drivers/misc/s10-cp-boot.ko.zst` (`name: s10_cp_boot`, `intree: Y`).
  - `/sbin/modinfo s10_modem_tty` -> `/lib/modules/7.3.8-gbb4498a8b1bd/kernel/drivers/misc/s10-modem-tty.ko.zst` (`name: s10_modem_tty`, `intree: Y`).
  - `sudo journalctl -b -p warning --no-pager`: `6` boot lines (`0` kernel warnings; plus `1` later session `gnome-keyring-daemon[8863]: discover_other_daemon: 1` at `14:29:29`):

| Source | Count | Message | Why it stays |
|---|---|---|---|
| `gnome-software` | `3` | `App filtering is globally disabled`; `Only 0 apps for recent/curated list, hiding` | Debian DEP-11 metadata lacks curation/releases; parental filter disabled by design |
| `ModemManager` | `2` | `SIM not inserted`; `Modem in failed state: sim-missing` | No SIM card inserted in `mb007` |
| `gnome-calls` | `1` | `Couldn't get sim: No SIM object available` | No SIM card inserted in `mb007` |

- **Modem parity & system health:**
  - `s10-cp-bringup.service`, `s10modemd.service`, and `ModemManager.service` all `active`.
  - `/sys/kernel/debug/s10cp/{ctl,mbox,shm,spare}` present; `/dev/s10modem-{at0,at1,evt,net0}` and `/dev/ttyCP{0,1}` present; `rmnet0` present.
  - `mmcli -L`: `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F` (`primary port: ttyCP0`, `ports: rmnet0 (net), ttyCP0 (at)`, `state: failed`, `failed reason: sim-missing`, `power state: on`).
  - `make -C tools/s10-modem check`: `57/57` (`test-daemon.py` `17`, `test-sms.py` `20`, `test-telephony-policy.py` `20`) + `py_compile` + `sh -n` OK.
  - `systemctl is-system-running == running`, `0` failed units (`system`, `user@10000`, `debian@1000`), `dmesg -l err,crit,alert,emerg` empty, `journalctl -b -p err..emerg` empty, `/sys/fs/pstore/` empty, `debian-s10-boot-health-gate` `last_result=healthy` (`healthy_boots_total=136`, `consecutive_unhealthy=0`), `/usr/local/sbin/s10-bt-health --json` `healthy`, `card1-DSI-1` `connected`, and `debian` `@DEFAULT_AUDIO_SINK@` `Volume: 0.59 [MUTED]`.

See also [warning-sweep-492.md](warning-sweep-492.md) for the userspace/DT/driver warning sweep that brought boot warnings down to this `6`-line floor before `#494` cleared the final out-of-tree kernel taint line.
