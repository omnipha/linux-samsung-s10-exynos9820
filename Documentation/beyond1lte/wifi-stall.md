# `beyond1lte` `brcmfmac` `wlan0` Stall (`scan ret=-12`, Commonring Reserve Failure)

Scope: Samsung Galaxy S10 (`beyond1lte`, `BCM4375/5` PCIe `brcmfmac`), issue #209.

## 1. Measured Journal Evidence (`journalctl -b -1` and `journalctl -b -6`)

Kernel: `7.2.0-rc2-g2357922d9c22` (boot `-1`) and `7.2.0-rc2-g9d36288c3cee` (boot `-6`).
Firmware: `BCM4375/5 wl0: Jan 25 2019 15:02:56 version 18.38.8.5 (B1 Network/rsdb) FWID 01-86a33162`.

### Boot `-1` timeline

| Time (CET) | Source | Event |
| --- | --- | --- |
| `17:31:59` | `kernel` | `brcmfmac` probe + `brcmf_c_preinit_dcmds` succeeded |
| `17:32:01` | `NetworkManager` | `set-hw-addr` set random scan MAC (`wifi.scan-rand-mac-address=yes` in `/usr/lib/NetworkManager/conf.d/50-random-mac.conf`) |
| `17:32:02` | `NetworkManager` | `wlan0` `unavailable -> disconnected`; initial scan started |
| `17:32:12` | `kernel` / `wpa_supplicant` | `brcmf_escan_timeout: timer expired`; `CTRL-EVENT-SCAN-FAILED ret=-16` |
| `17:32:14` | `kernel` | First `brcmf_msgbuf_query_dcmd: Timeout on response for query command`; `brcmf_notify_escan_complete: Scan abort failed` |
| `17:32:14`–`17:49:30` | `kernel` | **63** consecutive `brcmf_msgbuf_query_dcmd: Timeout on response for query command` (`-EIO` / `-5`) |
| `17:49:30` | `kernel` / `NetworkManager` / `wpa_supplicant` | **First `-12`**: `do-change-link[7]: failure 12 (Out of memory)`, `brcmf_msgbuf_tx_ioctl: Failed to reserve space in commonring`, `CTRL-EVENT-SCAN-FAILED ret=-12` |
| `17:49:30`–`23:08:30` | `kernel` / `wpa_supplicant` | **562** `CTRL-EVENT-SCAN-FAILED ret=-12` and **707** `Failed to reserve space in commonring` errors until reboot |

Boot `-1` had **0** system suspends (`PM: suspend`) and **0** `oom-killer` events.
Boot `-6` (`Nov 30 20:11:42`) showed the identical sequence: `set-hw-addr (scanning)` (`20:11:44`) -> `brcmf_escan_timeout` (`20:11:56`) -> `brcmf_msgbuf_query_dcmd` timeouts (`20:11:58`–`20:27:09`) -> `Failed to reserve space in commonring` (`20:27:09`).

## 2. Root-Cause Determination

1. **Not DMA/CMA exhaustion**:
   - Measured `/proc/meminfo`: `CmaTotal: 61440 kB`, `CmaFree: 58488 kB`.
   - `brcmf_msgbuf_tx_ioctl()` (`drivers/net/wireless/broadcom/brcm80211/brcmfmac/msgbuf.c`) does not allocate DMA or CMA buffers; it reserves a slot in the pre-allocated `BRCMF_H2D_MSGRING_CONTROL_SUBMIT` ring and copies into `msgbuf->ioctbuf`.
2. **Not a `commonring.c` / `msgbuf.c` ring-accounting bug**:
   - `BRCMF_H2D_MSGRING_CONTROL_SUBMIT_MAX_ITEM` is `64` (`drivers/net/wireless/broadcom/brcm80211/brcmfmac/msgbuf.h`).
   - `brcmf_commonring_reserve_for_write()` (`drivers/net/wireless/broadcom/brcm80211/brcmfmac/commonring.c`) requires `available > 1`, allowing **63** unconsumed control submissions (`w_ptr` advancing while `r_ptr == 0`).
   - Once `brcmf_commonring_write_complete()` advances `w_ptr` and rings the doorbell, firmware owns the submitted entries; rolling back `w_ptr` on timeout would desynchronize the shared ring.
3. **Cause: BCM4375 firmware stall**:
   - After `set-hw-addr (scanning)` + initial `escan`, BCM4375 firmware stopped responding to `escan` and all control `dcmd`s and never advanced `r_ptr` on `h2d_ctl_submit`.
   - After **63** `brcmf_msgbuf_query_dcmd` timeouts (`-5`), `available == 1` (`w_ptr == 63, r_ptr == 0`), so the 64th and all subsequent control requests fail immediately in `brcmf_commonring_reserve_for_write()` with `-ENOMEM` (`-12`).

## 3. Mitigation Files

- `Documentation/beyond1lte/90-beyond1lte-wifi.conf` -> `/etc/NetworkManager/conf.d/90-beyond1lte-wifi.conf`:
  sets `wifi.scan-rand-mac-address=no` (`[device]`) and `wifi.powersave=2` (`[connection]`).
- `Documentation/beyond1lte/beyond1lte-wifi-watchdog` -> `/usr/local/sbin/beyond1lte-wifi-watchdog`:
  monitors `journalctl` for sustained scan failures (`CTRL-EVENT-SCAN-FAILED`, including `ret=-5`, `ret=-12`, `ret=-16`, and `brcmf_cfg80211_scan: scan error`) and post-resume stalls (`operstate != up` and no `CTRL-EVENT-CONNECTED` for `>60s` after `PM: suspend exit` / `PM: resume from suspend-to-idle`), coalesces duplicate messages per scan (`1.5s`), and on `3` failures within `180s` (`180s` cooldown) disables NetworkManager Wi-Fi radio, unloads `brcmfmac_wcc` (or other `brcmfmac_*` vendor submodules) + `brcmfmac`, reloads `brcmfmac`, and re-enables NetworkManager Wi-Fi radio. Also provides `--restore` (reload + `nmcli radio wifi off/on` + connection/ping verification with retry) serialized via `/run/beyond1lte-wifi-watchdog.lock`.
