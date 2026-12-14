# `beyond2lte`: Deferred Shannon Modem Bring-Up (`s10-cp-bringup.timer`, Issues #454 / #456)

Measurements and unit-ordering record for
[#454](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/454),
[PR #455](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/455), and
[#456](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/456)
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-g688f5a7911cc`,
Debian trixie + `keel`/`deck`/`rudder`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Baseline (`measured`)

Before `#454`/`#455`, `s10-cp-bringup.service` and `s10modemd.service` ran in
the initial `multi-user.target` transaction with `Before=ModemManager.service`:

- **Boot `0` (`boot_id=533efd89-d1b9-47b5-b4cc-9d7931f0f421`, 2026-12-14 21:30 UTC):**
  - `systemd-analyze time`: `16.559s (firmware) + 5.373s (loader) + 4.924s (kernel) + 21.425s (userspace) = 48.282s` (`graphical.target` reached after `21.422s` in userspace; `26.347s` monotonic).
  - `systemd-analyze critical-chain graphical.target`: `graphical.target @21.422s` <- `power-profiles-daemon.service @21.306s (+115ms)` <- `multi-user.target @21.294s` <- `ModemManager.service @21.078s (+214ms)` <- `s10modemd.service @17.627s (+3.442s)` <- `s10-cp-bringup.service @2.327s (+15.292s)`.
  - `mmcli -m 0`: `[Samsung] SM-G975F`, `ports: rmnet0 (net), ttyCP0 (at)`, `state: failed`, `failed reason: sim-missing` (reached at `30.599s` monotonic; no SIM inserted in unit).

---

## 2. Unit Change (`in-tree`)

Landed in [PR #455](https://github.com/omnipha/linux-samsung-s10-exynos9820/pull/455) (`2f8aa42ed3279`):

- Added [`tools/s10-modem/s10-cp-bringup.timer`](../../tools/s10-modem/s10-cp-bringup.timer) (`DefaultDependencies=no`, `After=graphical.target multi-user.target`, `OnActiveSec=1s`, `AccuracySec=100ms`, `Unit=s10-cp-bringup.service`, `WantedBy=multi-user.target`).
- Updated [`tools/s10-modem/s10-cp-bringup.service`](../../tools/s10-modem/s10-cp-bringup.service) and [`tools/s10-modem/s10modemd.service`](../../tools/s10-modem/s10modemd.service) (`DefaultDependencies=no`, removed `ModemManager.service` from `Before=`, set `[Install]` `Also=s10-cp-bringup.timer`) so `multi-user.target` and `graphical.target` complete without waiting on the ~15 s CP boot sequence, while `ModemManager` starts normally and discovers `s10-modem` (`ttyCP0`, `rmnet0`) via udev hotplug once `s10modemd` comes up.

---

## 3. Three-Boot Verification (`measured`)

All three consecutive boots ran `7.3.8-g688f5a7911cc` (`debian-s10.conf`):

| Run | `boot_id` | Firmware | Loader | Kernel | Userspace | Total | `graphical.target` (userspace) | Modem on critical chain |
|---|---|---|---|---|---|---|---|---|
| Baseline (`#450` boot) | `533efd89-d1b9-47b5-b4cc-9d7931f0f421` | `16.559s` | `5.373s` | `4.924s` | `21.425s` | `48.282s` | `21.422s` | Yes (`s10-cp-bringup`, `s10modemd`, `ModemManager`) |
| Boot 1/3 (`6802d70a1390f`, pre-timer) | `c81e49ee-50e9-411b-b3fc-5f8bde4940b9` | `16.543s` | `5.372s` | `4.761s` | `21.472s` | `48.149s` | `4.621s` | No |
| Boot 2/3 (`c2ad2df51bbfb` / `2f8aa42ed3279`, timer) | `d6ef16f7-90ab-46e8-85d4-b147cb8fc3c9` | `16.569s` | `5.373s` | `4.900s` | `4.353s` | `31.197s` | `4.335s` | No |
| Boot 3/3 (`c2ad2df51bbfb` / `2f8aa42ed3279`, timer) | `629bb71c-69bc-4a2a-bd68-5947f18906d7` | `16.572s` | `5.373s` | `5.014s` | `4.468s` | `31.428s` | `4.451s` | No |

### Why Boot 1/3 still showed `21.472s` userspace (`measured`)

- In Boot 1/3 (`c81e49ee-50e9-411b-b3fc-5f8bde4940b9`), `DefaultDependencies=no` took `s10-cp-bringup.service`, `s10modemd.service`, and `ModemManager.service` off `critical-chain graphical.target` (`graphical.target @4.621s`, monotonic `9.382s`), but both modem services were still `WantedBy=multi-user.target`, so systemd held `Startup finished` (`26.233s` monotonic) until `s10-cp-bringup.service` (`7.219s..22.734s`, `15.514s`) and `s10modemd.service` (`22.740s..26.232s`, `3.492s`) finished.
- Moving the trigger to `s10-cp-bringup.timer` (`OnActiveSec=1s`, `After=graphical.target multi-user.target`) in `c2ad2df51bbfb` / `2f8aa42ed3279` let the initial boot transaction finish at `graphical.target` (`31.197s` on Boot 2/3, `31.428s` on Boot 3/3).

### Critical chain, `blame`, and post-boot modem completion (`measured`)

- **`systemd-analyze critical-chain graphical.target` (Boot 3/3, `629bb71c-69bc-4a2a-bd68-5947f18906d7`):**
  ```
  graphical.target @4.451s
  └─power-profiles-daemon.service @4.356s +94ms
    └─multi-user.target @4.331s
      └─beyond2lte-bt-setup.service @2.287s +2.041s
        └─basic.target @2.264s
  ```
  None of `s10-cp-bringup.service`, `s10modemd.service`, or `ModemManager.service` appear in `critical-chain graphical.target` on Boots 1/3, 2/3, or 3/3.
- **Deferred modem timings (journal monotonic timestamps + initial `systemd-analyze blame`):**
  - Boot 1/3 (`c81e49ee`): `s10-cp-bringup.service` `7.219s..22.734s` (`15.514s`), `s10modemd.service` `22.740s..26.232s` (`3.492s`), `ModemManager` reached `sim-missing` at `27.027s` (`~17.6 s` after `graphical.target` at `9.382s`).
  - Boot 2/3 (`d6ef16f7`): `s10-cp-bringup.timer` active at `9.241s`, `s10-cp-bringup.service` `10.346s..26.176s` (`15.830s`), `s10modemd.service` `26.178s..29.653s` (`3.475s`), `ModemManager` reached `sim-missing` at `30.484s` (`~21.2 s` after `graphical.target` at `9.237s`).
  - Boot 3/3 (`629bb71c`): `s10-cp-bringup.timer` active at `9.471s`, `s10-cp-bringup.service` `10.587s..26.336s` (`15.748s` in initial `systemd-analyze blame`), `s10modemd.service` `26.339s..29.821s` (`3.481s` in initial `systemd-analyze blame`), `ModemManager` reached `sim-missing` at `30.670s` (`~21.2 s` after `graphical.target` at `9.466s`).
- **Auto-completed modem state within 60 s of `graphical.target` (all 3 boots):**
  - `/dev/ttyCP0` and `/dev/ttyCP1` present (`crw-rw---- root:dialout`).
  - `s10-cp-bringup.timer`, `s10-cp-bringup.service`, `s10modemd.service`, and `ModemManager.service` all `active`.
  - `mmcli -L`: `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`.
  - `mmcli -m 0`: `model: SM-G975F`, `ports: rmnet0 (net), ttyCP0 (at)`, `state: failed`, `failed reason: sim-missing`, `power state: on` (expected stop point without a SIM inserted).

---

## 4. Restart Safety & System Health (`measured`)

Re-measured on `mb007` (`7.3.8-g688f5a7911cc`, `boot_id=629bb71c-69bc-4a2a-bd68-5947f18906d7`, 2026-12-14 23:13 UTC):

- **`sudo systemctl restart s10-cp-bringup.service`**: `exit 0`; post-restart `systemd-analyze blame` reflects the already-running CP completion (`1.175s s10modemd.service`, `143ms ModemManager.service`, `133ms s10-cp-bringup.service`).
- **Modem state after restart**: `s10-cp-bringup.service`, `s10modemd.service`, and `ModemManager.service` all `active`, `/dev/ttyCP0` and `/dev/ttyCP1` re-created (`Dec 14 23:13`), `mmcli -L` -> `/org/freedesktop/ModemManager1/Modem/0 [Samsung] SM-G975F`, `mmcli -m 0` -> `ports: rmnet0 (net), ttyCP0 (at)`, `state: failed`, `failed reason: sim-missing`, `power state: on`.
- **Unit tests (`make -C tools/s10-modem check`)**: `57/57 OK` (`17` daemon + `20` SMS + `20` telephony policy), `py_compile` + `sh -n` OK.
- **Health invariants**: `systemctl is-system-running == running`, `0` failed units (`system` + `user`), `dmesg -l err,crit,alert,emerg` empty, `/sys/fs/pstore/` empty, `s10-bt-health --json` `status=healthy` (`exit_code=0`), `debian-s10-boot-health-gate --dry-run --no-reboot` `last_result=healthy consecutive_unhealthy=0/5`, `LoaderEntryDefault=debian-s10.conf`, `LoaderEntrySelected=debian-s10.conf`, `LoaderEntryOneShot=<absent>`, and `/boot/loader/loader.conf` (`d99dcde9b70c26e0a7ae28525cf562d7`), `/boot/ubootefi.var` (`c9e9d904eae5f593dbe5621390ccee12`), and `safemode.conf` (`51fb0408a791aa6c96e8a050e6105fbd`) unchanged.

---

## 5. Honest Boot Budget Reading (`measured`)

- **Total boot (`31.197–31.428 s` on Boots 2/3 & 3/3):** measured from `systemd-analyze time` including firmware (`16.569–16.572 s`) and `systemd-boot` loader (`5.373 s`), meeting the `37 s` total budget.
- **Userspace stage (`4.353–4.468 s` on Boots 2/3 & 3/3):** measured as systemd's userspace phase (`graphical.target` reached at `4.335–4.451 s` in userspace), meeting the `10 s` userspace budget.
- **Deferred modem work:** the ~`15.7–15.8 s` `s10-cp-bringup.service` + ~`3.5 s` `s10modemd.service` sequence is not eliminated — it still runs automatically after `graphical.target` (`OnActiveSec=1s`) and reaches ModemManager `sim-missing` ~`21 s` after `graphical.target`.
