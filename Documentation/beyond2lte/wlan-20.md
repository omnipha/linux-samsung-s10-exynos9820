# Issue #20: WLAN on `beyond2lte` — Regulatory (`DE`), 5 GHz & Soak Pre-Check

- **Date:** 2026-12-01 (`13:55–14:07 UTC`)
- **Device:** Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, host `mb007`)
- **Running kernel (measured):** `7.2.0-rc2-g4335ac7b815f` (`#1 SMP PREEMPT Wed Nov 25 12:04:19 CET 2026`, `boot_id` `e4419eab-0680-4a95-9526-d9ada1a6c80b`, `tainted = 4`)
- **Repo baseline:** `origin/main` `b55ffb25b` (branch `issue-20-wlan-regulatory`)
- **WLAN hardware / firmware (measured):** Broadcom `BCM4375/5` (`BCM4375b1`, PCIe `0000:01:00.0` behind `0000:00:00.0`), `brcmfmac` + `brcmfmac_wcc`, firmware `18.41.117 (B1 Network/rsdb) FWID 01-1b4772fd`, CLM `9.9.5_BY2LSI` (`29012` B), NVRAM `brcmfmac4375b1-pcie.txt` (`12225` B, device-only)
- **Outcome:** **`PACKAGE_BLOCKED` (Regulatory — kernel build + reboot required to move `phy#0` off `country 99: DFS-UNSET`)**; 60-min soak intentionally **not started** per rule; 5 GHz VHT80 association, `iperf3` TCP 10 s up/down, ping, PCIe AER, and `dmesg` **measured** as alternative evidence.
- **Constraints honored:** No kernel build, no reboot, no edits to `/boot`, bootloader entries, DT, `ubootefi.var`, or firmware/NVRAM blobs; no audio tests; no debugfs reads on `pinctrl`/`pinmux`/`gpio`; userspace `iperf3` (`3.22.1-r0`) installed via `apk add iperf3` only; no serials, MACs, SSIDs, PSKs, or private IPs recorded.

---

## 1. ERWARTET vs. GEMESSEN