- `Documentation/beyond1lte/beyond1lte-wifi-watchdog.service` -> `/etc/systemd/system/beyond1lte-wifi-watchdog.service`.
- `Documentation/beyond1lte/beyond1lte-wifi-resume.service` -> `/etc/systemd/system/beyond1lte-wifi-resume.service`:
  systemd sleep resume hook (`After=sleep.target systemd-suspend.service ... NetworkManager.service`, `WantedBy=suspend.target ...`) executing `beyond1lte-wifi-watchdog --restore`.
- `Documentation/beyond1lte/install-beyond1lte-wifi-watchdog`: installs config, script, and systemd units (supports `DESTDIR`, `--no-enable`, `--force`).
- `Documentation/beyond1lte/test-beyond1lte-wifi-watchdog`: unit tests (`16` tests) with mock `journalctl`, `modprobe`, `nmcli`, `ping`, `/proc/modules`, sysfs, lockfile/retry coverage, and `DESTDIR` install.

## 4. Post-`s2idle` Resume Trap & Driver Fix (Issue #234)

### Measured Failure Mode (`mb013`, `7.2.0-rc2-g61a8083e436f`)
1. On `s2idle` resume, BCM4375 (`shared->version = 7`, `flags = 0x30040007`, `use_mailbox = 0`) entered D3 during suspend (`BRCMF_H2D_HOST_D3_INFORM` + `BRCMF_D2H_DEV_D3_ACK`) and took the hot-resume path in `brcmf_pcie_pm_leave_D3()`.
2. Firmware console reads on `brcmf_msgbuf_query_dcmd` timeout showed the BCM4375 RSDB firmware (`18.38.8.5`, `FWID 01-86a33162`) intermittently hitting an unrecoverable ThreadX `TRAP 4` (`pc 1c34fe, lr 1c34f1, dfsr 80d, dfar 0`) during the post-resume `escan`, leaving `brcmf_escan_timeout` and all subsequent `dcmd`s failing with `-5` (`-EIO`), later `-12` (`-ENOMEM`).
3. Re-tested with `BRCMF_H2D_HOST_D0_INFORM` enabled for msgbuf and `mpc=0` forced across init/suspend/resume; `TRAP 4` still occurred (`mpc0_cycle=5`).
4. `nmcli radio wifi off/on` immediately after `modprobe brcmfmac` also aborted the initial `escan` mid-flight and triggered the same `TRAP 4`; ordering `nmcli radio wifi off` before `modprobe -r` and `nmcli radio wifi on` after `modprobe brcmfmac` eliminates this race.

### Kernel Fix (`drivers/net/wireless/broadcom/brcm80211/brcmfmac/pcie.c`)
- In `brcmf_pcie_pm_leave_D3()`, skip hot resume for `BRCM_CC_4375_CHIP_ID` and fall through to `cleanup:` (clean reset and firmware re-probe).

### Suspend Test Workflow Requirement (Issue #222)
- Never run suspend/resume tests without `beyond1lte-wifi-watchdog.service` and `beyond1lte-wifi-resume.service` active.
- After every `rtcwake -m mem` cycle, verify `wlan0` is `operstate=up`, NetworkManager `connected`, and uplink `ping` succeeds (invoking `/usr/local/sbin/beyond1lte-wifi-watchdog --restore` if not yet restored) before starting the next step.

### Measured On-Device Proof (`mb013`)
- Unit tests (`./Documentation/beyond1lte/test-beyond1lte-wifi-watchdog`): `16/16` passed.
- `5` consecutive `rtcwake -m mem -s 5` cycles with the `pcie.c` `cleanup:` resume fix: `5/5` passed (`rtcwake_rc=0`), `wlan0` reconnected and `ping -c 1 -W 2 1.1.1.1` succeeded in `5.00s`–`6.00s` per cycle (`6.00s, 5.00s, 5.00s, 5.00s, 5.00s`), `0` firmware traps.
- `2` consecutive `systemctl suspend` cycles (with `rtcwake -m no -s 5`): `2/2` passed via `beyond1lte-wifi-resume.service`, full cycle + `wlan0` + uplink ping restored in `16.00s` each.

## 5. Debian trixie `7.3.8` Verification (Issue #524)

### Root Cause on `7.3.8-gc995bd4f10cc` (boot `8a32bf1e-34ee-4966-9341-fa0036eb26c4`)
- `/etc/NetworkManager/conf.d/` was empty on the Debian trixie rootfs; `90-beyond1lte-wifi.conf` was not installed.
- Immediately after `brcmfmac` probed (at boot and again after module reload), NetworkManager ran `set-hw-addr (scanning)` on `wlp1s0`, triggering the same BCM4375 RSDB firmware stall (`brcmf_escan_timeout` -> 63x `brcmf_msgbuf_query_dcmd` `-5` -> `Failed to reserve space in commonring` `-12`).
- Installing `Documentation/beyond1lte/90-beyond1lte-wifi.conf` to `/etc/NetworkManager/conf.d/90-beyond1lte-wifi.conf`, reloading `brcmfmac`, and restarting NetworkManager restored scanning (`27` APs), DHCP, and SSH over Wi-Fi immediately on the running kernel.

