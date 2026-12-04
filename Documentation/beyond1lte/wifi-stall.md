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
  monitors `journalctl` for repeated scan `ret=-12` (`CTRL-EVENT-SCAN-FAILED ret=-12` / `brcmf_cfg80211_scan: scan error (-12)`), coalesces duplicate messages per scan (`1.5s`), and on `3` failures within `180s` (`180s` cooldown) unloads `brcmfmac_wcc` (or other `brcmfmac_*` vendor submodules) + `brcmfmac` and reloads `brcmfmac`.
- `Documentation/beyond1lte/beyond1lte-wifi-watchdog.service` -> `/etc/systemd/system/beyond1lte-wifi-watchdog.service`.
- `Documentation/beyond1lte/install-beyond1lte-wifi-watchdog`: installs config, script, and systemd unit (supports `DESTDIR`, `--no-enable`, `--force`).
- `Documentation/beyond1lte/test-beyond1lte-wifi-watchdog`: unit tests with mock `journalctl`, `modprobe`, `/proc/modules`, sysfs, and `DESTDIR` install.