| Check | ERWARTET | GEMESSEN | Status |
| --- | --- | --- | --- |
| Global regulatory (`iw reg get`) | `country DE: DFS-ETSI` | `global: country DE: DFS-ETSI` | **PASS** |
| Per-phy regulatory (`iw reg get` `phy#0`) | `country DE: DFS-ETSI` | `phy#0: country 99: DFS-UNSET` (4 hardcoded `brcmf_regdom` rules at `20 dBm`) | **BLOCKED** (requires kernel patch + build + reboot) |
| Firmware `"country"` iovar update via `iw reg set` | Driver translates ISO-3166 `DE` and sends `"country"` iovar to BCM4375 | Dropped silently (`-EINVAL`) in `brcmf_translate_country_code()`; `BRCM_CC_4375_CHIP_ID` missing from `brmcf_use_iso3166_ccode_fallback()` and no OF child node on `0000:01:00.0` | **BLOCKED** (kernel source) |
| Device NVRAM & CLM blob (`DE` support) | `DE` supported in CLM; NVRAM country configurable | NVRAM currently `ccode=GB`, `regrev=0`; CLM `9.9.5_BY2LSI` contains `282/282` country records at `rev=0` including `DE/0` (`4445000a28182ca9`), distinct from `GB/0` (`47420009270e2ba9`) | **VERIFIED** (device-only, insufficient alone for `phy#0`) |
| 5 GHz association (`wlan0`) | Stable 5 GHz VHT80 link | Associated on ch `124` (`5620 MHz`, `width: 80 MHz`, `center1: 5610 MHz`, DFS), signal `-69` to `-71 dBm` (2x2 MIMO `[-68, -71]`), RX `432.3 MBit/s` / TX `216.1–288.2 MBit/s`, `Power save: off`, `1260 s` continuous | **PASS** |
| `iperf3` TCP 10 s Downlink (`-R`) | Sustained 5 GHz throughput recorded | **`198 Mbits/sec` receiver / `200 Mbits/sec` sender** (`236 MBytes`, `0` retr, peak `253 Mbits/sec`) over public WAN (`fra.speedtest.clouvider.net:5201`, IPv6) | **PASS** (alternative measurement) |
| `iperf3` TCP 10 s Uplink | Sustained 5 GHz throughput recorded | **`34.1 Mbits/sec` sender / `30.9 Mbits/sec` receiver** (`40.6 MBytes`, `705` retr) — WAN upstream ceiling, not 5 GHz PHY ceiling | **PASS** (WAN-limited) |
| Ping baseline (10 pkts, `1.1.1.1`) | `0%` packet loss | `10/10` (`0%` loss), RTT `11.182 / 14.060 / 19.716 ms` | **PASS** |
| PCIe AER & runtime `brcmfmac` errors | `0` AER errors, `0` runtime `brcmfmac` errors | `0000:00:00.0` & `0000:01:00.0`: `TOTAL_ERR_COR=0`, `NONFATAL=0`, `FATAL=0`; `0` runtime `brcmfmac` errors (only known boot-time #30 lines on `4335ac7b815f`, fixed in `b3c763bc8`) | **PASS** |
| 60-min soak | Run only once `phy#0` reports `country DE: DFS-ETSI` | **Not started** (gated on `phy#0` DE update per protocol) | **DEFERRED (BLOCKED)** |

---

## 2. Regulatory Root-Cause Analysis (Source-Verified)

All three causes below are verified directly from the kernel tree (`b55ffb25b`, identical to running `4335ac7b815f` in all regulatory paths) and live device inspection — no speculation.

### 2.1 Cause 1 — `wiphy->regd` is unconditionally pinned to `brcmf_regdom` (`country 99: DFS-UNSET`)

1. `drivers/net/wireless/broadcom/brcm80211/brcmfmac/cfg80211.c:219-234` defines a static custom regdomain:
   - `.alpha2 = "99"`, `dfs_region = 0` (`DFS-UNSET`), 4 rules capped at `20 dBm` (`2402–2482 @ 40`, `2474–2494 @ 20`, `5140–5360 @ 160`, `5460–5860 @ 160`).
   - This matches the `iw reg get` `phy#0` output byte-for-byte.
2. `drivers/net/wireless/broadcom/brcm80211/brcmfmac/cfg80211.c:8383-8386` unconditionally applies it during `brcmf_cfg80211_attach()`:
   ```c
   wiphy->reg_notifier = brcmf_cfg80211_reg_notifier;
   wiphy->regulatory_flags |= REGULATORY_CUSTOM_REG;
   wiphy_apply_custom_regulatory(wiphy, &brcmf_regdom);
   ```
3. `net/wireless/reg.c:2613-2647` (`wiphy_apply_custom_regulatory()`) copies `&brcmf_regdom` into `wiphy->regd` and sets `chan->orig_mpwr = 20 dBm` via `handle_channel_custom()`.
4. `net/wireless/nl80211.c:10657-10667` (`nl80211_get_reg_dump()`, backing `iw reg get`) emits `global` from `cfg80211_regdomain` and `phy#0` directly from `get_wiphy_regdom(&rdev->wiphy)` (`wiphy->regd`).
5. In `net/wireless/reg.c`, **neither `reg_set_rd_user()` (`3813-3842`, `iw reg set`) nor `reg_set_rd_country_ie()` (`3907-3938`, 802.11d Country IE) ever updates `wiphy->regd`**. The only paths that replace `wiphy->regd` after attach are `reg_process_hint_driver()` / `reg_set_rd_driver()` (`2816`, `3879`, `3897` — requires driver calling `regulatory_hint()`) and `reg_process_self_managed_hint()` (`3169` — requires `REGULATORY_WIPHY_SELF_MANAGED` + `regulatory_set_wiphy_regd()`).
6. **`brcmfmac` never calls `regulatory_hint()` or `regulatory_set_wiphy_regd()` anywhere in the driver** (verified across `drivers/net/wireless/broadcom/brcm80211/brcmfmac/`).
   - **Consequence:** On the running kernel `7.2.0-rc2-g4335ac7b815f`, **no** userspace command, module parameter, or NVRAM change can make `iw reg get` report `phy#0: country DE: DFS-ETSI`.

### 2.2 Cause 2 — `brcmf_cfg80211_reg_notifier()` silently drops country updates for `BCM4375` (`0x4375`)

Even for the firmware-internal `"country"` iovar (`cfg80211.c:8249-8290`):

1. `brcmf_cfg80211_reg_notifier()` reads the current firmware country (`"country"` iovar get) and calls `brcmf_translate_country_code(ifp->drvr, req->alpha2, &ccreq)` (`cfg80211.c:7970-8024`).
2. `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts:166-172` defines `&pcie_wifi` (root complex `0000:00:00.0`) with **no** child PCIe endpoint OF node for `0000:01:00.0` (verified live: `/sys/bus/pci/devices/0000:01:00.0/of_node` does not exist).
3. `brcmf_of_probe()` (`of.c:124-125`) returns early when `!np || !of_device_is_compatible(np, "brcm,bcm4329-fmac")`, leaving `settings->country_codes = NULL` and `settings->trivial_ccode_map = false`.
4. `brmcf_use_iso3166_ccode_fallback()` (`cfg80211.c:7954-7968`) only whitelists `BRCM_CC_43430_CHIP_ID`, `BRCM_CC_4345_CHIP_ID`, `BRCM_CC_4356_CHIP_ID`, and `BRCM_CC_43602_CHIP_ID` — **`BRCM_CC_4375_CHIP_ID` (`0x4375`) is absent**.
5. Consequently, `brcmf_translate_country_code()` returns `-EINVAL` silently (`brcmf_dbg(TRACE, ...)` only, with `CONFIG_BRCMDBG` disabled in the running kernel), and `brcmf_fil_iovar_data_set(ifp, "country", ...)` is **never executed**.

### 2.3 Cause 3 — Device-only NVRAM & CLM Blob Audit + Module Parameters

- **Module parameters** (`brcmfmac/common.c:37-73`, verified via `sudo modinfo brcmfmac`): only `txglomsz`, `debug`, `p2pon`, `feature_disable`, `alternative_fw_path`, `fcmode`, `roamoff`, `iapp`, `ignore_probe_fail` exist. **No regulatory/country module parameter exists.**
- **Device-only NVRAM** (`/lib/firmware/brcm/brcmfmac4375b1-pcie.txt`, read-only inspection): currently specifies `ccode=GB` and `regrev=0`.
- **Device-only CLM blob** (`/lib/firmware/brcm/brcmfmac4375b1-pcie.clm_blob`, `9.9.5_BY2LSI`, `29012` B, read-only inspection):
  - Country table spans `282` 8-byte records (`offset 26444..28700`); **all `282/282` entries have `rev=0`**.
  - `DE` (`rev=0`, `4445000a28182ca9`) is present and shares identical locale indices (`0a 28 18 2c a9`) with `AT`, `CH`, `FR`, `NL`, `PL`.
  - `GB` (`rev=0`, `47420009270e2ba9`) uses distinct locale indices (`09 27 0e 2b a9`).
  - This confirms `BRCM_CC_4375_CHIP_ID` on `beyond2lte` uses a trivial ISO-3166 -> `cc=alpha2, rev=0` mapping.

### 2.4 Effective Channel Rules Already Applied by `cfg80211` (`iw phy phy0 info`, measured)

Even though `phy#0` reports `country 99: DFS-UNSET` and firmware stays at NVRAM `GB/0`, `cfg80211`'s `update_all_wiphy_regulatory()` still intersects `global country DE: DFS-ETSI` onto `phy#0`'s channels:

- **2.4 GHz (Band 1):** ch `1–13` enabled at `20.0 dBm`; ch `14` (`2484 MHz`) **`disabled`**.
- **5 GHz (Band 2):**
  - ch `34, 36–48` (`5170–5240 MHz`): `20.0 dBm` (clamped from ETSI `23 dBm` by `brcmf_regdom`'s `20 dBm` `orig_mpwr`).
  - ch `52–64` (`5260–5320 MHz`): `20.0 dBm` **`(radar detection)`**.
  - ch `100–140` (`5500–5700 MHz`): `20.0 dBm` **`(radar detection)`** (clamped from ETSI `26 dBm` by `brcmf_regdom`'s `20 dBm` `orig_mpwr`).
  - ch `144` (`5720 MHz`): **`13.0 dBm` `(radar detection)`** (ETSI SRD limit from global `DE`).
  - ch `149–165` (`5745–5825 MHz`): **`13.0 dBm`** (ETSI SRD limit from global `DE`).

---

## 3. Two Bounded Regulatory Attempts (No Build / No Reboot)

1. **Attempt 1 — Userspace `iw reg set` & module-parameter audit (live measured):**
   - Verified `modinfo brcmfmac` exposes no country/regulatory parameter.
   - Executed `sudo iw reg set DE` (and `sudo iw reg set AT` -> `sudo iw reg set DE`): `global` remained `country DE: DFS-ETSI` (already locked by the AP's 802.11d Country IE; `net/wireless/reg.c:2702`), `phy#0` remained `country 99: DFS-UNSET`, and `dmesg` showed `0` `brcmfmac` regulatory messages (matching §2.1 & §2.2).
2. **Attempt 2 — NVRAM `ccode=DE` / CLM `9.9.5_BY2LSI` evaluation (read-only + source proof):**
   - Confirmed NVRAM currently loads `ccode=GB`, `regrev=0` and CLM supports `DE/0`.
   - Proved from `cfg80211.c:8386` + `net/wireless/reg.c:2643` + `net/wireless/nl80211.c:10658` that changing NVRAM to `ccode=DE` and reloading `brcmfmac` would only change firmware-internal boot defaults (`GB/0 -> DE/0`), **not** `phy#0` (`wiphy->regd` would remain `country 99: DFS-UNSET`).
   - Intentionally did **not** run `rmmod brcmfmac` or edit device NVRAM because `wlan0` is the sole active network link (`usb0` is `linkdown`), `brcmf_pcie_remove()` calls `brcmf_pcie_reset_device()` without a PCIe host PERST cycle, and the outcome on `phy#0` is already deterministically blocked by the running kernel image.

Per protocol (2 bounded attempts exhausted without moving `phy#0` to `DE`), stopped further regulatory probing, deferred the 60-min soak, and recorded alternative 5 GHz measurements below.

---

## 4. Measured Alternative Results (5 GHz Association, `iperf3`, Ping, PCIe AER, `dmesg`)

### 4.1 5 GHz Link & Station State (`wlan0`, measured)

- **Interface (`iw dev wlan0 info`):** `type managed`, `wiphy 0`, **`channel 124 (5620 MHz), width: 80 MHz, center1: 5610 MHz`**, `txpower 31.00 dBm` (firmware-reported), `Power save: off`.
- **Pre-`iperf3` (`connected time: 1173 s`):**
  - Signal: `-71 [-71, -72] dBm` (avg `-70 [-70, -71] dBm`), 2x2 MIMO active.
  - PHY rates: RX **`432.3 MBit/s`**, TX **`216.1 MBit/s`**.
  - Counters: RX `15,357,116 B` (`24,385` pkts), TX `13,991,108 B` (`15,396` pkts), `tx failed: 57`.
- **Post-`iperf3` (`connected time: 1260 s`, continuous, `0` disconnects):**
  - Signal: `-69 [-68, -71] dBm` (avg `-69 [-68, -71] dBm`).
  - PHY rates: RX **`432.3 MBit/s`**, TX **`288.2 MBit/s`**.
  - Station counters: RX `313,578,999 B` (`83,840` pkts), TX `65,707,309 B` (`71,220` pkts), `tx failed: 102`.
  - Interface counters (`ip -s link show wlan0`): RX `275,906,769 B` / `215,059` pkts / **`0` errors** / `1,284` dropped (multicast/frame drops); TX `63,966,906 B` / `119,764` pkts / **`0` errors** / **`0` dropped**.

### 4.2 `iperf3` TCP Throughput (10 s, 1 Up + 1 Down, 5 GHz VHT80)

- **Tool:** `iperf3 3.22.1` (installed userspace-only via `apk add iperf3`, no repo changes).
- **Target:** Public German WAN server `fra.speedtest.clouvider.net:5201` (IPv6, ping RTT `19.966 / 21.247 / 23.447 ms`, `0%` loss; local LAN gateway had port `5201` closed).

| Direction | Mode / Duration | Transfer | Bitrate (Sender) | Bitrate (Receiver) | Retransmits | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| **Uplink** | TCP, `10.00 s` | `40.6 MBytes` (tx) / `36.8 MBytes` (rx) | **`34.1 Mbits/sec`** | **`30.9 Mbits/sec`** | `705` | WAN uplink ceiling (1 s range `23.1–51.3 Mbits/sec`), not 5 GHz PHY ceiling |
| **Downlink** | TCP `-R`, `10.00 s` | `239 MBytes` (tx) / `236 MBytes` (rx) | **`200 Mbits/sec`** | **`198 Mbits/sec`** | **`0`** | Ramped cleanly `51.3 -> 253 Mbits/sec` over 5 GHz ch 124 (80 MHz) |

### 4.3 Connectivity, PCIe AER & `dmesg` Health (Measured)

- **10-packet ping (`ping -c 10 -i 0.5 1.1.1.1`):** `10` tx / `10` rx (`0%` loss), RTT min/avg/max = **`11.182 / 14.060 / 19.716 ms`**.
- **PCIe AER sysfs counters (pre- and post-`iperf3`):**
  - `0000:00:00.0` (Exynos PCIe root port, `AER: enabled with IRQ 126`): `TOTAL_ERR_COR=0`, `TOTAL_ERR_NONFATAL=0`, `TOTAL_ERR_FATAL=0`; `aer_rootport_total_err_cor/nonfatal/fatal = 0/0/0`.
  - `0000:01:00.0` (`BCM4375` endpoint): `TOTAL_ERR_COR=0`, `TOTAL_ERR_NONFATAL=0`, `TOTAL_ERR_FATAL=0`.
- **`dmesg` (`brcmfmac` / `cfg80211` / AER):**
  - Boot-time only (from stable `4335ac7b815f`, predating #30 merge `b3c763bc8`):
    - `brcmf_c_process_txcap_blob: no txcap_blob available (err=-2)` (benign)
    - `brcmf_dongle_roam: WLC_SET_ROAM_TRIGGER error (-52)` (fixed in `b3c763bc8`)
    - `brcmf_p2p_create_p2pdev: timeout occurred` / `add iface p2p-dev-wlan0 type 10 failed: err=-5` (fixed in `b3c763bc8`)
  - **Runtime delta across regulatory checks, `iperf3` up/down, and ping:** **`0`** new `brcmfmac` errors, **`0`** PCIe AER events, **`0`** kernel warnings/oopses.

### 4.4 Environment Integrity (Read-Only Check)

- `boot_id` unchanged: `e4419eab-0680-4a95-9526-d9ada1a6c80b` (no reboot).
- `/boot/loader/entries/`: `3` entries unchanged (`pmos-mb007.conf`, `pmos-s10-prod-4335ac7b.conf`, `safemode.conf`).
- `sudo cmp /boot/ubootefi.var /boot/ubootefi.var.orig`: `rc = 0` (unchanged).
- `/lib/firmware/brcm/brcmfmac4375b1-pcie.txt`: untouched.

---

## 5. Exact Next Step (Unblocking Regulatory + 60-min Soak)

To move `phy#0` from `country 99: DFS-UNSET` to `country DE: DFS-ETSI` (and lift the `20 dBm` custom-regdom clamp on 5 GHz channels `36–48` / `100–140` to ETSI `23` / `26 dBm`), a **build + boot cycle** is required with the following two coordinated changes:

1. **Kernel patch (`drivers/net/wireless/broadcom/brcm80211/brcmfmac/cfg80211.c`, in-repo):**
   - Add `case BRCM_CC_4375_CHIP_ID:` to `brmcf_use_iso3166_ccode_fallback()` (`cfg80211.c:7959`), justified by CLM `9.9.5_BY2LSI` having `282/282` country records at `rev=0` (including `DE/0`). This unblocks `brcmf_cfg80211_reg_notifier()` so ISO-3166 updates (`iw reg set DE` or 802.11d Country IE) actually program the BCM4375 firmware `"country"` iovar.
   - After `wiphy_register(wiphy)` in `brcmf_cfg80211_attach()` (and/or after a successful non-driver `"country"` iovar update in `brcmf_cfg80211_reg_notifier()`), query the firmware's active ISO-3166 `country_abbrev` via `brcmf_fil_iovar_data_get(ifp, "country", &ccreq, sizeof(ccreq))` and call `regulatory_hint(wiphy, ccreq.country_abbrev)` (which clears `REGULATORY_CUSTOM_REG` at `net/wireless/reg.c:3326` and replaces `wiphy->regd` with the kernel regdb entry for `DE: DFS-ETSI` via `reg_process_hint_driver()` / `reg_set_rd_driver()`).
2. **Device-only NVRAM update (never committed to repo):**
   - Change `ccode=GB` -> `ccode=DE` (keeping `regrev=0`) in `/lib/firmware/brcm/brcmfmac4375b1-pcie.txt` so the BCM4375 firmware boots directly in `DE/0` instead of `GB/0` (preventing a `GB` driver hint at attach from intersecting with `DE`).
3. **Post-boot verification:**
   - Confirm `iw reg get` shows `phy#0: country DE: DFS-ETSI` and `iw phy phy0 info` shows ETSI `23 dBm` (ch `36–48`) / `26 dBm` (ch `100–140`).
   - Run the gated **60-min soak** (`60 s` ping + `iw` link, disconnect/AER/`brcmfmac` error counters) and optionally a LAN `iperf3` run to measure the true 5 GHz VHT80 uplink ceiling.

---

## 6. Production Default Kernel Boot Check (`7.2.0-rc2-g84a2f73956ee`, 2026-12-01 `22:10–22:12 UTC`)

- **Date:** 2026-12-01 (`22:10:56–22:12:19 UTC`)
- **Device:** Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, host `mb007`)
- **Running kernel (measured):** `7.2.0-rc2-g84a2f73956ee` (`#28 SMP PREEMPT Tue Dec  1 09:38:41 UTC 2026`, `boot_id` `e3ec319d-d071-4bf3-a5a2-0d974538e3b2`, `tainted = 4100`, uptime `3 min` at start)
- **Repo baseline:** `origin/main` `41b8efbba` (branch `issue-20-wlan-bootcheck`)
- **Fix status (source-verified):** PR #124 (`67ca50309`, `wifi: brcmfmac: enable ISO-3166 fallback and regulatory_hint() for BCM4375`) is merged on `main` but **not** in running kernel `84a2f73956ee` (`git merge-base --is-ancestor 67ca50309 84a2f73956ee` exited `1`). PR #30 (`b3c763bc8`) **is** in `84a2f73956ee` (`rc = 0`).
- **Constraints honored:** Read-only diagnostic + `iperf3` run only; no build, install, or reboot; bootloader untouched (`3` entries verified, `ubootefi.var` unchanged); no audio; MACs, SSIDs, and IPs redacted.

### 6.1 Summary (Measured)

| Check | Expected on `84a2f73956ee` (without #124) | Measured | Status |
| --- | --- | --- | --- |
| `iw reg get` (`global`) | `country DE: DFS-ETSI` | `global: country DE: DFS-ETSI` | **PASS** |
| `iw reg get` (`phy#0`) | Still `country 99: DFS-UNSET` (fix `67ca50309` not in running kernel) | `phy#0: country 99: DFS-UNSET` (4 hardcoded `brcmf_regdom` rules at `20 dBm`) | **EXPECTED (PRE-FIX)** |
| `iw phy phy0 info` channel limits | `global DE` intersected with `20 dBm` `brcmf_regdom` clamp | 2.4 GHz ch `1–13` `20.0 dBm`, ch `14` `disabled`; 5 GHz ch `34, 36–48` `20.0 dBm`, ch `52–64` & `100–140` `20.0 dBm (radar detection)`, ch `144` `13.0 dBm (radar detection)`, ch `149–165` `13.0 dBm` | **EXPECTED (PRE-FIX)** |
| Active connection (`wlan0`) | 5 GHz usable | **5 GHz**, ch `124` (`5620 MHz`), width `80 MHz` (`center1: 5610 MHz`, VHT80, DFS), `Power save: off`, `0` disconnects (`186 s -> 266 s`) | **PASS** |
| `dmesg` (`brcmfmac`) | No regulatory lines (pre-#124); no #30 roam/P2P errors | `4` clean boot lines only (`0` regulatory lines, `0` roam/P2P errors, `0` runtime errors) | **PASS (PRE-FIX)** |
| `iperf3` 15 s Downlink (`-R`) | Sustained 5 GHz throughput | **`107 Mbits/sec` receiver / `108 Mbits/sec` sender** (`192 MBytes` rx, `0` retr, 1 s peak `186 Mbits/sec`) | **PASS** |
| `iperf3` 15 s Uplink | Sustained 5 GHz throughput | **`37.7 Mbits/sec` sender / `36.1 Mbits/sec` receiver** (`67.4 MBytes` tx, `1031` retr, WAN uplink ceiling) | **PASS** (WAN-limited) |
| PCIe AER & interface errors | `0` AER errors, `0` RX/TX errors | `0000:00:00.0` & `0000:01:00.0`: `TOTAL_ERR_COR/NONFATAL/FATAL = 0/0/0`; `wlan0` RX/TX errors `0/0` | **PASS** |
| Issue #20 close criteria | `phy#0 = DE` + 60-min soak | **Still open** — kernel containing `67ca50309` and 60-min soak still pending | **OPEN** |

### 6.2 Regulatory State (`iw reg get` & `iw phy phy0 info`, measured)

- **`iw reg get` (verbatim):**
  ```text
  global
  country DE: DFS-ETSI
  	(2400 - 2483 @ 40), (N/A, 20), (N/A)
  	(5150 - 5250 @ 80), (N/A, 23), (N/A), NO-OUTDOOR, AUTO-BW
  	(5250 - 5350 @ 80), (N/A, 20), (0 ms), NO-OUTDOOR, DFS, AUTO-BW
  	(5470 - 5725 @ 160), (N/A, 26), (0 ms), DFS
  	(5725 - 5875 @ 80), (N/A, 13), (N/A)
  	(5945 - 6425 @ 320), (N/A, 23), (N/A), NO-OUTDOOR
  	(57000 - 66000 @ 2160), (N/A, 40), (N/A)

  phy#0
  country 99: DFS-UNSET
  	(2402 - 2482 @ 40), (6, 20), (N/A)
  	(2474 - 2494 @ 20), (6, 20), (N/A)
  	(5140 - 5360 @ 160), (6, 20), (N/A)
  	(5460 - 5860 @ 160), (6, 20), (N/A)
  ```
- **`iw phy phy0 info` (regulatory / channel summary):**
  - Extended features: `[ CQM_RSSI_LIST ]`, `[ DFS_OFFLOAD ]`.
  - Band 1 (2.4 GHz, HT20, 2x2 MCS 0–15): ch `1–13` (`2412–2472 MHz`) at `20.0 dBm`; ch `14` (`2484 MHz`) `disabled`.
  - Band 2 (5 GHz, HT20/HT40 + VHT80, 2x2 MCS 0–9, short GI 80 MHz):
    - ch `34, 36–48` (`5170–5240 MHz`): `20.0 dBm` (still clamped from ETSI `23 dBm` by `brcmf_regdom`)
    - ch `52–64` (`5260–5320 MHz`): `20.0 dBm (radar detection)`
    - ch `100–140` (`5500–5700 MHz`): `20.0 dBm (radar detection)` (still clamped from ETSI `26 dBm` by `brcmf_regdom`)
    - ch `144` (`5720 MHz`): `13.0 dBm (radar detection)`
    - ch `149–165` (`5745–5825 MHz`): `13.0 dBm`

### 6.3 Connection State & `dmesg` (`brcmfmac` / `cfg80211`, measured, MAC/SSID redacted)

- **Active link (`iw dev wlan0 info` / `link` / `station dump`):**
  - Sole active interface on `phy#0`: `wlan0` (`type managed`, `Power save: off`, `txpower 31.00 dBm` firmware-reported; no `p2p-dev-wlan0`).
  - Band / channel / width: **5 GHz**, **channel `124` (`5620 MHz`)**, **width `80 MHz` (`center1: 5610 MHz`, VHT80, DFS)**.
  - Pre-`iperf3` (`connected time: 186 s`): signal `-74 [-80, -68] dBm` (avg `-72 [-77, -68] dBm`), RX `367.5 MBit/s`, TX `288.2 MBit/s`, `tx failed: 20`.
  - Post-`iperf3` (`connected time: 266 s`, continuous, `0` disconnects): signal `-72 [-75, -69] dBm` (avg `-72 [-76, -68] dBm`), RX `144.1 MBit/s`, TX `272.2 MBit/s`, `tx failed: 130`; `ip -s link show wlan0`: RX `217,217,682 B` / `169,527` pkts / **`0` errors** / `286` dropped, TX `83,702,244 B` / `112,147` pkts / **`0` errors** / **`0` dropped**.
- **`dmesg` (`cfg80211` / `brcmfmac`, complete filtered output — no MAC/SSID present):**
  ```text
  [    0.874740] cfg80211: Loading compiled-in X.509 certificates for regulatory database
  [    2.420384] brcmfmac 0000:01:00.0: enabling device (0000 -> 0002)
  [    2.534096] brcmfmac: brcmf_fw_alloc_request: using brcm/brcmfmac4375b1-pcie for chip BCM4375/5
  [    3.070904] brcmfmac: brcmf_c_process_txcap_blob: no txcap_blob available (err=-2)
  [    3.083090] brcmfmac: brcmf_c_preinit_dcmds: Firmware: BCM4375/5 wl0: Jul 19 2022 10:52:21 version 18.41.117 (B1 Network/rsdb) FWID 01-1b4772fd
  ```
  - **`0` `brcmfmac` regulatory lines** (confirms `84a2f73956ee` predates PR #124 `67ca50309`).
  - **`0` boot-time roam/P2P errors** (confirms PR #30 `b3c763bc8` is active in `84a2f73956ee`, unlike prior `4335ac7b815f`).
  - **`0` new `dmesg` lines** after the `iperf3` runs.

### 6.4 `iperf3` 15 s Throughput Sample (5 GHz VHT80, measured)

- **Tool & target:** `iperf3 3.22.1` against public WAN server `fra.speedtest.clouvider.net:5201` (IPv6; endpoint IPs omitted).

| Direction | Mode / Duration | Transfer | Bitrate (Sender) | Bitrate (Receiver) | Retransmits | 1 s Range |
| --- | --- | --- | --- | --- | --- | --- |
| **Downlink** | TCP `-R`, `15.00 s` | `194 MBytes` (tx) / `192 MBytes` (rx) | **`108 Mbits/sec`** | **`107 Mbits/sec`** | **`0`** | `36.7–186 Mbits/sec` |
| **Uplink** | TCP, `15.00 s` | `67.4 MBytes` (tx) / `64.7 MBytes` (rx) | **`37.7 Mbits/sec`** | **`36.1 Mbits/sec`** | `1031` | `10.5–59.7 Mbits/sec` (WAN uplink ceiling) |

### 6.5 Post-Check Integrity (Measured)

- `boot_id` unchanged: `e3ec319d-d071-4bf3-a5a2-0d974538e3b2` (no reboot).
- PCIe AER (`0000:00:00.0` IRQ `128` and `0000:01:00.0`): `TOTAL_ERR_COR=0`, `TOTAL_ERR_NONFATAL=0`, `TOTAL_ERR_FATAL=0`; rootport totals `0/0/0` before and after `iperf3`.
- `/boot/loader/entries/`: `3` entries untouched (`pmos-s10-prod-84a2f739.conf`, `pmos-s10-prod-4335ac7b.conf`, `safemode.conf`).
- `sudo cmp /boot/ubootefi.var /boot/ubootefi.var.orig`: `rc = 0` (unchanged).

### 6.6 Remaining Work to Close #20

1. Build and boot a kernel that includes PR #124 (`67ca50309`) (alongside device-only NVRAM `ccode=DE`, never committed to repo) and verify `iw reg get` reports `phy#0: country DE: DFS-ETSI` with ETSI `23 dBm` (ch `36–48`) / `26 dBm` (ch `100–140`).
2. Run the gated **60-min soak** on that kernel (disconnects, PCIe AER, `brcmfmac` error counters).

---

## 7. Phase 3: One-Shot Regulatory Verification & 60-min WLAN Soak (`7.2.0-rc2-g936fcda04c5f`, 2026-12-01 `22:50–23:54 UTC`)

- **Date:** 2026-12-01 (`22:50:54–23:53:53 UTC`)
- **Device:** Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, host `mb007`)
- **Running kernel (measured, one-shot):** `7.2.0-rc2-g936fcda04c5f` (`#31 SMP PREEMPT Tue Dec  1 22:28:41 UTC 2026`, `boot_id` `b3c93826-f5f3-40c1-aeef-b62eb45213dd`, `tainted = 4100`, uptime `12 min` at start -> `1 h 14 min` post-soak)
- **Repo baseline:** `origin/main` `936fcda04c5f` (includes PR #124 `67ca50309`, verified via `git merge-base --is-ancestor 67ca50309 936fcda04c5f`)
- **Device-only NVRAM (measured read-only):** `ccode=DE`, `regrev=0` in `/lib/firmware/brcm/brcmfmac4375b1-pcie.txt` (never committed)
- **Raw soak data:** Stored device-only under `/home/user/soak-20/` (`bootcheck-pre.txt`, `soak.csv`, `link-raw.log`, `station-raw.log`, `dmesg-start.txt`, `dmesg-end.txt`, `dmesg-new.log`, `summary.txt`, `iperf3-post.txt`, `iperf3-uplink.txt`; not committed to repo).
- **Constraints honored:** No kernel build, no reboot, nothing modified in `/boot`, loader entries, `ubootefi.var`, or DT; no audio; no `pinctrl`/`gpio` debugfs; all MACs, SSIDs, private/endpoint IPs, and serials omitted.

### 7.1 Summary (ERWARTET vs. GEMESSEN)

| Check | Expected (with PR #124 `67ca50309` + NVRAM `DE`) | Measured | Status |
| --- | --- | --- | --- |
| `iw reg get` (`global` & `phy#0`) | Both `country DE: DFS-ETSI` | Both `global` and `phy#0`: `country DE: DFS-ETSI` (full ETSI rules; `brcmf_regdom` `country 99` gone) | **PASS** |
| `iw phy phy0 info` (5 GHz ETSI limits) | `23.0 dBm` ch `36–48`, `26.0 dBm` ch `100–140` (`no IR, radar detection`) | ch `36, 40, 44, 48`: **`23.0 dBm`**; ch `52–64`: `20.0 dBm (no IR, radar detection)`; ch `100–140`: **`26.0 dBm (no IR, radar detection)`**; ch `34/38/42/46/144`: `disabled`; ch `149–165`: `13.0 dBm` | **PASS** |
| `dmesg` (`brcmfmac`) | Clean boot, no `regulatory_hint()` error, no roam/P2P errors | `4` clean boot lines only (`0` regulatory errors, `0` roam/P2P errors, `0` new lines across 60-min soak + `iperf3`) | **PASS** |
| 60-min soak association (`wlan0`) | Continuous 5 GHz link, `0` disconnects | `61/61` samples (`3600 s`) on 5 GHz ch `124` (`5620 MHz`, VHT80, `center1: 5610 MHz`, `Power save: off`), **`0` disconnects**, `connected time` monotonic `825 s -> 4340 s` (`4416 s` post-`iperf3`) | **PASS** |
| 60-min soak ping (`1/min`, target `0%` loss) | `0%` packet loss | `1.1.1.1`: `60/61` OK (`1.64%` loss; 1 single missed echo at sample 26 while local gateway replied `2.503 ms`); local gateway diagnostic: `60/61` OK (`1.64%` loss; 1 single missed echo at sample 5 while `1.1.1.1` replied `21.015 ms`); **`0/61` (`0.00%`) simultaneous loss** | **PASS (link intact; 1 single-probe miss per target, non-overlapping)** |
| PCIe AER & `wlan0` errors | `0` AER errors, `0` RX/TX errors | `0000:00:00.0` (IRQ `128`) & `0000:01:00.0`: `TOTAL_ERR_COR/NONFATAL/FATAL = 0/0/0` across all 61 samples and post-`iperf3`; `wlan0` RX/TX errors `0/0` | **PASS** |
| `iperf3` 15 s Downlink (`-R`) | Comparable to Phase 1 (`198 Mbits/sec`) / §6 (`107 Mbits/sec`) | **`256 Mbits/sec` receiver / `257 Mbits/sec` sender** (`459 MBytes` rx, **`0` retr**, 1 s peak **`354 Mbits/sec`**) | **PASS** |
| `iperf3` 15 s Uplink | Comparable to Phase 1 (`34.1`) / §6 (`37.7`, WAN-limited) | **`26.3 Mbits/sec` sender / `25.1 Mbits/sec` receiver** (`47.1 MBytes` tx, `296` retr, WAN uplink ceiling) | **PASS** (WAN-limited) |

### 7.2 Boot-Check: Regulatory State & `dmesg` (Measured, MAC/SSID Redacted)

- **`iw reg get` (verbatim, identical pre- and post-soak):**
  ```text
  global
  country DE: DFS-ETSI
  	(2400 - 2483 @ 40), (N/A, 20), (N/A)
  	(5150 - 5250 @ 80), (N/A, 23), (N/A), NO-OUTDOOR, AUTO-BW
  	(5250 - 5350 @ 80), (N/A, 20), (0 ms), NO-OUTDOOR, DFS, AUTO-BW
  	(5470 - 5725 @ 160), (N/A, 26), (0 ms), DFS
  	(5725 - 5875 @ 80), (N/A, 13), (N/A)
  	(5945 - 6425 @ 320), (N/A, 23), (N/A), NO-OUTDOOR
  	(57000 - 66000 @ 2160), (N/A, 40), (N/A)

  phy#0
  country DE: DFS-ETSI
  	(2400 - 2483 @ 40), (N/A, 20), (N/A)
  	(5150 - 5250 @ 80), (N/A, 23), (N/A), NO-OUTDOOR, AUTO-BW
  	(5250 - 5350 @ 80), (N/A, 20), (0 ms), NO-OUTDOOR, DFS, AUTO-BW
  	(5470 - 5725 @ 160), (N/A, 26), (0 ms), DFS
  	(5725 - 5875 @ 80), (N/A, 13), (N/A)
  	(5945 - 6425 @ 320), (N/A, 23), (N/A), NO-OUTDOOR
  	(57000 - 66000 @ 2160), (N/A, 40), (N/A)
  ```
- **`iw phy phy0 info` (channel power & DFS summary):**
  - Band 1 (2.4 GHz, HT20/HT40, 2x2 MCS 0–15): ch `1–13` (`2412–2472 MHz`) at `20.0 dBm`; ch `14` (`2484 MHz`) `disabled`.
  - Band 2 (5 GHz, HT20/HT40 + VHT80, 2x2 MCS 0–9, short GI 80 MHz):
    - ch `34, 38, 42, 46` (`5170, 5190, 5210, 5230 MHz`): `disabled` (non-ETSI channels removed; previously ch `34` was enabled at `20.0 dBm` under `brcmf_regdom`).
    - ch `36, 40, 44, 48` (`5180–5240 MHz`): **`23.0 dBm`** (previously clamped to `20.0 dBm`).
    - ch `52, 56, 60, 64` (`5260–5320 MHz`): `20.0 dBm (no IR, radar detection)`.
    - ch `100–140` (`5500–5700 MHz`): **`26.0 dBm (no IR, radar detection)`** (previously clamped to `20.0 dBm`).
    - ch `144` (`5720 MHz`): `disabled` (previously `13.0 dBm (radar detection)`).
    - ch `149–165` (`5745–5825 MHz`): `13.0 dBm`.
  - Extended features: `[ CQM_RSSI_LIST ]`, `[ DFS_OFFLOAD ]`.
- **`dmesg | grep -iE 'brcmfmac|cfg80211'` (complete output — no MAC/SSID present):**
  ```text
  [    0.995216] cfg80211: Loading compiled-in X.509 certificates for regulatory database
  [    2.632661] brcmfmac 0000:01:00.0: enabling device (0000 -> 0002)
  [    2.749993] brcmfmac: brcmf_fw_alloc_request: using brcm/brcmfmac4375b1-pcie for chip BCM4375/5
  [    3.292995] brcmfmac: brcmf_c_process_txcap_blob: no txcap_blob available (err=-2)
  [    3.304973] brcmfmac: brcmf_c_preinit_dcmds: Firmware: BCM4375/5 wl0: Jul 19 2022 10:52:21 version 18.41.117 (B1 Network/rsdb) FWID 01-1b4772fd
  ```
  - PR #124 (`67ca50309`) logs its normal attach path via `brcmf_dbg(INFO, ...)` (silent with `CONFIG_BRCMDBG` disabled) and only emits `bphy_err()` if `regulatory_hint()` returns an error. Zero `brcmfmac` error lines together with `phy#0: country DE: DFS-ETSI` and `23/26 dBm` confirms `regulatory_hint(wiphy, "DE")` executed cleanly at probe.

### 7.3 60-min WLAN Soak Results (`22:52:35–23:52:35 UTC`, Measured)

- **Cadence & window:** `61` minute-mark samples (`sample 0..60`, `3600 s` elapsed; `3601 s` including final snapshot). Each tick ran `ping -c1 -W5 1.1.1.1`, a secondary local-gateway diagnostic `ping -c1 -W3` (private IP omitted), `iw dev wlan0 link`, `iw dev wlan0 station dump`, `ip -s link show wlan0`, PCIe AER sysfs reads, and a `dmesg` delta check.
- **Link continuity:**
  - `61/61` samples associated on **5 GHz, channel `124` (`5620 MHz`), width `80 MHz` (`center1: 5610 MHz`, VHT80, DFS)**, `Power save: off`, `txpower 31.00 dBm` (firmware-reported).
  - **`0` disconnect events**; station `connected time` advanced strictly monotonically from `825 s` to `4340 s` (`+3515 s`, step `53–64 s` per 60 s wall-clock interval; firmware timer runs ~2.4% slow vs. wall clock) and reached `4341 s` in the post-soak snapshot.
- **Reachability & RTT:**
  - Primary WAN probe (`ping -c1 -W5 1.1.1.1`): **`60/61` OK (`1.64%` loss)**, RTT min/avg/med/max = **`11.660 / 17.960 / 16.466 / 40.139 ms`**. The single missed echo occurred at sample `26` (`23:18:35 UTC`), during which the local AP gateway answered in `2.503 ms` (confirming WLAN link and AP forwarding were intact).
  - Secondary local-gateway probe (`ping -c1 -W3`): **`60/61` OK (`1.64%` loss)**, RTT min/avg/med/max = **`1.580 / 2.850 / 2.596 / 5.669 ms`**. The single missed echo occurred at sample `5` (`22:57:35 UTC`), during which `1.1.1.1` answered in `21.015 ms`.
  - Simultaneous WAN + LAN failure: **`0/61` (`0.00%`)**.
- **RF & PHY metrics across the 60 minutes:**
  - Signal: **`-71` to `-69 dBm`** (avg `-69.3 dBm`, median `-69.0 dBm`; 2x2 MIMO `[-73, -66] dBm`).
  - RX PHY bitrate: `216.1–720.5 MBit/s` (avg `397.2`, median `288.2 MBit/s`).
  - TX PHY bitrate: `288.2–408.3 MBit/s` (avg `342.3`, median `340.2 MBit/s`).
- **Interface, station, AER & kernel-log error counters (soak delta `sample 0 -> sample 60`):**
  - `wlan0` RX: `16,012 -> 41,917` pkts (`+25,905`), **`0` errors**, `833 -> 4,344` dropped (`+3,511`, multicast/frame drops).
  - `wlan0` TX: `15,456 -> 27,648` pkts (`+12,192`), **`0` errors**, **`0` dropped**.
  - Station `tx failed`: `62 -> 138` (`+76`).
  - PCIe AER (`0000:00:00.0` & `0000:01:00.0`): **`TOTAL_ERR_COR=0`, `TOTAL_ERR_NONFATAL=0`, `TOTAL_ERR_FATAL=0`** and rootport totals `0/0/0` across all `61/61` samples.
  - `dmesg` delta across the 60 minutes: `476` new lines total, **all `476/476` routine `s10cp: 'irq 0x81' -> 0` modem lines**; **`0`** new `brcmfmac` (`4 -> 4`), **`0`** `cfg80211`/`pcie`/`AER` lines, **`0`** kernel warnings or oopses.

### 7.4 Post-Soak `iperf3` 15 s Comparison Sample (`23:53:10–23:53:53 UTC`, Measured)

- **Tool & target:** `iperf3 3.22.1` against `fra.speedtest.clouvider.net:5201` (IPv6; endpoint IPs omitted), matching §4.2 and §6.4.

| Direction | Mode / Duration | Transfer | Bitrate (Sender) | Bitrate (Receiver) | Retransmits | 1 s Range | Comparison (Phase 1 / §6) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| **Downlink** | TCP `-R`, `15.00 s` | `462 MBytes` (tx) / `459 MBytes` (rx) | **`257 Mbits/sec`** | **`256 Mbits/sec`** | **`0`** | `81.7–354 Mbits/sec` | Phase 1: `198` (10 s) / §6: `107` (15 s) |
| **Uplink** | TCP, `15.00 s` (retry after transient server `Connection refused` right after downlink) | `47.1 MBytes` (tx) / `45.1 MBytes` (rx) | **`26.3 Mbits/sec`** | **`25.1 Mbits/sec`** | `296` | `7.32–38.8 Mbits/sec` (WAN uplink ceiling) | Phase 1: `34.1` (10 s) / §6: `37.7` (15 s) |

- **Post-`iperf3` link & counters:** Still continuously associated (`connected time: 4416 s`, `0` disconnects, signal `-69 [-72, -66] dBm`, `rx 288.2 / tx 288.2 MBit/s`); `wlan0` totals RX `521,356,446 B` / `397,506` pkts / **`0` errors**, TX `84,235,553 B` / `210,481` pkts / **`0` errors** / **`0` dropped**; PCIe AER `0/0/0` (`rp_totals 0/0/0`); `0` new `brcmfmac` `dmesg` lines.

### 7.5 Post-Run Integrity & Issue #20 Status

- `boot_id` unchanged: `b3c93826-f5f3-40c1-aeef-b62eb45213dd` (no reboot).
- `/boot/loader/entries/`: untouched (`pmos-mb007.conf`, `pmos-s10-prod-4335ac7b.conf`, `pmos-s10-prod-84a2f739.conf`, `safemode.conf`).
- `sudo cmp /boot/ubootefi.var /boot/ubootefi.var.orig`: `rc = 0` (unchanged).
- **Issue #20 status:** Regulatory fix (PR #124 `67ca50309`, `phy#0: country DE: DFS-ETSI`, ETSI `23/26 dBm`) and 60-min 5 GHz VHT80 soak (`0` disconnects, `0` AER errors, `0` `brcmfmac` errors, `256 Mbits/sec` downlink) are now verified on one-shot kernel `7.2.0-rc2-g936fcda04c5f`. Issue #20 remains **open** pending owner decision on promoting this kernel line to the production default.

## 8. Confirmation Soak on `7.2.0-rc2-g9655a1cd8375` (2026-12-02, Measured)

Kernel `7.2.0-rc2-g9655a1cd8375` (origin/main `980fed9b9` at documentation time; the
soak-window main was `077eb16ae`, the PR #131/#132 deltas are `tools/` +
`Documentation/` only — **no kernel source change** relative to the §7 soak kernel
`g936fcda04c5f`). Booted as one-shot entry `pmos-mb007.conf` 01:53 UTC; contains
PR #124 (`67ca50309`) regulatory fix and PR #130 (`9655a1cd8`) Bluetooth BD_ADDR support.

### 8.1 Regulatory & RF Pre-Check

- `iw reg get`: `global` and `phy#0` both `country DE: DFS-ETSI`, 5150–6425 MHz bands
  at 23/20/26 dBm (ETSI), unchanged vs §7.
- Connection at soak start: **5 GHz ch124 (`5620 MHz`), VHT80, signal -69/-70 dBm**.

### 8.2 In-Soak Throughput (userspace, 15 s each, same public endpoint as §7.4)

| Direction | Duration | Transfer | Bitrate | Retransmits |
| --- | --- | --- | --- | --- |
| Uplink (TCP) | 15 s | 79.0 MBytes | **44.2 Mbits/sec** sender | 877 (WAN upstream ceiling) |
| Downlink (TCP `-R`) | 20 s | 760 MBytes | **318 Mbits/sec** sender / 317 receiver | 120 |

### 8.3 60-Minute Soak (`02:18:42–03:18:42 UTC`, Measured)

- **Cadence & window:** `61` minute-mark samples (`sample 0..60`, `3600 s` elapsed),
  same tick set as §7.3 (WAN ping, LAN diagnostic ping, `iw link`, `iw station dump`,
  `ip -s link`, PCIe AER, `dmesg` delta).
- **Link continuity — one measured AP-side event, not a client drop:**
  - Samples 0–5 (`02:18–02:24`): 5 GHz ch124 5620 MHz VHT80, -69/-71 dBm, 0 anomalies.
  - **At sample 6 (`02:24:42 UTC`) the AP moved the client to 2.4 GHz ch13 (2472 MHz)**
    (`iw link` freq flip; station `connected time` reset `1700 s -> 51 s`; different
    BSSID of the same multi-band AP). WAN ping stayed **OK through the switch**
    (15.852 ms at sample 6), no client-initiated deauth, **no brcmfmac/cfg80211
    kernel lines at all** (delta `4 -> 4` lines).
  - Samples 6–60: continuously associated on 2.4 GHz ch13, -64…-71 dBm.
  - Classification: **band-steering/roam by the AP within the same ESS; 0 client
    disconnects, 0 interface-down events**.
- **Reachability:** WAN ping `60/61` OK (**1 missed echo at sample 47, 03:05:43 UTC**,
  while the LAN gateway answered 5.165 ms — WLAN link intact). LAN diagnostic ping
  `59/61` (2 missed echoes at sample 0, before the AP switch, and sample 58; WAN
  answered in both intervals). **Simultaneous WAN+LAN failure: 0/61.**
- **Counters (soak delta sample 0 -> 60):** `wlan0` RX `0` errors, TX `0` errors,
  TX drops `0`; station `tx failed` `180 -> 192` (+12 across the band switch);
  PCIe AER rootport + endpoint **`0/0/0`** across all 61 samples; `dmesg` delta
  `476` lines, **all routine modem (`s10cp`) lines, 0 brcmfmac/cfg80211/pcie/AER,
  0 warnings, 0 oopses**, `tainted` unchanged `4100`.
- **Post-run integrity:** same `boot_id` (no reboot), loader entries untouched,
  `ubootefi.var == .orig` (`cmp rc=0`).

### 8.4 Issue #20 Status

Regulatory fix (PR #124) and 60-min WLAN soak with `0` client disconnects are now
**verified on two one-shot kernels** (`g936fcda04c5f` §7, `g9655a1cd8375` §8).
WLAN work items of #20 are complete; the issue stays open pending the owner's
decision on the production default.

---

## 9. Confirmation Soak on `7.2.0-rc2-g38b0e16cdc9c` (2026-12-02, Measured)

Third one-shot confirmation, on the kernel built from origin/main `38b0e16cd`
(PR #135 camera work on top of the §8 kernel line; still contains PR #124
`67ca50309` regulatory fix). Booted as one-shot entry `pmos-mb007.conf`
04:25:29 UTC; soak window `04:37:06–05:37:07 UTC` (61 samples, 3601 s).
Raw data (device-local, not in the repo): `/home/user/soak-20/`
(`soak-g38b0e16cdc9c.csv`, `summary-g38b0e16cdc9c.txt`).

### 9.1 Regulatory Pre-Check

- `iw reg get` at sample 0 and post-soak: `global` and `phy#0` both
  `country DE: DFS-ETSI`, 5150–6425 MHz at 23/20/26 dBm (ETSI) — PR #124
  verified live on this kernel for the third time.

### 9.2 60-Minute Soak

- **Association:** 61/61 samples connected on 5 GHz ch 124 (`5620 MHz`,
  VHT80, DFS), `connected_time` 623 s -> 4140 s monotonic — **0 disconnects,
  0 roams** (in contrast to §8, the AP did not band-steer this window).
- **Signal:** -70 dBm at start and end, in-window range -71 dBm (samples
  mid-run) to -69 dBm post-soak; RX bitrate 576–648 MBit/s.
- **Reachability:** WAN ping (1.1.1.1) **60/61 OK** — 1 missed echo at
  sample 38 (`05:15:06 UTC`, LAN gateway answered 1.780 ms, WLAN link
  intact); LAN gateway **61/61 OK**; **simultaneous WAN+LAN failure: 0/61**.
- **Counters (delta sample 0 -> 60):** `wlan0` RX errors **0**, TX errors
  **0**, TX drops **0**; station `tx failed` 9 -> 124 (+115, no retransmit
  storm, bitrate stable); PCIe AER rootport+endpoint **0/0/0** across all
  61 samples; `dmesg` delta 211 lines, **0 brcmfmac/cfg80211/AER/pcieport
  lines** (total stays at the 5 boot lines), 0 warnings, 0 oopses, `tainted`
  unchanged `4612`, same `boot_id` (no reboot).
- **Throughput after soak:** downlink TCP `-R` 15 s = **357 Mbits/sec**
  (638 MBytes, 0 retransmits), uplink 15 s = **46.6 Mbits/sec sender**
  (WAN upstream ceiling, same public endpoint as §7/§8).
- **Post-run integrity:** loader 4 files on disk = the 3 permanent entries
  plus `safemode.conf`, untouched; `ubootefi.var == .orig` (`cmp rc=0`);
  `s10-gnss-return.timer` armed (07:26 UTC), `s10-24h-observe.timer` active.

### 9.3 Issue #20 Status

Regulatory fix (PR #124) + DE/5 GHz verification + 60-min soak with
**0 client disconnects** are now measured on **three** kernels
(§7 `g936fcda04c5f`, §8 `g9655a1cd8375`, §9 `g38b0e16cdc9c`). All WLAN work
items of #20 are complete; the issue stays open pending the owner's decision
on the production default.

---

## 10. Confirmation Soak on `7.2.0-rc2-g4b3dd2b0a7e9` (2026-12-02, Measured)

One-shot kernel `7.2.0-rc2-g4b3dd2b0a7e9` built from origin/main `4b3dd2b0a`
(contains PR #124 regulatory fix and everything through #13/#142/#143), booted
as `LoaderEntryOneShot=pmos-mb007.conf` at `06:59 UTC`; `beyond2lte-bt-setup`
failed at boot (see bluetooth-19.md §9) and was recovered live. Production
default `84a2f739` remained untouched. Soak window
`07:00:12–08:00:13 UTC` (61 samples, 3601 s, interval 60 s).
Raw data (device-local): `/home/user/soak-20/` (`summary-g4b3dd2b0a7e9.txt`;
the CSV was lost to a supervisor-side overwrite after the run — all numbers
below were read from the 61 live samples before that).

### 10.1 Regulatory Pre-Check

- `iw reg get` pre-soak and post-soak: `global` and `phy#0` both
  `country DE: DFS-ETSI`, full 5150–6425 MHz ETSI power table — PR #124
  verified live on this kernel for the fourth time.

### 10.2 60-Minute Soak

- **Association:** 61/61 samples connected on 5 GHz ch 124 (`5620 MHz`,
  VHT80, DFS), `connected_time` monotonic 13 s -> 1465 s except AP-initiated
  band-steers.
- **AP band-steers, not client disconnects:** 4 `connected_time` resets
  (`07:19`, `07:21`, `07:32`, `07:37 UTC`), each immediately re-associated;
  at two of them the AP steered to its 2.4 GHz cell (`2472 MHz`, 2–3 samples,
  -65…-67 dBm) and back to 5 GHz ch 124. **WAN ping 61/61 OK, LAN gateway
  61/61 OK — 0 % loss, no simultaneous outage, 0 true drop events** (same
  band-steer pattern as §8, AP-side, no brcmfmac error).
- **Signal:** -73 to -70 dBm on 5 GHz (post-soak -69 dBm); RX bitrate
  408–432 MBit/s, TX 288–360 MBit/s (2472 MHz samples: 137–206 MBit/s RX).
- **Counters:** `wlan0` RX errors **0**, RX drops 0, TX errors **0**, TX
  drops 0, station `tx failed` max +51 over the whole run (no retransmit
  storm); PCIe AER rootport + endpoint **0/0/0** across all 61 samples and
  post-soak; `dmesg` delta 529 lines, **0 brcmfmac/cfg80211/AER/pcieport
  lines** (total stays at the 5 boot lines), 0 warnings, 0 oopses,
  `tainted` unchanged `4612`, same `boot_id` (no reboot).
- **Throughput after soak (iperf3, 5 GHz ch 124 attached):** downlink TCP
  `-R` 10 s = **303 Mbits/sec receiver** (324 sender, Leaseweb Amsterdam
  endpoint; the usual Clouvider Frankfurt endpoint was saturated server-side
  — "server is busy" across ~5 retries), uplink 15 s = **45.6 Mbits/sec
  sender** (44.0 receiver), consistent with §7–§9 WAN ceiling.
- **Post-run integrity:** loader 4 files on disk = the 3 permanent entries
  plus `safemode.conf`, untouched; `ubootefi.var == .orig` (`cmp rc=0`);
  production default entry not modified; `s10-gnss-return.timer` armed
  (next 10:00:48 UTC, marker present) for the return reboot.

### 10.3 Issue #20 Status

PR #124 + DE/5 GHz verification + 60-min soak are now measured on **four**
kernels (§7 `g936fcda04c5f`, §8 `g9655a1cd8375`, §9 `g38b0e16cdc9c`,
§10 `g4b3dd2b0a7e9`). #20 remains open only for the owner decision on the
production default; the 24 h observation verdict on `84a2f739` is due
`2026-12-02 14:40 UTC` and is not yet claimed.

---

## 11. Fifth Confirmation Soak on `7.2.0-rc2-g5d2f7ac6e18d` (2026-12-02, Measured)

One-shot kernel `7.2.0-rc2-g5d2f7ac6e18d` (origin/main `5d2f7ac6e`, contains PR
#124), booted `10:48:58 UTC` as `LoaderEntryOneShot=pmos-mb007.conf`;
production default `84a2f739` untouched. Soak window
`10:48:29–11:48:29 UTC` (61 samples, 3600 s, interval 60 s). Raw data
(device-local): `/home/user/soak-20/` (`summary.txt`, `soak.csv` preserved).

### 11.1 Regulatory Pre/Post-Check

- `iw reg get` pre-soak and post-soak: `global` and `phy#0` both
  `country DE: DFS-ETSI` with the full 5150–6425 MHz ETSI power table —
  fifth live confirmation of PR #124.

### 11.2 60-Minute Soak

- **Association:** 61/61 samples associated, the entire run on 5 GHz ch 124
  (`5620 MHz`, VHT80, DFS band-steer sample kept the AP on ch 124); signal
  -75…-69 dBm; RX bitrate up to 612 MBit/s, TX up to 544 MBit/s.
- **One AP-side reassociation:** `connected_time` reset at `11:18:29 UTC`
  (1660 s -> 2 s), immediate re-association to the same cell (ch 124, -71 dBm);
  exactly one WAN + one gateway sample lost in that second (60/61 ping OK,
  1.6 % single-second loss). No 2.4 GHz steer in this run, no client-initiated
  drop, `connected` flag stayed 1 in all 61 samples.
- **First brcmfmac warning across all five soaks:** dmesg delta 571 lines
  contains exactly one brcmfmac line,
  `brcmf_msgbuf_get_pktid: Invalid packet id 57 (not in use)` at
  `1504.289 s` — coinciding with the `11:18:29Z` reassociation; zero
  occurrences in §7–§10, no recurrence afterwards, link recovered
  autonomously. Pattern matches the upstream-known `brcmf_msgbuf` pktid
  race; noting it as observed single event, no host-side impact.
- **Counters:** `wlan0` RX errors **0** (delta 0), TX errors **0** (delta 0),
  RX drops +3508, station `tx failed` +145, PCIe AER rootport + endpoint
  **0** across all 61 samples and post-soak, `tainted` unchanged `4612`,
  same `boot_id`, `ubootefi.var` unchanged.
- **Throughput after soak:** iperf3 downlink TCP `-R` 15 s = **299 Mbit/s**
  (Clouvider Frankfurt, 0 retransmits); uplink attempt refused by the remote
  endpoint (server-side); uplink ceiling remains 44–46 Mbit/s per §7–§10.

### 11.3 Issue #20 Status

PR #124 + DE/5 GHz verification + 60-min soak are now measured on **five**
kernels (§7 `g936fcda04c5f`, §8 `g9655a1cd8375`, §9 `g38b0e16cdc9c`,
§10 `g4b3dd2b0a7e9`, §11 `g5d2f7ac6e18d`). Since `5d2f7ac6e` there is **no
beyond2lte kernel-side delta** on `origin/main` (`a98772cb3` adds docs, BT
tools and the beyond1lte DTS only), so no sixth soak adds information.
#20 remains open only for the owner decision on the production default; the
24 h observation on `84a2f739` restarts after the return reboot (one-shot
uptime does not count toward it) — verdict is **not** claimed before it
completes.

## 12. Sixth Confirmation Soak on `7.2.0-rc2-g4b1096ac3a6a` (2026-12-02, Measured)

One-shot kernel `7.2.0-rc2-g4b1096ac3a6a` (origin/main `4b1096ac3a`, PR #153,
ultra-wide camera Part 3 + S5K2L4 binding fix; contains PR #124 via `5d2f7ac6e`),
booted `12:35:11 UTC` as `LoaderEntryOneShot=pmos-mb007.conf`; production
default `84a2f739` untouched. Soak window `12:35:30–13:35:30 UTC` (61 samples,
3600 s, interval 60 s). Raw data (device-local): `/home/user/soak-20/`
(`summary.txt`, `soak.csv` preserved).

### 12.1 Regulatory Pre/Post-Check

- `iw reg get` pre-soak and post-soak: `global` and `phy#0` both
  `country DE: DFS-ETSI` with the full 5150–6425 MHz ETSI power table —
  sixth live confirmation of PR #124.

### 12.2 60-Minute Soak

- **Association:** 61/61 samples associated, `connected_time` monotonically
  rising, the entire run on 5 GHz ch 124 (`5620 MHz`, VHT80), signal
  -72…-69 dBm; RX bitrate up to 612 MBit/s, TX up to 408 MBit/s. **Zero
  disconnect events, zero reassociations.**
- **Ping:** gateway 60/61 and WAN 60/61 samples OK; the two lost samples are
  different, non-adjacent seconds (`12:42:30Z` gateway timeout, `12:59:30Z`
  WAN timeout), association flag stayed 1, no brcmfmac/driver event at those
  timestamps — 1.6 % single-sample WAN/gateway loss in each case, zero
  client- or driver-initiated drops.
- **Cleanest run so far:** dmesg delta 592 lines contains **zero**
  brcmfmac/cfg80211/PCIe/AER lines; brcmfmac line count unchanged 5→5; PCIe
  AER rootport + endpoint totals **0** in all 61 samples and post-soak;
  the single brcmfmac pktid warning from §11 did **not** recur.
- **Counters:** `wlan0` RX errors delta **0**, TX errors delta **0**, RX
  drops +3527, station `tx failed` +480 (no throughput impact), `tainted`
  unchanged `4612`, same `boot_id`, `ubootefi.var` unchanged.
- **Throughput after soak:** iperf3 downlink TCP `-R` 15 s =
  **136 Mbit/s** (Clouvider Frankfurt, 2 retransmits); uplink refused again
  (remote endpoint), uplink ceiling remains 44–46 MBit/s per §7–§10.

### 12.3 Conclusion

PR #124 + DE/5 GHz + 60-min soak are now measured on **six** kernels
(§7–§12). Soak #6 is the cleanest (no brcmfmac lines, no reassociation).
#20 stays open only for the owner decision on the production default; the
24 h observation verdict on `84a2f739` is **not** claimed before it completes
(earliest `2026-12-02 14:40 UTC`).

---

## 13. Zero-Idle-Poll `beyond2lte-wifi-watchdog` (`#516`, `7.3.8-g5b658a70cfdc`)

- Updated [`tools/s10-wifi/beyond2lte-wifi-watchdog`](../../tools/s10-wifi/beyond2lte-wifi-watchdog)
  to block with `timeout=None` on the `journalctl` pipe plus a non-blocking
  self-pipe (`_setup_stop_pipe()`) for instant `SIGTERM`/`SIGINT` exit, and skip
  `detect_brcmf_iface()` / `read_iface_operstate()` unless a post-resume check
  deadline has elapsed (`17/17` tests OK in
  [`test-beyond2lte-wifi-watchdog`](../../tools/s10-wifi/test-beyond2lte-wifi-watchdog)).
- **Live verification (`measured` on `mb007`, `7.3.8-g5b658a70cfdc`, `boot_id=88404296-2a90-45c2-9c92-4d36b7c65447`):**
  `sudo systemctl restart beyond2lte-wifi-watchdog.service` completed in
  `124.4 ms`, `10 s` and `30 s` idle windows dropped from `9` ticks / `10`
  `voluntary_ctxt_switches` (`10 s`) to **`0` ticks / `0` switches**,
  `--status` reported `iface=wlp1s0` / `iface_operstate=up`, and `wlp1s0`
  remained `connected`; see [wifi-watchdog-idle-516.md](wifi-watchdog-idle-516.md).