### Separate Finding: `madera` IRQ 128 Storm (Unrelated to Wi-Fi)
- IRQ 128 is `gpa2 2 Level madera IRQ` (`CS47L93` on `spi2.0`, `100001` IRQs, `spi-s3c64xx` `200002` IRQs, disabled at boot). PCIe/Wi-Fi is IRQ 137 (`GIC-0 285`, active). `brcmf_c_preinit_dcmds` succeeded both during the storm and after IRQ 128 was disabled.
- Live `spi2.0` regmap read while runtime-active on `7.3.8-gc995bd4f10cc` showed `MADERA_IRQ1_STATUS_1` (`0x1800`) = `0x0080` (`MADERA_BOOT_DONE_EINT1`), `MADERA_IRQ1_RAW_STATUS_1` (`0x1880`) = `0x0080`, `MADERA_IRQ1_MASK_1` (`0x1840`) = `0x1200` (bit 7 unmasked), and `gpa2-2` held `lo`. `madera_irq_chip` (`drivers/irqchip/irq-madera.c`) starts at `MADERA_IRQ1_STATUS_2` (`0x1801`), so `regmap_irq_thread()` never reads or clears `0x1800`.
- `exynos9820-beyond1lte.dts` also lacked `clocks = <&s2mps19_osc S2MPS11_CLK_BT>; clock-names = "mclk2";` on `cs47l93: codec@0` (present on `beyond2lte`, #267/#268). Wiring `mclk2` cleared the `Missing MCLK2` warning (`s2mps19_bt` `enable_count=1`, `32768 Hz`), while IRQ 128 still fired at boot, proving `mclk2` is unrelated to the storm.

### Measured On-Device Proof (`mb013`, `7.3.8-g096d34b20b7b`, boot `26700262-1c8a-462c-9415-5ebf0a664a40`)
- Built on host with LLVM 17.0.6 (`beyond2lte_defconfig`, commit `096d34b20b7b`), installed as separate entry `/boot/loader/entries/k7.3.8-g096d34b20b7b.conf` with matching XZ/CRC32 initramfs (`initramfs-7.3.8-g096d34b20b7b-fw`) and modules. Existing entries (`debian-s10.conf`, `issue34.conf`, `fsck.conf`, `safemode.conf`, `k7.3.8-gc995bd4f10cc.conf`) left untouched; `loader.conf` backed up to `/boot/loader/loader.conf.bak-524`.
- `tainted=0`, `systemctl --failed`: `0 loaded units listed`, `ramoops@fd910000` active, AppArmor enabled, `S10` and `S10Mic` sound cards registered.
- Wi-Fi (`wlp1s0`): connected automatically at boot, `26` networks scanned, `0` `set-hw-addr` entries in `NetworkManager` journal, `0` `brcmf_escan_timeout`/`brcmf_msgbuf_query_dcmd`/`commonring` errors in `dmesg`, IRQ 137 active (`817` interrupts), default gateway ping `3/3` (`0%` loss, avg `14.466 ms`), SSH over Wi-Fi succeeded.
- `s2mps19_bt` (`mclk2`): `enable_count=1`, `32768 Hz` bound to `spi2.0`; `Missing MCLK2` warning absent.
- `irq 128: nobody cared` still triggered at `12.66 s` (`100001` IRQs), tracked separately from #524.

## 6. Boot `9b0ece38` Re-measurement & `wlp1s0` Auto-Detection (Issue #209)

- Boot `9b0ece38` (`7.3.8-g096d34b20b7b`, `2026-12-20 18:35:54`–`22:22:25 CET`): `90-beyond1lte-wifi.conf` **was** already loaded by NetworkManager (`0` `set-hw-addr` entries, `0` `PM: suspend`, `0` CMA/OOM/AER errors, `192 MiB` CMA reserved).
- BCM4375/5 RSDB firmware (`18.38.8.5`, `FWID 01-86a33162`) still stalled on the initial scan: `18:36:06` `CTRL-EVENT-SCAN-FAILED ret=-16` + `brcmf_escan_timeout: timer expired`, `18:36:08`–`18:38:13` **63**× `brcmf_msgbuf_query_dcmd: Timeout on response for query command`, `18:38:13` first `brcmf_msgbuf_tx_ioctl: Failed to reserve space in commonring` (`-12`). Totals: `1` `brcmf_escan_timeout`, `63` `dcmd` timeouts, `141` `commonring` errors, `131` `scan error (-12)` (`148` total `scan error`).
- Three `CTRL-EVENT-SCAN-FAILED` events occurred in `21 s` (`18:36:06`, `18:36:21`, `18:36:27`), before the ring exhausted at `18:38:13`.
- Debian 13 (trixie) renames `wlan0` -> `wlp1s0` (`brcmfmac` driver symlink). `beyond1lte-wifi-watchdog` previously hardcoded `wlan0` (reporting `iface=wlan0`, `iface_present=no`, `iface_operstate=missing`). Updated `beyond1lte-wifi-watchdog` to auto-detect the `brcmfmac` netdev from `/sys/class/net/*/device/driver` (falling back to `wlan0`, overridable via `BEYOND1LTE_IFACE`).
- Cross-boot check (`mb013`): stalls occurred in `5/10` boots (`-8`, `-7`, `-5`, `-4` without `90-beyond1lte-wifi.conf`, and `-2` with `90-beyond1lte-wifi.conf`); boots `-9`, `-6`, `-3`, `-1`, and `0` (`7.3.8-g0860dabd419c`) had `0` scan errors.
- On-device `--reload` verification (`mb013`, `7.3.8-g0860dabd419c`, boot `1ba5c11c`, `2026-12-21T01:48:19+01:00`):
  - `sudo /usr/local/sbin/beyond1lte-wifi-watchdog --reload`: `rc=0`, `5 s` reload (`nmcli radio wifi off` -> `modprobe -r brcmfmac_wcc brcmfmac` -> `modprobe brcmfmac` -> `wlp1s0 reappeared` -> `nmcli radio wifi on`).
  - `wlp1s0` reconnected in `8 s` total downtime (`operstate=up`, `nmcli=connected`).
  - `ping -c 3 -W 2 1.1.1.1`: `3/3`, `0%` loss, `min/avg/max/mdev = 17.665/24.876/33.275/6.427 ms`.
  - Firmware `BCM4375/5` `18.38.8.5` (`FWID 01-86a33162`) reloaded cleanly; `0` `escan_timeout`/`dcmd` timeout/`commonring`/`scan error`/`TRAP` lines; `beyond1lte-wifi-watchdog.service` remained `active`.

## 7. Incident `1de669cc` Analysis, PCIe/Power-Cycle Tests, Reboot Escalation, and Console Loglevel (Issue #209)

### Incident `1de669cc` (`mb013`, `7.3.8-g0860dabd419c`, `2026-12-21 02:01:30`–`16:55:54 CET`)
- Stall began `25 s` after boot (`02:01:55` `brcmf_escan_timeout`). `beyond1lte-wifi-watchdog` ran `3` module reloads:
  - Reload #1 (`02:02:25`, `phy0 -> phy1`): failed (`escan_timeout` at `02:02:52`).
  - Reload #2 (`02:05:47`, `phy1 -> phy2`): recovered (`CTRL-EVENT-CONNECTED` at `02:05:54`).
  - Reload #3 (`14:15:20`, `phy2 -> phy3`, after a `14:14:29` `dbus.service` restart restarted `NetworkManager`): failed (`escan_timeout` at `14:15:37`).
- **Why watchdog stopped reloading after `14:15:27`**: `wpa_supplicant` exponential backoff capped at `121 s` (`14:20:26`, `14:22:27`, `14:24:28`, ...). With the previous `threshold=3` in `window=180 s`, at most `2` events ever fell in one window, so the watchdog never triggered again.
- Counts: `122` `scan error` lines (`84` × `-5`, `38` × `-12`), `52` `Failed to reserve space in commonring`.
- Priority breakdown of `brcmf`/`ieee80211` kernel messages in boot `1de669cc`: `1531` × `PRIORITY=3` (`KERN_ERR`), `5` × `PRIORITY=4`, `18` × `PRIORITY=6` (the `2` `PRIORITY=0` kernel lines in the boot were unrelated `madera` `Disabling IRQ #128`). Because cmdline had `loglevel=7`, all `KERN_ERR` lines printed over `deck`.

### Healthy-Baseline Recovery Tests (`mb013`, `7.3.8-g0860dabd419c`, boot `33aa6d43`)
Both tests below ran on a **healthy baseline** (`brcmf_errors_before=0`, `tainted=0`), NOT on an active stall; they do **not** prove recovery from an actual BCM4375 firmware stall.

| Test | Sequence | Power dropped? | Reappear | Total downtime | `ping 1.1.1.1` | Post state |
| --- | --- | --- | --- | --- | --- | --- |
| A: PCIe `remove`/`rescan` | `nmcli radio wifi off` -> `remove` `0000:01:00.0` -> `1 s` -> `/sys/bus/pci/rescan` -> `nmcli radio wifi on` | No (`wlan_reg_on` stayed `enabled`, `users=1`, `gpg0-5 out hi`, root port `2.5 GT/s PCIe`) | `4.75 s` | `7.89 s` | `3/3`, `0%` loss, `12.988/18.733/28.511 ms` | `tainted=0`, `0` errors |
| B: WLAN supply power cycle | `nmcli radio wifi off` -> `modprobe -r brcmfmac_wcc brcmfmac` -> `modprobe -r pcie_exynos9820` -> `1 s` -> `modprobe pcie_exynos9820` -> `nmcli radio wifi on` | Yes (`wlan_reg_on` `disabled`, `users=0`, `gpg0-5 out lo`, `[bus 00-01]` released) | `6.60 s` | `10.27 s` | `3/3`, `0%` loss, `13.931/21.393/27.657 ms` | `tainted=0`, `0` errors, `hci0` intact |

During Test B, `modprobe pcie_exynos9820` re-enabled `wlan_reg_on` (`200 ms` startup delay), re-trained `PCIe Gen.1 x1 link up (ltssm 11, try 0, dstate 0)`, and udev auto-loaded `brcmfmac` (`BCM4375/5 18.38.8.5 FWID 01-86a33162`). One benign DW-PCIe message appeared (`can not insert [bus 01-ff] under [bus 00-01]`).

### Watchdog Verification & Reboot Escalation
- Updated `Documentation/beyond1lte/beyond1lte-wifi-watchdog` and `Documentation/beyond1lte/beyond1lte-wifi-watchdog.service` (`StateDirectory=beyond1lte-wifi-watchdog`):
  - Default sliding window raised `180 s` -> `300 s` so `121 s` `wpa_supplicant` backoff still hits `threshold=3` (`242 s < 300 s`).
  - Added post-reload health verification (`verify_timeout=90 s`):
    - Reload succeeds when `operstate == "up"` + NetworkManager `connected` (with no scan/dcmd failure), or when `CTRL-EVENT-SCAN-RESULTS` arrives with no failure (out of AP range).
    - Reload fails when `modprobe`/interface wait fails immediately, or when `verify_timeout` expires unverified (also tracking kernel `brcmf_escan_timeout` and `brcmf_msgbuf_query_dcmd` timeout lines during verification).
  - After failed reload #1, schedules retry reload #2 after `retry_delay=30 s` (bypassing `cooldown=180 s` and avoiding the `121 s` backoff trap).
  - After `max_failed_reloads=2` consecutive failed reloads, runs `os.sync()` and escalates to `systemctl reboot` (configurable via `BEYOND1LTE_REBOOT_CMD`).
  - Persistent `RebootGuard` (`/var/lib/beyond1lte-wifi-watchdog/state.json`, atomic `fsync` + `os.replace`) suppresses reboot escalation if `consecutive_reboots >= 2` or `>= 2` reboots occurred within `3600 s` (retains future timestamps conservatively if RTC jumps backwards). A healthy connection/verification clears `consecutive_reboots` while keeping the hourly rate limit.
  - `./Documentation/beyond1lte/test-beyond1lte-wifi-watchdog`: `Ran 26 tests, OK` (includes end-to-end mock subprocess tests for 2-reload -> reboot and loop-guard suppression).
- Installed live via `sudo ./Documentation/beyond1lte/install-beyond1lte-wifi-watchdog`; service `active` and `enabled`.

### Console Loglevel
- Live: `sysctl -w kernel.printk="3 4 1 7"`; verified `kernel/printk/printk.c` (`level >= console_loglevel` suppressed, so `PRIORITY=3` `KERN_ERR` does not draw on console while `EMERG`/`ALERT`/`CRIT` remain visible). Injected `<3>` marker to `/dev/kmsg`: recorded in `journalctl -b 0 -k`, absent from `/dev/vcs1` and `/dev/vcs7`.
- Persistent: backed up to `/boot/loader/entries-backup-209/` (outside `entries/`) and changed `loglevel=7` -> `loglevel=3` only on `debian-s10.conf` and active default `k7.3.8-g0860dabd419c.conf` (`init/main.c` `loglevel()` sets `console_loglevel`). Recovery entries (`issue34.conf`, `safemode.conf`, `fsck.conf`) and `loader.conf` verified unchanged via SHA256.
- Remaining limitations:
  - Test A and Test B were healthy-baseline tests; real-stall recovery without reboot is still unmeasured.
  - 72 h uptime acceptance criterion is not yet met.

## 8. Post-Reboot Verification & Live Watchdog Escalation (Issue #209)

### Live Reboot Escalation (`mb013`, `7.3.8-g0860dabd419c`, boot `082df7b9`, `2026-12-21 17:24:36`–`17:29:07 CET`)
- After the controlled reboot from `33aa6d43`, boot `082df7b9` booted with `loglevel=3` and hit a real BCM4375 stall on `phy0` (`17:24:48` `brcmf_escan_timeout`, `CTRL-EVENT-SCAN-FAILED ret=-16`, then `brcmf_msgbuf_query_dcmd` timeouts and `scan error (-5)`).
- `beyond1lte-wifi-watchdog` ran end-to-end on the real stall:
  - `17:25:02`: `threshold=3` in `window=300 s` -> reload #1 (`phy0 -> phy1`, done `17:25:10`).
  - `17:25:20`: `phy1` stalled (`brcmf_escan_timeout`, `CTRL-EVENT-SCAN-FAILED ret=-16`, `scan error (-5)`).
  - `17:26:40`: `verify_timeout=90 s` expired (`1/2`); retry scheduled in `30 s`.
  - `17:27:10`: reload #2 (`phy1 -> phy2`, done `17:27:20`).
  - `17:27:34`: `phy2` stalled (`brcmf_escan_timeout`, `scan error (-5)`).
  - `17:28:51`: verification failed `2/2`; `RebootGuard` persisted `consecutive_reboots=1` (`1797870531.1262963`) and escalated to `systemctl reboot` (`17:29:07` journal stopped).
- Totals in `082df7b9`: `3` `brcmf_escan_timeout`, `27` `brcmf_msgbuf_query_dcmd` timeouts, `0` `Failed to reserve space in commonring`, `13` `scan error (-5)`, `15` `CTRL-EVENT-SCAN-FAILED`.
- PCIe `remove`/`rescan` and `pcie_exynos9820` power cycle were not run on `082df7b9` because the watchdog escalated autonomously.

### Post-Reboot State (`mb013`, `7.3.8-g0860dabd419c`, boot `656af77f`, `2026-12-21T17:35:55+01:00`)
- `/proc/cmdline`: `loglevel=3` persisted (`loglevel=7` absent); `/proc/sys/kernel/printk`: `3 4 1 7`; `tainted=0`; `systemctl --failed`: `0`.
- `wlp1s0`: `operstate=up`, `nmcli` `wlp1s0:wifi:connected`, `wifi.scan-rand-mac-address=no`, `wifi.powersave=2`; `ping -c 3 -W 2 1.1.1.1`: `3/3`, `0%` loss, `15.483/19.093/23.194 ms`.
- `brcmfmac`: firmware `BCM4375/5 18.38.8.5` (`FWID 01-86a33162`) loaded cleanly; `0` `brcmf_escan_timeout`/`brcmf_msgbuf_query_dcmd`/`commonring`/`scan error`/`TRAP`, `0` `CTRL-EVENT-SCAN-FAILED`, `0` `PRIORITY=0..3` `brcmf`/`wlp1s0`/`ieee80211` lines in boot `656af77f`.
- `beyond1lte-wifi-watchdog.service`: `active`, `enabled`, `NRestarts=0` (installed script & unit match repo).
- `RebootGuard` (`/var/lib/beyond1lte-wifi-watchdog/state.json`): `{"consecutive_reboots": 0, "reboot_timestamps": [1797870531.1262963]}` (cleared at `17:30:05 CET` after healthy connection).
- `watchdog0` (`S3C2410 Watchdog`): `state=active`, `timeout=60`, `timeleft` sampled `50`/`54`/`51`/`48`/`52`/`45` s, `bootstatus=0`, `nowayout=0`.
- Boot entry diffs vs `/boot/loader/entries-backup-209/` confirm only `loglevel=7` -> `loglevel=3` changed in `debian-s10.conf` (`a526f777...`) and `k7.3.8-g0860dabd419c.conf` (`61f9e09f...`); recovery entries (`issue34.conf` `7e189ecd...`, `safemode.conf` `c150f9d6...`, `fsck.conf` `53310a89...`) and `loader.conf` (`4388bb20...`) untouched.
- Full evidence recorded on issue `#209` (comment `7919302750`). Issue remains open until the 72 h uptime criterion is met.

## 9. Recovery Ladder Between Module Reload and Reboot (Issue #209)

### WLAN Supply, Reset, and Control Inventory (`mb013`, `exynos9820-beyond1lte.dts`)
- **Regulator**: `wlan_pwr: regulator-wlan` (`regulator-fixed`, `regulator-name = "wlan_reg_on"`, `gpio = <&gpg0 5 GPIO_ACTIVE_HIGH>`, `enable-active-high`, `startup-delay-us = <200000>`). Consumer: `&pcie_wifi` (`13f00000.pcie`, `vpcie-supply = <&wlan_pwr>`).
- **PERST# reset GPIO**: `reset-gpios = <&gpf2 2 GPIO_ACTIVE_LOW>` (`gpiochip19` `gpf2-2`, held `out hi ACTIVE LOW` when linked up, asserted during `exynos9820_pcie_host_deinit()` / `stop_link()`).
- **Sysfs / debugfs / userspace controls**:
  - `/sys/class/regulator/regulator.3/` (`name=wlan_reg_on`): `state` and `num_users` are read-only (`0444`); no `reg-userspace-consumer` DT node.
  - `/sys/kernel/debug/regulator/wlan_reg_on/`: read-only (`open_count`, `use_count`, `bypass_count`).
  - `gpg0-5` GPIO: exclusively owned by kernel `reg-fixed-voltage` (`regulator-wlan`); cannot be claimed by userspace `gpiod` while bound.
  - `/sys/class/rfkill/rfkill0`: `hci0` (`bluetooth`). `phy*` wlan rfkill only toggles cfg80211 state and does not drop `wlan_reg_on`.
  - `/sys/bus/platform/drivers/exynos9820-pcie/`: `.suppress_bind_attrs = true` in `drivers/pci/controller/dwc/pcie-exynos9820.c` (no `bind`/`unbind` sysfs files).
  - `/sys/bus/pci/devices/0000:01:00.0/remove` + `/sys/bus/pci/rescan`: writeable (`0220`/`0200`); unbinds/removes and re-enumerates `0000:01:00.0` (`wlan_reg_on` stays `enabled`).
  - `modprobe -r pcie_exynos9820` + `modprobe pcie_exynos9820`: calls `exynos9820_pcie_host_deinit()` -> asserts `PERST#`, disables PHY in PMU, calls `regulator_disable(ep->vpcie)` (drops `wlan_reg_on` to `disabled`/`users=0`); reload re-enables `wlan_reg_on` (`200 ms` delay), retrains PCIe Gen1 x1 link, and udev auto-loads `brcmfmac` (watchdog falls back to explicit `modprobe brcmfmac` if not auto-loaded).

### Ladder Implementation & Budget (`Documentation/beyond1lte/beyond1lte-wifi-watchdog`)
- Default recovery ladder: `reload` -> `reload` -> `pcie_reset` -> `power_cycle` -> `reboot` (configurable via `BEYOND1LTE_RECOVERY_LADDER`, steps validated against `reload,pcie_reset,power_cycle`).
- `DEFAULT_MAX_FAILED_RELOADS = 2` is preserved (module reload still gets 2 attempts before escalating to PCIe reset and power cycle).
- Worst-case time budget before reboot (all 4 steps hitting `verify_timeout=90 s` with `retry_delay=30 s` between steps): `4 × 90 s + 3 × 30 s = 450 s` (vs `210 s` for 2 reloads previously).
- New CLI modes: `--pcie-reset` and `--power-cycle` (both wrapped with `nmcli radio wifi off/on` and serialized with `recovery_lock`). `--status` reports `pcie_module`, `pci_device_present`, `wlan_regulator` (discovered dynamically by name `wlan_reg_on`), and `recovery_ladder`.
- Offline tests (`./Documentation/beyond1lte/test-beyond1lte-wifi-watchdog`): `Ran 34 tests in 11.050s, OK` (`26` existing + `8` new ladder/regulator/PCIe/power-cycle tests).
- Installed via `sudo ./Documentation/beyond1lte/install-beyond1lte-wifi-watchdog`; `beyond1lte-wifi-watchdog.service` `active` and `enabled` (`ladder=reload,reload,pcie_reset,power_cycle`).

### Natural Stall Observed (`mb013`, boot `656af77f`, `17:47:30 CET`)
- Real BCM4375 stall on `phy0`: `brcmf_escan_timeout`, `brcmf_msgbuf_query_dcmd` timeout, `scan error (-5)`.
- Watchdog triggered `reload` at `17:47:45`, `wlp1s0` reappeared at `17:47:52` (`7 s`), health verified at `17:48:00` (`15 s` total). `phy1` later logged `1×` `brcmf_psm_watchdog_notify` (`17:51:58`, recovered in-driver).

### Synthetic Fault Measurements (`mb013`, `7.3.8-g0860dabd419c`, boot `656af77f`)
Because no real stall was active during step testing, each step below was triggered after a **synthetic** fault (`echo 0000:01:00.0 > /sys/bus/pci/drivers/brcmfmac/unbind`, confirming `wlp1s0` absent and `ping` `rc=2`). These results validate the ladder mechanics and recovery timings, NOT recovery from a wedged BCM4375 firmware.

| Step (synthetic unbind) | Cmd time | Connect wait | Total recovery | Scan APs | `ping 1.1.1.1` | `brcmf`/scan errs | `wlan_reg_on` | Post state |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `--reload` (`phy1 -> phy2`) | `3.67 s` | `3.21 s` | `6.88 s` | `31` (`rc=0`) | `3/3`, `0%`, `12.639/64.352/165.552 ms` | `0` | stayed `enabled`/`users=1` | `tainted=0`, `hci0=1`, wd `active` |
| `--pcie-reset` (`phy2 -> phy3`) | `3.74 s` | `2.83 s` | `6.58 s` | `39` (`rc=0`) | `3/3`, `0%`, `12.361/39.350/61.352 ms` | `0` | stayed `enabled`/`users=1` (`gpg0-5 out hi`) | `2.5 GT/s PCIe x1`, `tainted=0`, `hci0=1`, wd `active` |
| `--power-cycle` (`phy3 -> phy4`) | `4.07 s` | `2.86 s` | `6.93 s` | `30` (`rc=0`) | `3/3`, `0%`, `11.716/66.960/175.905 ms` | `0` | `enabled/1` -> `disabled/0` -> `enabled/1` | `ltssm 11`/`2.5 GT/s PCIe x1`, `tainted=0`, `hci0=1`, wd `active` |

Notes on `--power-cycle`: `pcie_exynos9820` re-trained `PCIe Gen.1 x1 link up (ltssm 11, try 0, dstate 0)`, re-enabled IRQ 137, and udev auto-loaded `brcmfmac` (`BCM4375/5`). One benign DW-PCIe message appeared (`can not insert [bus 01-ff] under [bus 00-01]`).

### Remaining Limitations (Issue #209 Kept Open)
- Real BCM4375 firmware stall recovery via `--pcie-reset` and `--power-cycle` is still unmeasured (validated on synthetic driver-unbind only).
- 72 h uptime acceptance criterion is not yet met.

## 10. Live `--pcie-reset` & `--power-cycle` Measurements (Boot `18f6e26f`, Issue #209)

Measured on `mb013` (`beyond1lte`, Debian 13 trixie), kernel `7.3.8-g0860dabd419c` (`tainted=0`, `loglevel=3`, `printk=3 4 1 7`), boot `18f6e26f-168e-468a-bf1b-e657d96eeeb3`, running the current watchdog (`ladder=reload,pcie_reset,power_cycle,reload` with immediate reboot after the 2nd failed `reload`, PR #539; byte-identical to `/usr/local/sbin/beyond1lte-wifi-watchdog`).

### Safety Preconditions
- Recovery entries verified unchanged and bootable: `issue34.conf` (`7e189ecd...`), `safemode.conf` (`c150f9d6...`), `fsck.conf` (`53310a89...`), `loader.conf` (`4388bb20...`).
- `watchdog0` active and fed (`timeleft` replenishing: `47, 44, 57, 54`).
- `beyond1lte-wifi-watchdog.service` active/enabled; `deck-idle-blank.service` (`debian` user) active.
- Prior boot activity recorded earlier in `18f6e26f`: `phy0` logged `1×` `brcmf_psm_watchdog_notify` (`22:31:18`); an earlier `--pcie-reset` (`22:34:51`–`22:34:56`, `phy0 -> phy1`) was clean; an earlier `--power-cycle` (`22:35:19`–`22:35:24`, `phy1 -> phy2`) hit a real `brcmf_escan_timeout` stall at `22:35:37` (`+13 s`) that the watchdog recovered at `step 1/4: reload` (`22:35:41`–`22:35:55`, `14 s`, `phy2 -> phy3`).

### Controlled Step Measurements (Non-Unbind, Live Device)

| Step | Cmd (`rc=0`) | `operstate=up` | NM `connected` | `ping -c 3 -W 2 1.1.1.1` | Firmware line | Kernel `brcmfmac` error delta | Post state |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `--pcie-reset` (`phy3 -> phy4`, `22:37:48`) | `4.68 s` | `7.29 s` | `7.61 s` | `3/3`, `0%`, `23.069/34.250/52.535/13.035 ms` (`9.68 s` total) | `BCM4375/5` `18.38.8.5` (`FWID 01-86a33162`) | `0` (`escan 1->1`, `dcmd 6->6`, `commonring 0->0`, `scan error 0->0`, `TRAP 0->0`) | `2.5 GT/s PCIe x1`, `tainted=0`, wd `active` |
| `--power-cycle` (`phy4 -> phy5`, `22:38:13`) | `4.97 s` | `None` at `60 s` (stalled `+10 s`) | `None` at `60 s` (stalled `+10 s`) | `rc=2` at `60.30 s`; post-watchdog `3/3`, `0%`, `67.257/89.650/116.958/20.585 ms` | `BCM4375/5` `18.38.8.5` (`FWID 01-86a33162`) ×2 (`phy5`, then `phy6`) | `escan +1`, `Scan abort +1`, `dcmd +8`, `scan error (-5) +4`, `commonring 0`, `TRAP 0` | `wlan_reg_on` `enabled/1 -> disabled/0 -> enabled/1`, `ltssm 11`/`2.5 GT/s x1`, `hci0=1`, `tainted=0`, wd `active` |

### Real Stalls Observed & Watchdog Ladder Recovery
No debugfs fault-injection hook exists (`/sys/kernel/debug/brcmfmac/` absent), so no synthetic stall was injected. However, **both** `--power-cycle` runs on boot `18f6e26f` triggered the known stochastic BCM4375 RSDB initial-`escan` firmware stall (`10–13 s` after firmware load, `0` `commonring`, `0` `TRAP`):
1. `phy2` (`22:35:37` `brcmf_escan_timeout`, `22:35:39` `Scan abort failed` + `query_dcmd` timeout, `22:35:41` `query_dcmd` timeout): watchdog triggered `step 1/4: reload` at `22:35:41`, `wlp1s0` reappeared `22:35:52`, `brcmfmac health verified after recovery` at `22:35:55` (`14 s`).
2. `phy5` (`22:38:28` `brcmf_escan_timeout` + `CTRL-EVENT-SCAN-FAILED ret=-16`, `22:38:30` `Scan abort failed` + `query_dcmd` timeout, `scan error (-5)` at `22:38:35`/`22:38:42`/`22:38:52`/`22:39:06`): after the `180 s` post-recovery cooldown from `22:35:41` expired at `22:38:41`, the watchdog counted `22:38:42`, `22:38:52`, `22:39:06` (`3/3`), ran `step 1/4: reload` at `22:39:06`, `wlp1s0` reappeared `22:39:16`, and logged `brcmfmac health verified after recovery` at `22:39:19` (`13 s`).

Post-recovery health (`phy6`): `operstate=up`, NM `connected`, `ping -c 3 -W 2 1.1.1.1` `3/3` (`0%` loss, `10.970/36.353/57.145/19.128 ms`), `RebootGuard` `{"consecutive_reboots": 0, "reboot_timestamps": []}`.

### Remaining Unmeasured (Issue #209 Kept Open)
- Real-stall recovery via `pcie_reset` (`step 2/4`) and `power_cycle` (`step 3/4`) remains unmeasured (both real stalls on `18f6e26f` recovered at `step 1/4: reload`).
- `72 h` uptime acceptance criterion is not yet met.

## 11. False-Healthy Retry Cancellation Fix & Live Watchdog-Driven `pcie_reset` / `power_cycle` (Boot `18f6e26f`, Issue #209)

### Bug Reproduced Live (Pre-fix `3dba90c95064`)
In `ScanStallDetector.check_post_reload()`, the post-verify fallback cleared escalation whenever `connected_ok` was `True`, even when `self.retry_due_at is not None` after a failed step. On a still-associated interface (e.g., `modprobe -r` failure or a post-connect stall timing out verification with `verify_saw_failure=True`), `connected_ok` aborted the scheduled `pcie_reset`/`power_cycle`/`reload` step.

Live reproduction (`Test 2A-repro`, `phy7`, `retry_delay=10 s`, temporary `/run/systemd/system/` drop-in with `modprobe -r` failing once `rc=1`):
- `04:09:11`: `step 1/4: reload` started; `04:09:12`: `modprobe -r brcmfmac_wcc brcmfmac` failed (`rc=1`) -> `scheduling next recovery step (pcie_reset) in 10s`.
- `04:09:15` (`+3 s`): falsely logged `brcmfmac health verified after recovery`, cancelling `pcie_reset`.

### Fix (`cb96700b0f8b`)
- `check_post_reload()`: guard the fallback healthy clear with `self.retry_due_at is None` so a scheduled retry step runs after a failed step.
- `watch_journal()`: guard the early `RebootGuard.record_healthy()` clear with `detector.retry_due_at is None and detector.pending_verify_since is None`.
- Unit test added: `test_connected_ok_does_not_cancel_scheduled_retry_after_failed_step` (`42/42` `OK` in `13.746 s`). Installed to `/usr/local/sbin/beyond1lte-wifi-watchdog` (`cb96700b0f8beea5f6a9c67ac4497c1fecd42910b80a852270554e96fb4fb87e`).

### Live Verification (`mb013`, `7.3.8-g0860dabd419c`, boot `18f6e26f`)

| Test | Trigger / Fault | Steps executed by watchdog | Timing | Result |
| --- | --- | --- | --- | --- |
| Phase 1 (`phy6 -> phy7`, `04:07:39`) | Manual `--power-cycle` | None (no stall) | `5.04 s` cmd | `operstate=up`, NM `connected`, `ping 3/3` (`0%`, `13.394/14.941/17.910 ms`), `0` errors |
| `Test 2A-repro` (`phy7`, `04:09:05`, pre-fix) | `3x CTRL-EVENT-SCAN-FAILED ret=-12`; `modprobe -r` `rc=1` | `1/4 reload` fail -> cancelled at `+3 s` | `04:09:12 -> 04:09:15` | **BUG**: false healthy cleared `pcie_reset` |
| `Test 2A-fixed` (`phy7 -> phy8`, `04:10:52`, post-fix) | `3x CTRL-EVENT-SCAN-FAILED ret=-12`; `modprobe -r` `rc=1` once (`retry_delay=10 s`) | `1/4 reload` fail (`04:10:59`) -> **`2/4 pcie_reset`** (`04:11:10..04:11:15`) | `5 s` step; verified `04:11:18` (`+3 s`) | `0000:01:00.0` removed/rescanned, `ping 3/3` (`0%`, `12.781/16.273/19.969 ms`), `0` errors |
| `Test 2B-fixed` (`phy8 -> phy9`, `04:11:36`, post-fix) | `3x CTRL-EVENT-SCAN-FAILED ret=-12`; `modprobe -r` `rc=1` once + `pcie_reset` `IsADirectoryError` (`retry_delay=8 s`) | `1/4 reload` fail (`04:11:43`) -> `2/4 pcie_reset` fail (`04:11:54`) -> **`3/4 power_cycle`** (`04:12:02..04:12:12`) | `10 s` step; verified `04:12:15` (`+3 s`) | `wlan_reg_on` `enabled/1 -> disabled/0 -> enabled/1`; cleared `3x brcmf_msgbuf_query_dcmd` + `2x chanspec failed (-5)` on `phy8` during teardown; `ping 3/3` (`0%`, `10.746/11.979/13.183 ms`); `phy9` clean at `+18 s` |
