# Galaxy S10+ (`beyond2lte`) Bluetooth BD Address & Setup Path — Issue #19 Phase 1

Status record, root-cause analysis, and implementation for
[#19](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/19) Phase 1
on Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, unit `mb007`): stable public
Bluetooth Device Address (BD_ADDR) programming and a clean `serdev` firmware +
BD_ADDR setup path.

> **Scope & Policy**
> - **No audio:** A2DP / HFP / SCO are explicitly excluded from Phase 1 and
>   untouched.
> - **No device identifiers or blobs:** No unit BD_ADDR, MAC address, IMEI,
>   serial number, `.hcd` firmware blob, or credential is stored here or printed
>   by any helper. Only boolean read/change comparisons (`vorher == nachher`)
>   and generic Broadcom silicon defaults (`AA:AA:AA:AA:AA:AA`,
>   `43:75:B1:00:1F:AC`, `00:00:00:00:00:00`) are recorded.
> - **Boot chain untouched:** Loader entries, `/boot/ubootefi.var`, initramfs,
>   installed DTB, and safemode were not modified.

---

## 1. Measured Baseline (`mb007`, 2026-12-02)

Environment (**measured**): `mb007` (`SM-G975F`, `beyond2lte`), kernel
`7.2.0-rc2-g936fcda04c5f #31 SMP PREEMPT`, `systemd`, `bluetooth.service`
active, `/lib/firmware/brcm/BCM4362A2.samsung,beyond2lte.hcd` present on rootfs
(176,658 bytes, device-private).

### 1.1 Available userspace tools (**measured**)
- Present: `/usr/sbin/bluetoothctl`, `/usr/sbin/rfkill`, `/usr/sbin/systemctl`,
  `python3`, `/sys/kernel/debug/bluetooth/hci0/*`, Linux Bluetooth MGMT socket
  (`AF_BLUETOOTH`, `BTPROTO_HCI`, `HCI_CHANNEL_CONTROL`).
- Absent on `mb007`: `btmgmt`, `hciconfig`, `btmon`, `hciattach`, `btattach`.

### 1.2 Why `hciattach` is not used (**measured** + tree inspection)
- `&serial1` (`10840000.serial`, `ttySAC1`, `uart-has-rtscts`) defines an
  in-tree `serdev` child node `bluetooth { compatible = "brcm,bcm4329-bt"; ... }`
  bound directly by built-in `hci_uart_bcm` (`CONFIG_SERIAL_DEV_BUS=y`,
  `CONFIG_SERIAL_DEV_CTRL_TTYPORT=y`, `CONFIG_BT_HCIUART=y`,
  `CONFIG_BT_HCIUART_BCM=y`, `serdev` `serial0-0` → `hci0`).
- Because the kernel `serdev` bus owns the UART directly (no userspace
  `/dev/ttySAC1` line discipline attach), legacy `hciattach` / `btattach` is
  superseded by `hci_uart_bcm`.

### 1.3 Early-boot state before rebind (**measured**)
- `hci_uart_bcm serial0-0` probes at `t = 0.257 s` inside the initramfs before
  rootfs is mounted, cannot load `brcm/BCM4362A2.samsung,beyond2lte.hcd`, and
  leaves `hci0` on unpatched ROM firmware:
  - `dmesg`: `BCM: chip id 149`, `BCM4375B1`,
    `BCM4362A2 (000.017.017) build 0000`, `firmware Patch file not found`.
  - `/sys/kernel/debug/bluetooth/hci0/hci_revision` = `0`, `hci_version` = `9`,
    `manufacturer` = `15` (`0x000f`).
  - `MGMT_OP_READ_INFO` (`0x0004`): controller BD_ADDR is Broadcom ROM default
    **`AA:AA:AA:AA:AA:AA`** (`BDADDR_BCM43430A1`, `read=yes`, `is_default=yes`).
  - `MGMT_OP_READ_CONFIG_INFO` (`0x0037`): `supported_options = ['public-address']`,
    `missing_options = []`.
- Why `AA:AA:AA:AA:AA:AA` did not trigger `HCI_QUIRK_INVALID_BDADDR`: in
  `drivers/bluetooth/hci_bcm.c:bcm_setup()`, when `btbcm_initialize()` fails to
  find the `.hcd` patch, `fw_load_done` remains `false` and `bcm_setup()`
  returns early (`if (!fw_load_done) return 0;`), skipping `btbcm_finalize()`,
  `btbcm_check_bdaddr()`, operational baudrate, and `host-wakeup` IRQ/sleep
  setup.

### 1.4 State after `serial0-0` rebind & `.hcd` patchram (**measured**)
- Unbinding and rebinding `serial0-0` on `hci_uart_bcm` after rootfs mount
  downloads `/lib/firmware/brcm/BCM4362A2.samsung,beyond2lte.hcd` in ~20 s:
  ```text
  hci_uart_bcm serial0-0: supply vbat not found, using dummy regulator
  hci_uart_bcm serial0-0: supply vddio not found, using dummy regulator
  Bluetooth: hci0: BCM: chip id 149
  Bluetooth: hci0: BCM: features 0x0f
  Bluetooth: hci0: BCM4375B1
  Bluetooth: hci0: BCM4362A2 (000.017.017) build 0000
  Bluetooth: hci0: BCM4362A2 'brcm/BCM4362A2.samsung,beyond2lte.hcd' Patch
  Bluetooth: hci0: BCM: features 0x0f
  Bluetooth: hci0: BCM4375B1 Beyond SEMCO BT EPA E43 Ant0 [Baseline: 0173]
  Bluetooth: hci0: BCM4362A2 (000.017.017) build 0173
  ```
- `/sys/kernel/debug/bluetooth/hci0/hci_revision` = `173` (`patched=yes`).
- However, `MGMT_OP_READ_INFO` (`0x0004`) revealed that **even after `.hcd`
  patchram**, the controller reports the Broadcom silicon default address
  **`43:75:B1:00:1F:AC`** (`{0xac, 0x1f, 0x00, 0xb1, 0x75, 0x43}` — identical
  pattern to `BDADDR_BCM4345C5` = `43:45:C5:00:1F:AC` and `BDADDR_BCM43341B` =
  `43:34:1B:00:1F:AC` in `drivers/bluetooth/btbcm.c`).
- Because `43:75:B1:00:1F:AC` is not in `btbcm_check_bdaddr()`'s list,
  `HCI_QUIRK_INVALID_BDADDR` was not set and `hci0` stayed on the generic
  Broadcom default address (`read=yes`, `is_default=yes`).

---

## 2. Stock Evidence, Mainline Tree Analysis & Reference

### 2.1 Stock source of BD_ADDR (**stock evidence**)
Inspected `PARTLABEL=vendor` (`/dev/sda26`) and `PARTLABEL=efs` (`/dev/sda3`)
strictly read-only (immediately unmounted; no raw address logged):
- `vendor/etc/init/init.exynos9820.rc`:
  ```rc
  setprop ro.bt.bdaddr_path "/mnt/vendor/efs/bluetooth/bt_addr"
  ```
- `efs:/bluetooth/bt_addr` exists and contains a 17-byte ASCII colon-separated
  (`XX:XX:XX:XX:XX:XX`) globally-administered unicast BD_ADDR (`zero=no`,
  `broadcast=no`, `multicast=no`, `locally_administered=no`), distinct from
  `efs:/wifi/.mac.info`.
- Conclusion (**stock evidence** + **measured**): BCM4375B1 on `beyond2lte` has
  no per-unit BD_ADDR burned into chip OTP/efuse. Stock Android loads the
  address from `efs:/bluetooth/bt_addr` (`ro.bt.bdaddr_path`) and writes it to
  the controller via Broadcom vendor HCI command `0xFC01` (`Write_BD_ADDR`).

### 2.2 Mainline kernel capabilities in this tree (tree inspection)
- `drivers/bluetooth/btbcm.c:148`: `btbcm_set_bdaddr()` already implements
  Broadcom vendor HCI opcode `0xFC01`.
- `drivers/bluetooth/hci_bcm.c:591`: wires `hu->hdev->set_bdaddr = btbcm_set_bdaddr`,
  which automatically enables `MGMT_OP_SET_PUBLIC_ADDRESS` (`0x0039`,
  `net/bluetooth/mgmt.c:8125`) as well as DT `local-bd-address` application
  (`net/bluetooth/hci_sync.c:5083`).
- `net/bluetooth/hci_sync.c:3608`: `hci_dev_get_bd_addr_from_property()` reads
  `local-bd-address` (6-byte little-endian `uint8-array`) from
  `dev_fwnode(hdev->dev.parent)` (which `hci_serdev.c:358` sets to
  `&hu->serdev->dev`, i.e. the `&serial1/bluetooth` DT node) and explicitly
  ignores an all-zero `[00 00 00 00 00 00]` placeholder.
- **Gap found in `drivers/bluetooth/hci_bcm.c:645`:** `hci_bcm` only set
  `HCI_QUIRK_USE_BDADDR_PROPERTY` if `HCI_QUIRK_INVALID_BDADDR` was already set.
  For BCM4375B1 (`43:75:B1:00:1F:AC`), a bootloader-populated
  `local-bd-address` DT property would therefore be ignored.
- **Why `43:75:B1:00:1F:AC` was NOT added to `HCI_QUIRK_INVALID_BDADDR` in
  `btbcm.c`:** `beyond1lte` (`mb013`) shares `drivers/bluetooth/btbcm.c` and
  currently runs `beyond1lte-bt-firmware.service` without a public BD_ADDR
  setter or bootloader DT patching. Forcing `HCI_QUIRK_INVALID_BDADDR` would
  strand `beyond1lte` in `HCI_UNCONFIGURED` and regress `bluetoothctl power on`
  on `mb013`. Checking for a non-zero `local-bd-address` in `hci_bcm.c`
  (matching `drivers/bluetooth/btnxpuart.c:1898-1902`) enables the mainline DT
  path cleanly with zero regression on `beyond1lte`.

### 2.3 Reference (`butztill/s10-linux`, local read-only check)
- **Reference:** `/home/user/butztill-s10-linux/dts/s10-production-20261026.dts`
  defines `serial@10840000/bluetooth` (`brcm,bcm4349-bt`) without a
  `local-bd-address` property or BD_ADDR helper; `docs/public/STATUS.md` notes
  initialization/suspend timeouts remain and Bluetooth audio is not qualified.

---

## 3. Implementation

Both the mainline DT path and the device-only runtime setup path (needed until
U-Boot patches `local-bd-address` from EFS and/or `.hcd` is in early boot) are
implemented cleanly:

1. **Kernel driver (`drivers/bluetooth/hci_bcm.c`):**
   In `bcm_setup()` after `btbcm_finalize()`, set `HCI_QUIRK_USE_BDADDR_PROPERTY`
   when either `HCI_QUIRK_INVALID_BDADDR` is set **or** `&hu->serdev->dev`
   provides a non-zero `local-bd-address` DT property. All-zero placeholders
   are ignored so boards without bootloader patching are not forced into
   `HCI_UNCONFIGURED`.
2. **Device Tree (`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`):**
   Added `local-bd-address = [00 00 00 00 00 00];` placeholder under
   `&serial1/bluetooth` (following the upstream `arch/arm64/boot/dts/apple/*.dts`
   convention; never hardcoded in-tree).
3. **DT Binding (`Documentation/devicetree/bindings/net/bluetooth/brcm,bluetooth.yaml`):**
   Added `- $ref: bluetooth-controller.yaml#` under `allOf:` so
   `local-bd-address` is schema-valid.
4. **Device-only userspace boot-setup path (`tools/s10-bt/`):**
   - `tools/s10-bt/s10-bt-setup.py`: pure Python 3 stdlib helper using the
     Linux Bluetooth MGMT socket (`AF_BLUETOOTH`, `HCI_CHANNEL_CONTROL`; no
     `btmgmt`/`hciconfig`/`hciattach` needed), `flock`-serialized:
     1. Rebinds `serial0-0` on `hci_uart_bcm` when `hci_revision == 0` and
        `/lib/firmware/brcm/BCM4362A2.samsung,beyond2lte.hcd` is present
        (`build 0000` → `build 0173`).
     2. Reads & validates the device-private BD_ADDR from
        `/etc/bluetooth/beyond2lte-bdaddr` (mode `0600`, one-time extracted
        read-only from `PARTLABEL=efs` via `--init-bdaddr-from-efs`), rejects
        all-zero, broadcast, multicast, and known Broadcom default addresses.
     3. Programs the public BD_ADDR via `MGMT_OP_SET_PUBLIC_ADDRESS` (`0x0039`
        → kernel `btbcm_set_bdaddr()` / HCI `0xFC01`), tolerating transient
        `MGMT_STATUS_INVALID_INDEX` (`0x11`) while `HCI_CONFIG` is active, and
        verifies readback (`read=yes`, `changed=yes|no`, `before_eq_after`,
        `matches_target=yes`). Raw BD addresses are never printed or logged.
   - `tools/s10-bt/beyond2lte-bt-setup.service`: `systemd` oneshot unit
     (`After=local-fs.target sys-kernel-debug.mount`,
     `Before=bluetooth.service bluetooth.target`, `WantedBy=multi-user.target`
     so udev `bluetooth.target` events during rebind cannot re-trigger it;
     runs in parallel with `sshd.service`).
   - `tools/s10-bt/test-s10-bt-setup.py`: offline unit test suite (8 tests,
     no root, verifies redaction guarantee).

---

## 4. Verification & Measured Evidence (`mb007`, 2026-12-02)

All checks below were **measured** on `mb007` (`7.2.0-rc2-g936fcda04c5f`, no
full kernel build, no `/boot` changes, no reboot):

- **Compile-check (changed targets only):**
  ```sh
  PATH=/usr/lib/llvm21/bin:$PATH make O=out ARCH=arm64 LLVM=1 -j6 \
    drivers/bluetooth/hci_bcm.o exynos/exynos9820-beyond2lte.dtb
  ```
  Exit `0`, zero warnings. `dtc -I dtb -O dts` on
  `out/arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dtb` confirms
  `local-bd-address = [00 00 00 00 00 00];` inside `bluetooth` under
  `serial@10840000`.
- **Offline unit tests (`make -C tools/s10-bt test`):** `8` passed, `0` failed
  (including explicit assertion that the test BD_ADDR never appears in
  stdout/stderr).
- **Live MGMT `SET_PUBLIC_ADDRESS` & power-cycle stability (measured):**
  - Before: `hci_revision=173`, `is_bcm4375_def=True`, `matches_target=False`.
  - `MGMT_OP_SET_POWERED(0)` → `status=0x00`; `MGMT_OP_SET_PUBLIC_ADDRESS`
    (`0x0039`) with stock `efs:/bluetooth/bt_addr` → `status=0x00`.
  - After set, after `SET_POWERED(1)`, and after an additional off→on power
    cycle: `vorher == nachher: False`, `changed: True`,
    `matches_stock_efs: True`, `stable_across_power_cycle: True`,
    `is_bcm4375_def: False`, `is_zero: False`, `0` kernel warnings/errors.
  - Cross-check: `bluetoothctl show` reports type `public` and matches both
    `/sys/kernel/debug/bluetooth/hci0/identity` and `efs:/bluetooth/bt_addr`
    (addresses redacted).
- **Live end-to-end `s10-bt-setup` & `systemd` unit verification (measured):**
  - `sudo make -C tools/s10-bt install` + `sudo /usr/local/sbin/s10-bt-setup --init-bdaddr-from-efs`:
    created `/etc/bluetooth/beyond2lte-bdaddr` (`0600 root:root`, 18 bytes,
    device-private).
  - `systemd-analyze verify /etc/systemd/system/beyond2lte-bt-setup.service`:
    no warnings or ordering cycles for `beyond2lte-bt-setup.service`.
  - `sudo /usr/local/sbin/s10-bt-setup --force-rebind`:
    rebound `serial0-0`, loaded `BCM4362A2.samsung,beyond2lte.hcd`
    (`hci_revision=173`), updated BD_ADDR (`read=yes changed=yes
    before_eq_after=no matches_target=yes
    class=bcm4375b1-default->valid-unicast-global`), exit `0`.
  - `sudo systemctl restart beyond2lte-bt-setup.service`:
    `Active: active (exited)`, `status=0/SUCCESS` in `119 ms`, idempotent
    (`skipping rebind`, `read=yes changed=no before_eq_after=yes
    matches_target=yes class=valid-unicast-global->valid-unicast-global`),
    zero raw BD addresses in `journalctl`.
  - Final `sudo /usr/local/sbin/s10-bt-setup --status`:
    `serdev=serial0-0`, `hci=hci0`,
    `firmware=/lib/firmware/brcm/BCM4362A2.samsung,beyond2lte.hcd`,
    `hci_revision=173`, `patched=yes`, `bdaddr_read=yes`,
    `bdaddr_class=valid-unicast-global`, `bdaddr_is_default=no`,
    `bdaddr_matches_file=yes`, `powered=yes`.

---

## 5. Remaining Work (Later Phases of Issue #19)

- Unattended post-reboot verification of `beyond2lte-bt-setup.service` (and
  optionally bootloader-populated DT `local-bd-address` once Coordinator builds
  a kernel with the `hci_bcm.c` + DTS change) to confirm BD_ADDR stability
  across cold/warm boots.
- Pairing and reconnect persistence test across reboot (keyboard or non-audio
  peripheral; Phase 2).
- Suspend/resume behaviour under [#14](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/14).
- A2DP/HFP audio stays out of scope until audio support lands in its own issue.

---

## 6. Unattended Boot Verification on `7.2.0-rc2-g9655a1cd8375` (2026-12-02)

First boot of the Coordinator-built kernel containing the `hci_bcm.c` +
DTS change (PR #130), one-shot entry, booted 01:53 UTC.

- **Measured failure:** `beyond2lte-bt-setup.service` exited `1` at boot:
  `failed to apply public BD_ADDR on hci0: controller BD_ADDR did not update
  to target after SET_PUBLIC_ADDRESS`. `dmesg` showed the patchram download
  (`build 0000` -> `build 0173`, `BCM4375B1 Beyond SEMCO BT EPA E43 Ant0
  [Baseline: 0173]`) but the controller only became answerable **~19 s**
  later (kernel log 891 s -> 909 s), while the helper's readback window was
  10 s. MGMT `READ_INFO` reported `0x11` (index unavailable) in between.
- **Measured proof of correctness:** a manual re-run after the controller
  settled applied the address on the first try
  (`read=yes changed=yes before_eq_after=no matches_target=yes
  class=bcm4375b1-default->valid-unicast-global`, exit `0`).
- **Fix (PR #131):** readback poll extended to 45 s per attempt with up to
  3 attempts (each retry re-reads the controller address first), log/err
  flushed so `journalctl` shows the failing stage, `TimeoutStartSec`
  90 s -> 240 s. Offline suite `make -C tools/s10-bt test` 10/10 pass
  (includes two regression tests for the transient window and retry path).
- **Post-fix verification on the same boot:** `systemctl restart
  beyond2lte-bt-setup.service` -> `active (exited)`, status `0`, log
  `read=yes changed=no before_eq_after=yes matches_target=yes
  class=valid-unicast-global->valid-unicast-global` in 134 ms. The helper
  installed at `/usr/local/sbin/s10-bt-setup` was updated to the PR #131
  version. A clean unattended boot re-run remains the closing evidence for
  this phase.

---

## 7. Unattended Boot on `7.2.0-rc2-g38b0e16cdc9c` and Unit Timeout Fix (2026-12-02)

First boot of the Coordinator-built kernel `7.2.0-rc2-g38b0e16cdc9c`
(origin/main `38b0e16cd`, contains PR #130 + #131), one-shot entry, booted
04:25 UTC. The unit's 3-attempt retry path from PR #131 ran, but was killed
by systemd at `TimeoutStartSec=240` (status `15/TERM`) after attempt 2/3 —
the documented worst case is ~325 s (each attempt waits up to 45 s plus a
45 s power-cycle pause), so the unit timeout defeated the retry logic
itself.

- **Fix (PR #137):** `TimeoutStartSec` 240 s -> 600 s in
  `tools/s10-bt/beyond2lte-bt-setup.service`; installed on the device
  (`TimeoutStartUSec=10min`), helper unchanged.
- **Measured failure mode on this boot:** after the 04:25 boot the hci0
  MGMT interface stayed in `HCI_SETUP/HCI_CONFIG` ("unavailable", status
  `0x11`) through all 3 attempts even with the 600 s budget; the power-cycle
  recovery inside `_apply_public_bdaddr_once` (bring-up via MGMT power
  toggle) did not recover the index on this boot.
- **Measured recovery:** `sudo /usr/local/sbin/s10-bt-setup --force-rebind`
  (full serdev unbind/rebind + patchram re-download) applied the address on
  the first try: `read=yes changed=yes before_eq_after=no matches_target=yes
  class=bcm4375b1-default->valid-unicast-global`, exit `0`. Immediately
  after, `systemctl start beyond2lte-bt-setup.service` -> `active (exited)`,
  status `0`, log `read=yes changed=no before_eq_after=yes
  matches_target=yes class=valid-unicast-global->valid-unicast-global`.
- **Open for the next tick:** the 07:26 UTC return reboot to the production
  default provides the clean unattended cold-boot re-run of the unit with
  the 600 s timeout; if the MGMT-unavailable state recurs across boots, the
  helper needs a `--force-rebind` fallback instead of only MGMT power
  cycling (candidate for the next #19 package).

---

## 8. Phase 2: `serdev` Rebind Fallback for Stuck MGMT Index (2026-12-02)

### 8.1 Root cause & measured recovery chain (`mb007`, `7.2.0-rc2-g38b0e16cdc9c`)
- **Observed failure (measured, 04:25 UTC boot):** even with
  `TimeoutStartSec=600` (PR #137, installed on `mb007`), `hci0` remained stuck
  in `HCI_SETUP/HCI_CONFIG` (MGMT status `0x11` / `MGMT_STATUS_INVALID_INDEX`)
  through all 3 retry attempts of `apply_public_bdaddr()`. Waiting across the
  45 s retry pauses / internal MGMT power-cycle path in
  `_apply_public_bdaddr_once()` did not clear the wedged `hci0` MGMT index on
  that boot.
- **Measured recovery chain:**
  1. `sudo /usr/local/sbin/s10-bt-setup --force-rebind` (full `serial0-0`
     `hci_uart_bcm` unbind/rebind + `.hcd` patchram reload) recovered `hci0`
     and programmed the public BD_ADDR on the **first attempt**:
     `read=yes changed=yes before_eq_after=no matches_target=yes
     class=bcm4375b1-default->valid-unicast-global`, exit `0`.
  2. Immediately afterwards, `systemctl start beyond2lte-bt-setup.service`
     completed `active (exited)` with status `0` (`read=yes changed=no
     before_eq_after=yes matches_target=yes
     class=valid-unicast-global->valid-unicast-global`).
  3. Subsequent `systemctl restart beyond2lte-bt-setup.service` on the
     already-patched, responsive `serdev` without rebind completed idempotently
     in `134 ms`.

### 8.2 Helper fix (`tools/s10-bt/s10-bt-setup.py`)
Added a one-shot, non-recursive `serdev` rebind fallback as an explicit
**Step 3** (`_fallback_rebind_and_apply()`) in `_run_setup()`:
- **Zero behavior change on the normal path:** Step 1 (initial patchram check /
  rebind when `hci_revision == 0`) and Step 2 (first attempt + up to 3 retries
  of `apply_public_bdaddr()`) remain unchanged when the controller responds on
  MGMT.
- **Targeted trigger:** `wait_read_info()` and `_apply_public_bdaddr_once()`
  distinguish persistent MGMT index unavailability (`MgmtIndexUnavailableError`
  for status `0x11` / readback `None`, or MGMT socket `TimeoutError`) from hard
  command rejections (e.g. `status=0x03`). Only persistent unavailability after
  Step 2 exhausts its attempts enters Step 3.
- **Unambiguous service caller path (no recursion):** Step 3 runs at most once
  as a linear stage inside `_run_setup()` (never recursing into `_run_setup()`
  or re-execing under the `flock`). It opens a fresh `MgmtClient` socket after
  `rebind_serdev()` and resolves the post-rebind `hciX` name/index. `--status`
  and `--init-bdaddr-from-efs` never reach `_run_setup()`; `--no-rebind` and
  missing `.hcd` firmware refuse the fallback unbind cleanly.
- **Unit timeout budget (`TimeoutStartSec=600`):**
  - Removed the redundant 45 s sleep after the final failed attempt in
    `apply_public_bdaddr()` (reducing 3-attempt MGMT-unavailable wait from
    `270 s` to `225 s`).
  - Bounded `_run_setup()` by a `540 s` deadline (`DEFAULT_SETUP_BUDGET`, 60 s
    headroom below `TimeoutStartSec=600`), reserving `120 s`
    (`FALLBACK_RESERVE_SECONDS`) so Step 2 never starves Step 3.
  - Simulated timings: ~`40 s` normal cold boot (~`134 ms` warm restart),
    ~`286 s` for the 04:25 UTC stuck-MGMT boot + fallback recovery, and
    strictly `<= 540 s` (< `600 s`) even if both Step 2 and Step 3 fail
    completely.

### 8.3 Verification & Remaining Phase-2 Checks
- **Offline verification (host, no device touched):**
  - `python3 -m py_compile tools/s10-bt/s10-bt-setup.py tools/s10-bt/test-s10-bt-setup.py`: exit `0`.
  - `make -C tools/s10-bt test`: `18/18` tests passed (original `10` tests + `8`
    new regression tests covering normal-path invariance, stuck-MGMT recovery
    both from already-patched and `rev=0` boot states, `--no-rebind`, missing
    firmware guard, non-unavailable MGMT errors, one-shot non-recursion, BD_ADDR
    redaction, and virtual-clock timeout-budget verification `< 600 s`).
- **Pending Coordinator live verification (not run in this package):**
  - Install updated `s10-bt-setup` on `mb007` and verify unattended cold-boot
    execution of `beyond2lte-bt-setup.service` across the next reboot round.
  - Non-audio peripheral pairing and reconnect persistence across reboot
    (A2DP/HFP/SCO audio remains excluded).

## 9. Boot-Unit Bounded Retry for Transient MGMT Failures (2026-12-02)

### 9.1 Measured failure on the `7.2.0-rc2-g4b3dd2b0a7e9` boot

Unattended boot at `06:59:55 UTC` on the one-shot kernel
`7.2.0-rc2-g4b3dd2b0a7e9` (origin/main `4b3dd2b0a`, contains PR #140):

- `beyond2lte-bt-setup.service` ran the PR #140 path: 3 MGMT attempts failed
  with `hci0 remained unavailable on MGMT (HCI_SETUP/HCI_CONFIG)`, the
  one-shot `serdev` rebind fallback became ready (`hci0 on serial0-0
  (hci_revision=173)`), but the 2 fallback attempts failed again with the
  same MGMT-unavailable error. Unit exited `1` at `07:07:30 UTC`.
- The **same helper binary, unchanged**, succeeded when run manually at
  `07:16 UTC`: `hci0 BD_ADDR: read=yes changed=yes before_eq_after=no
  matches_target=yes class=bcm4375b1-default->valid-unicast-global`, exit `0`.
- `sudo /usr/local/sbin/s10-bt-setup --status` then reported
  `bdaddr_read=yes`, `bdaddr_class=valid-unicast-global`,
  `bdaddr_matches_file=yes`, `powered=yes`.

**Conclusion (measured):** the MGMT-index failure is *transient*, not
deterministic — the identical code path succeeded ~9 minutes later on the
same boot. A hard boot-time failure therefore discards a recoverable
situation.

### 9.2 Fix: bounded boot wrapper with one delayed retry

- New `tools/s10-bt/s10-bt-setup-boot.sh` (installed as
  `/usr/local/sbin/s10-bt-setup-boot`), used as `ExecStart=` of
  `beyond2lte-bt-setup.service`:
  - Runs `/usr/local/sbin/s10-bt-setup` once. On success, exit `0`.
  - On a *permanent* configuration problem (missing or invalid
    device-private BD_ADDR file) it does **not** retry — that needs a human.
  - Otherwise it waits `90 s` and runs the helper once more.
  - Enforces its own wall-clock budget of `1140 s`
    (`S10_BT_TOTAL_BUDGET`) and skips the retry when the remaining budget is
    insufficient.
  - Writes a short status line to `/var/log/s10-bt-setup-boot.log`; no raw
    BD address, MAC, SSID or serial number is ever logged.
- `beyond2lte-bt-setup.service`: `ExecStart=/usr/local/sbin/s10-bt-setup-boot`,
  `TimeoutStartSec=1170` (above the wrapper's own 1140 s budget). No other
  unit semantics changed (`RemainAfterExit`, `Before=bluetooth.service`
  ordering, all `ConditionPathExists` guards kept).
- `tools/s10-bt/Makefile`: `install`/`uninstall` now also install/remove the
  wrapper.

No audio configuration, no pairing, no kernel source change, no rebuild, no
reboot, no loader/`ubootefi.var`/initramfs/DTB change. The three loader
entries and the safemode entry are untouched.

### 9.3 On-device verification (measured, `mb007` 2026-12-02)

- `sudo make install` in `tools/s10-bt` installed the wrapper and the updated
  unit; `systemd-analyze verify /etc/systemd/system/beyond2lte-bt-setup.service`
  reported no unit error.
- `sudo systemctl restart beyond2lte-bt-setup.service`:
  `Result=success`, `ExecMainStatus=0`, unit `active`.
- `/var/log/s10-bt-setup-boot.log`:
  `2026-12-02T07:21:32Z setup succeeded on first attempt`.
- `sudo /usr/local/sbin/s10-bt-setup --status`: `bdaddr_read=yes`,
  `bdaddr_class=valid-unicast-global`, `bdaddr_matches_file=yes`,
  `powered=yes`.

### 9.4 Still open

- Unattended cold-boot verification of the retry path on the next reboot
  round (needs a boot where the first attempt fails).
- Non-audio peripheral pairing and reconnect persistence across reboot (tooling
  added in Phase 3 below; live measurement pending).
- Audio (A2DP/HFP/SCO) remains excluded by policy.

---

## 10. Phase 3: Non-Audio Pairing & Reconnect Persistence Tooling (2026-12-02)

> **Status: Repo-only preparation — live pairing NOT yet measured**
>
> This phase adds the pairing and post-reboot reconnect verification tooling
> and offline host tests without touching `mb007` (preserving the ongoing WLAN
> soak and scheduled return reboot). Live on-device pairing and post-reboot
> reconnect verification will be executed by the Coordinator on the next reboot
> run.

### 10.1 Tool overview (`tools/s10-bt/s10-bt-pairing.py`)

Pure Python 3 standard library helper (installed as
`/usr/local/sbin/s10-bt-pairing` via `make -C tools/s10-bt install`) using
systemd `busctl` (BlueZ D-Bus `org.freedesktop.DBus.ObjectManager` /
`org.bluez.Adapter1` / `org.bluez.Device1`) and `/usr/sbin/bluetoothctl`
(`Agent1` registration). No third-party Python packages, no firmware blobs, and
**no audio profiles (A2DP/HFP/HSP/SCO/AVRCP/LE Audio)** are configured or
permitted.

1. **`status` (strictly read-only):**
   - Queries BlueZ D-Bus `GetManagedObjects` without mutating adapter power,
     discovery, or device state.
   - Reports `adapter_present`, `powered`, `address_type`, `bdaddr_class`
     (e.g. `valid-unicast-global` or `bcm4375b1-default`), `bdaddr_is_default`,
     `matches_target` against the device-private file
     `/etc/bluetooth/beyond2lte-bdaddr` (`0600`), `paired_count`,
     `connected_count`, `paired_devices`, and `connected_devices` (supports
     `--json` and `--require-ready`).
2. **`pair` (non-audio keyboard / mouse / HID only):**
   - Pre-flight check refuses pairing if the adapter is absent, unpowered,
     still on a Broadcom default BD_ADDR, or mismatched against
     `/etc/bluetooth/beyond2lte-bdaddr` (BlueZ stores link keys under the
     controller BD_ADDR, so pairing on a default address would break across
     reboots).
   - Enforces the **#19 non-audio policy**: refuses any peripheral advertising
     audio UUIDs (A2DP/HFP/HSP/AVRCP/LE Audio), audio icons, or Audio/Video
     Class-of-Device (`rc=2`, `result=REFUSED`), rejects audio service
     authorization prompts during pairing, and disconnects immediately if
     post-pairing SDP reveals audio profiles.
   - Supports `bluetoothctl`-backed `Agent1` pairing (`--capability
     KeyboardDisplay|KeyboardOnly|DisplayYesNo|NoInputNoOutput`, optional
     `--pin` for keyboard `RequestPinCode`/`RequestPasskey`, `trust`,
     `connect`), direct D-Bus `Device1` mode (`--dbus-only`), and non-mutating
     `--dry-run`.
3. **`verify-reconnect` (post-reboot persistence check):**
   - Passively polls BlueZ D-Bus `GetManagedObjects` (read-only by default;
     optional `--trigger-connect` for opt-in `Device1.Connect`) for up to
     `--wait` seconds after reboot.
   - Checks seven invariants: `adapter_present`, `powered`, `bdaddr_stable`,
     `paired_persisted`, `trusted_persisted`, `reconnected`, and
     `non_audio_only`.
   - Emits a concise redacted summary (stdout, `--json`, and optional
     `--summary-file`).

### 10.2 Usage on `beyond2lte` (for the next Coordinator reboot run)

```sh
# 1. Install helper (after pulling main)
sudo make -C tools/s10-bt install

# 2. Read-only controller & paired-device check (must show matches_target=yes)
sudo /usr/local/sbin/s10-bt-pairing status --require-ready

# 3. Pre-flight check and non-audio HID pairing (example: BT keyboard)
sudo /usr/local/sbin/s10-bt-pairing pair --alias "BT Keyboard" --device-type keyboard --dry-run
sudo /usr/local/sbin/s10-bt-pairing pair --alias "BT Keyboard" --device-type keyboard

# 4. After reboot: verify persistence and automatic reconnect (redacted summary)
sudo /usr/local/sbin/s10-bt-pairing verify-reconnect \
  --alias "BT Keyboard" --wait 30 --summary-file /tmp/bt-reconnect-summary.txt
```

### 10.3 Redaction rules (strict, defense-in-depth)

- Raw controller and peripheral BD/MAC addresses (`XX:XX:XX:XX:XX:XX` and
  `XX-XX-XX-XX-XX-XX`), BlueZ device object paths (`dev_XX_XX_XX_XX_XX_XX`),
  PIN/passkey inputs, SSIDs, IMEIs (15-digit identifiers), and serial numbers
  are **never** emitted to stdout, stderr, JSON output, summary files, or the
  repository.
- Even if BlueZ falls back to using a peripheral's dash-separated MAC address
  as `Device1.Alias`, `sanitize_alias()` and `redact_text()` replace it with
  `<redacted-addr>`.
- Controller identity is represented solely as `bdaddr_class` plus boolean
  `matches_target` compared in-memory against `/etc/bluetooth/beyond2lte-bdaddr`
  (`0600`, device-private, never committed to git).

### 10.4 Offline host verification (`make -C tools/s10-bt test`)

Verified on host without touching `mb007` (mocked BlueZ D-Bus `busctl` JSON
payloads and mock `bluetoothctl` subprocesses, synthetic locally-administered
test addresses):

- `python3 -m py_compile tools/s10-bt/s10-bt-setup.py tools/s10-bt/test-s10-bt-setup.py tools/s10-bt/s10-bt-pairing.py tools/s10-bt/test-s10-bt-pairing.py`: exit `0`.
- `make -C tools/s10-bt check-pairing`: **`16/16` tests passed** (covering
  `busctl` variant JSON parsing, strictly read-only `status`, MAC-fallback
  alias redaction, default-BD_ADDR refusal, A2DP/HFP/LE Audio refusal pre-pair
  and post-SDP, `Agent1` PIN prompt handling without trailing newlines, audio
  service prompt refusal, `--dbus-only` BLE mouse discovery/pairing, `--dry-run`,
  passive post-reboot `verify-reconnect`, opt-in `--trigger-connect`, and
  summary-file redaction).
- `make -C tools/s10-bt test`: **`34/34` tests passed** (`18/18` setup tests +
  `16/16` pairing tests).

### 10.5 Still open (Coordinator live execution)

- Live on-device execution of `s10-bt-pairing status`, non-audio HID peripheral
  `pair`, and post-reboot `verify-reconnect` on `mb007` (**not yet measured**).
- Unattended cold-boot verification of `s10-bt-setup-boot` retry path from §9
  (now measured in §11.1 below; hardened with a periodic systemd retry timer in
  §11.2).
- Audio (A2DP/HFP/SCO) remains excluded by policy.

---

## 11. Phase 4: Unattended-Boot Measurements & Periodic Retry-Timer Hardening (2026-12-02)

> **Measured vs. Design separation**
> - **§11.1 is measured** by the Coordinator on `mb007` across three unattended
>   boots on 2026-12-02.
> - **§11.2–§11.3 are repo-only design & offline host verification** — no device
>   access, no `make install`, no kernel/DTB/initramfs/loader/`ubootefi.var`
>   change, no reboot, and no audio (A2DP/HFP/SCO). Live on-device verification
>   of the retry timer is deferred to the Coordinator after the running WLAN soak
>   and scheduled one-shot return.

### 11.1 Measured unattended-boot evidence (`mb007`, 2026-12-02) — **measured**

Across three unattended boots on `mb007`, `beyond2lte-bt-setup.service` failed at
boot with the same transient MGMT-unavailable state, while a later manual re-run
in the same boot session always recovered `hci0`:

| Boot (UTC) | Kernel / build | Boot-unit run & exit | Measured MGMT error / state | Manual recovery (same boot) |
| --- | --- | --- | --- | --- |
| `06:59Z` (one-shot, cf. §9.1) | `7.2.0-rc2-g4b3dd2b0a7e9` (`4b3dd2b0a`, PR #140) | `06:59:55–07:07:30Z` (`455 s`, 3+2 attempts + serdev fallback, `hci_revision=173`), **`exit 1`** | `hci0 remained unavailable on MGMT (HCI_SETUP/HCI_CONFIG)` | `07:16Z`: `read=yes changed=yes before_eq_after=no matches_target=yes class=bcm4375b1-default->valid-unicast-global`, **`rc=0`** |
| `08:43Z` (prod default) | `7.2.0-rc2-g84a2f73956ee` (`84a2f739`) | `08:50Z` boot attempt, **`failed`** (`exit 1`) | `hci0` MGMT unavailable | `09:06Z`: succeeded on first attempt, **`rc=0`** |
| `10:48Z` (one-shot) | `5d2f7ac6e` (PR #140 + PR #144) | `10:48:12–11:03:39Z` (`914 s`, 3+2 apply attempts + serdev fallback rebind, `hci_revision=173`), **`exit 1`** | MGMT index remained in `HCI_SETUP/HCI_CONFIG` | `~11:07Z`: after fallback rebind `read=yes changed=yes before_eq_after=no matches_target=yes class=bcm4375b1-default->valid-unicast-global`, **`rc=0`** |

**Measured conclusion:**
- On BCM4375B1, the controller needs several minutes after `.hcd` patchram before
  Linux Bluetooth MGMT leaves `HCI_SETUP/HCI_CONFIG`.
- Even with the PR #144 boot wrapper (`s10-bt-setup-boot`: one 90 s delayed retry
  + PR #140 serdev fallback rebind inside a `1140 s` wall-clock budget), the
  `10:48Z` unattended boot ran `914 s` and still ended `exit 1`.
- Across all three boots, manual recovery succeeded later in the same session
  (5–18+ min after boot / initial unit failure), confirming that periodic
  post-boot retries are required rather than a single in-unit retry.

### 11.2 Retry-timer design (`tools/s10-bt/`) — **design (repo-only, not yet live-verified)**

Instead of adding an unbounded retry loop inside `s10-bt-setup.py` or inflating
the `1140 s` budget in `s10-bt-setup-boot.sh`, post-boot retry scheduling is
delegated to a pair of `systemd` drop-in units:

- **`tools/s10-bt/beyond2lte-bt-setup-retry.timer`:**
  - `OnBootSec=7min`
  - `OnUnitActiveSec=6min`
  - `Unit=beyond2lte-bt-setup-retry.service`
  - `[Install] WantedBy=timers.target`
- **`tools/s10-bt/beyond2lte-bt-setup-retry.service`:**
  - `Type=oneshot`
  - `After=beyond2lte-bt-setup.service` (prevents the `7 min` timer tick from
    interrupting an in-progress boot run such as the `914 s` `10:48Z` attempt)
  - Matching `ConditionPathExists` / `ConditionPathExistsGlob` guards
    (`/sys/bus/serial/drivers/hci_uart_bcm`, `/lib/firmware/brcm/BCM*.hcd`,
    `/etc/bluetooth/beyond2lte-bdaddr`)
  - `ExecCondition=/bin/sh -c '! systemctl is-active --quiet beyond2lte-bt-setup.service'`
  - `TimeoutStartSec=1200` (above `beyond2lte-bt-setup.service`'s `1170 s` limit)
  - `ExecStart=/usr/bin/systemctl restart beyond2lte-bt-setup.service`

**Intended runtime behavior (design):**
1. While `beyond2lte-bt-setup.service` is `failed` or `inactive`, `systemctl
   is-active --quiet` returns non-zero (`3`), so `ExecCondition` exits `0` and
   `ExecStart` restarts `beyond2lte-bt-setup.service` every `6 min`.
2. Once `beyond2lte-bt-setup.service` succeeds (`active (exited)` due to
   `RemainAfterExit=yes`), `systemctl is-active --quiet` returns `0`, so
   `ExecCondition` exits `1`. `systemd` treats `ExecCondition` exit `1..254` as
   condition-not-met (not failure) and skips `ExecStart` cleanly — subsequent
   timer ticks are quiet no-ops.
3. No unbounded loop is introduced in `s10-bt-setup.py` or
   `s10-bt-setup-boot.sh`; helper serialization remains protected by `flock` on
   `/run/s10-bt-setup.lock`, and permanent BD_ADDR file errors still exit without
   inner retry.
4. `tools/s10-bt/Makefile` (`install`/`uninstall`) and `tools/s10-bt/README.md`
   include the new retry service and timer paths (documentation/install path
   only; not installed on `mb007` in this package).

### 11.3 Offline host verification (`make -C tools/s10-bt test`) — **measured on host**

Verified offline without touching `mb007` (mocked `systemctl` binary on `PATH`
exercising the verbatim `ExecCondition` and `ExecStart` parsed from
`beyond2lte-bt-setup-retry.service`):

- `python3 -m py_compile tools/s10-bt/s10-bt-setup.py tools/s10-bt/test-s10-bt-setup.py tools/s10-bt/s10-bt-pairing.py tools/s10-bt/test-s10-bt-pairing.py tools/s10-bt/test-s10-bt-retry.py`: exit `0`.
- `make -C tools/s10-bt check-retry`: **`9/9` tests passed** (unit directives,
  ordering & `TimeoutStartSec` headroom, no raw MACs/private paths, `active`
  skip, `failed`/`inactive` restart trigger, multi-tick failure→recovery→no-op
  lifecycle, first-boot-success no-op, Makefile install/uninstall coverage).
- `make -C tools/s10-bt test`: **`43/43` tests passed** (`18` setup + `16`
  pairing + `9` retry).
- `systemd-analyze verify` on `beyond2lte-bt-setup.service`,
  `beyond2lte-bt-setup-retry.service`, and `beyond2lte-bt-setup-retry.timer`:
  `0` unit warnings or errors for all three units.

### 11.4 Pending Coordinator live verification

- Install and enable `beyond2lte-bt-setup-retry.timer` on `mb007` (`sudo make -C
  tools/s10-bt install && sudo systemctl daemon-reload && sudo systemctl enable
  --now beyond2lte-bt-setup-retry.timer`) and confirm unattended cold-boot
  auto-recovery without manual intervention (first live timer recovery measured
  in §12.1 below).
- Execute Phase 3 live non-audio HID pairing and post-reboot `verify-reconnect`.
- Audio (A2DP/HFP/SCO) remains out of scope by policy.

---

## 12. Phase 5: Live-Recovery Measurement, Health-Check & Persistence Guard (2026-12-02)

> **Measured vs. Repo-only separation**
> - **§12.1 is measured** by the Coordinator on `mb007` (`7.2.0-rc2-g5d2f7ac6e18d`,
>   `origin/main` `bb7ea91c8` with PR #148).
> - **§12.2–§12.5 are repo-only additions & offline host verification** — no
>   device access, no `make install`, no kernel/DTB/initramfs/loader/`ubootefi.var`
>   change, no reboot, and no audio (A2DP/HFP/SCO).
> - **Live pairing & reconnect persistence across reboot remains NOT measured**
>   (Phase 3 tooling exists; no live run has been executed yet).

### 12.1 Measured live retry-timer recovery (`mb007`, 2026-12-02) — **measured**

After PR #148 (`bb7ea91c8`) merged to `origin/main`, the Coordinator installed
the units (`make -C tools/s10-bt install`) and enabled
`beyond2lte-bt-setup-retry.timer` on `mb007` (kernel
`7.2.0-rc2-g5d2f7ac6e18d`):

- **Prior boot-unit failure (same boot):** `beyond2lte-bt-setup.service` had
  ended with `exit 1` during `10:48:12–11:03:39Z` (cf. §11.1).
- **First retry-timer tick (`11:23:50Z`):**
  - `ExecCondition` (`! systemctl is-active --quiet beyond2lte-bt-setup.service`):
    exited `0`.
  - `ExecStart` (`systemctl restart beyond2lte-bt-setup.service`): exited `0`.
  - Service output (redacted):
    - `hci0 on serial0-0 already patched (hci_revision=173); skipping rebind`
    - `BD_ADDR: read=yes changed=no before_eq_after=yes matches_target=yes class=valid-unicast-global->valid-unicast-global`
    - Unit exit `0`.
- **Post-recovery controller state (`bluetoothctl show`):**
  - Controller present
  - `Powered: yes`
  - `PowerState: on`
  - `Pairable: no` (no pairing device in range; normal non-pairing idle state)
  - `hci0` usable again despite the earlier `10:48:12–11:03:39Z` boot-unit
    failure.

### 12.2 Recovery health-check protocol (`tools/s10-bt/s10-bt-health.py`)

Pure Python 3 standard library helper (installed as
`/usr/local/sbin/s10-bt-health` via `make -C tools/s10-bt install`) using
strictly read-only BlueZ D-Bus inspection (`busctl --system --json=short call
org.bluez / org.freedesktop.DBus.ObjectManager GetManagedObjects`) and
read-only `systemctl show beyond2lte-bt-setup.service` (with
`/var/log/s10-bt-setup-boot.log` fallback). No pairing, no discovery, no
adapter mutation, and no audio configuration exist in this tool.

- **Reported fields (key=value and `--json`, strictly redacted):**
  - `adapter_present` (`yes`/`no`)
  - `powered` (`yes`/`no`)
  - `power_state` (BlueZ `Adapter1.PowerState`, e.g. `on`, `off`, `off-enabling`)
  - `pairable` (`yes`/`no`; both `yes` and `no` are healthy when controller is usable)
  - `bdaddr_class` (category only, e.g. `valid-unicast-global`,
    `bcm4375b1-default`; **never** raw MAC/BD_ADDR)
  - `matches_target` (`yes`/`no`/`unknown` against device-private
    `/etc/bluetooth/beyond2lte-bdaddr`)
  - `powered_flips` (count of `Powered` transitions since boot/start, tracked
    per `boot_id` in `/run/s10-bt-health/state.json` when `--update-state` is
    passed; pure CLI checks remain strictly read-only on disk)
  - `setup_last_success_age` & `last_setup_success_utc` (seconds since last
    successful `beyond2lte-bt-setup.service` run)
- **Exit codes:**
  - `0` — healthy & usable (`adapter_present=yes`, `powered=yes`,
    `power_state=on`, valid non-default `bdaddr_class`, `matches_target` not
    mismatched, and persistence guard passing if enabled).
  - `1` — controller present but unusable (`powered=no`, `power_state!=on`,
    Broadcom default/invalid/mismatched `bdaddr_class`, `matches_target=no`,
    persistence-guard failure, or BlueZ D-Bus error).
  - `2` — no Bluetooth adapter found on BlueZ D-Bus.
- **Redaction policy:** strips colon/dash MACs, BlueZ `dev_XX_...` paths,
  `/dev/...` paths, 15-digit IMEIs, `SSID=...`, IPv4 addresses, and any raw
  controller/target address from stdout, stderr, JSON, state files, baseline
  files, and marker files.

### 12.3 Unattended cold-boot proof (`beyond2lte-bt-health.{service,timer}`)

To automate proof that an unattended cold boot recovers Bluetooth within `<= N`
minutes without manual intervention:

- **`tools/s10-bt/beyond2lte-bt-health.timer`:** `OnBootSec=12min`,
  `OnUnitActiveSec=10min`, `Unit=beyond2lte-bt-health.service`,
  `WantedBy=timers.target`.
- **`tools/s10-bt/beyond2lte-bt-health.service`:** `Type=oneshot`,
  `After=bluetooth.service beyond2lte-bt-setup.service`,
  `RuntimeDirectory=s10-bt-health`, `RuntimeDirectoryPreserve=yes`,
  `ExecStart=/usr/local/sbin/s10-bt-health --adapter hci0 --marker-dir /run/s10-bt-health --update-state`.
- **Marker evaluation (strictly under `/run/s10-bt-health/`, never `/root` or
  the repository):**
  - On exit `1` or `2`, writes redacted failure details to
    `/run/s10-bt-health/unhealthy` and removes `/run/s10-bt-health/healthy`.
  - On exit `0`, removes any stale `/run/s10-bt-health/unhealthy`, writes
    redacted pass proof to `/run/s10-bt-health/healthy`, and latches
    `first_healthy_uptime` in `/run/s10-bt-health/state.json`.
  - **Acceptance criterion:** an unattended boot (zero manual commands) ends
    with `/run/s10-bt-health/healthy` present, `/run/s10-bt-health/unhealthy`
    absent, `powered=yes`, `power_state=on`, `exit_code=0`, and
    `first_healthy_uptime` recording the automated recovery window.

```sh
# Evaluate unattended-boot marker after reboot:
test -f /run/s10-bt-health/healthy && test ! -e /run/s10-bt-health/unhealthy && cat /run/s10-bt-health/healthy
```

### 12.4 BD_ADDR persistence guard (`--persistence-guard`)

Regression guard checking BD_ADDR category stability across reboots without
storing or printing raw addresses:

- Pre-reboot: `sudo /usr/local/sbin/s10-bt-health --record-baseline` saves only
  the redacted category (`bdaddr_class`, e.g. `valid-unicast-global`) to
  `/var/lib/s10-bt/bdaddr-guard.json` (refuses to record if unhealthy or on a
  Broadcom default address).
- Post-reboot: `sudo /usr/local/sbin/s10-bt-health --persistence-guard` checks
  `before_eq_after=yes` and `matches_target=yes` (plus `powered=yes`,
  `power_state=on`, non-default class).
- On any drift or mismatch: exits `1` (or `2` if adapter absent) and writes a
  clear ANSI-red, fully redacted `PERSISTENCE GUARD FAILED` diagnostic line to
  `stderr`.

### 12.5 Offline host verification (`make -C tools/s10-bt test`) — **measured on host**

Verified offline without touching `mb007` (mocked BlueZ D-Bus `busctl` JSON
payloads, mocked `systemctl`, synthetic test addresses):

- `python3 -m py_compile tools/s10-bt/*.py`: exit `0`.
- `sh -n tools/s10-bt/s10-bt-setup-boot.sh`: exit `0`.
- `make -C tools/s10-bt check-health`: **`19/19` tests passed** (full mocked
  BlueZ state matrix — no adapter / adapter off / adapter on + `Pairable: no`
  matching 11:23:50Z / adapter on + `Pairable: yes` / `PowerState` degraded /
  Broadcom default & expected-class BD_ADDR mismatches — plus `Powered`-flip
  tracking & `boot_id` reset, `systemctl` + boot-log setup-age fallback,
  `/run/` marker lifecycle, `/root` + repo write refusal, reboot persistence
  guard pass/drift/target-mismatch with red redacted stderr, strict redaction
  of MAC/dev/SSID/IMEI/IP, and systemd unit / Makefile checks).
- `make -C tools/s10-bt test`: **`62/62` tests passed** (`18` setup + `16`
  pairing + `9` retry + `19` health).
- `systemd-analyze --root=<tmp-stage> verify` on
  `beyond2lte-bt-health.service` and `beyond2lte-bt-health.timer`: exit `0`,
  `0` warnings or errors.

### 12.6 Current remaining gaps

1. **Automated unattended cold-boot recovery proof:** `beyond2lte-bt-health.{service,timer}`
   is implemented and offline-verified, awaiting Coordinator install and one
   unattended cold reboot to record `first_healthy_uptime` (`<= N` min) cleanly.
2. **Live pairing & reconnect persistence across reboot:** **still NOT measured**
   (Phase 3 `s10-bt-pairing` tooling exists, no live pairing device / reboot run
   executed yet).
3. **Bluetooth audio (A2DP/HFP/SCO):** remains out of scope by policy.

## 13. Modular `hci_uart` + 2 Mbps cold-boot patchram (`feature/bt-fast-coldboot`, `7.2.0-rc2-g95db437ec96b`)

### 13.1 Problem & root cause

With `CONFIG_BT_HCIUART=y` built into the kernel image and `&serial1/bluetooth`
lacking `max-speed`, cold boots on `56d3e88b6` hit two issues:

1. `serial0-0` probed at ~2.9 s inside initramfs before rootfs mounted, failing
   to load `brcm/BCM4362A2.samsung,beyond2lte.hcd` (`dmesg -l err`:
   `Patch file not found`), forcing `beyond2lte-bt-setup` to unbind/rebind
   `serial0-0` after `switch_root`.
2. Without `max-speed = <2000000>;` in
   `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`, patchram transferred
   over UART at 115200 bps (~18 s) instead of 2 Mbps.

### 13.2 Changes

- `arch/arm64/configs/beyond2lte_defconfig`: `CONFIG_BT_HCIUART=m`.
- `tools/s10-camera/s10-pack-initramfs`: strip `hci_uart.ko*` and `btbcm.ko*`
  from the initramfs stage and re-run `depmod` so `systemd-udevd` probes
  `serial0-0` only after `switch_root` mounts `/lib/firmware/brcm/`.
- `tools/s10-bt/s10-bt-setup.py` + service units + `tools/s10-bt/test-s10-bt-setup.py`:
  add `ensure_bt_driver_loaded()` and `wait_for_hci()` so setup waits for async
  `hci0` registration without triggering unnecessary `serdev` rebinds.
- `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`: add
  `max-speed = <2000000>;` under `&serial1/bluetooth` (ported from `beyond1lte`
  commit `9ac0e148362`).

### 13.3 Measured cold-boot verification on `mb007` (`7.2.0-rc2-g95db437ec96b`)

Booted via `pmos-mb007.conf` on `2026-12-06`:

- **`sudo dmesg -l err`**: empty (`0` errors; no `Patch file not found` on
  `serial0-0`).
- **Kernel BT timeline (`journalctl -b -k --output=short-monotonic`)**:
  - `79.392152`: `hci_uart` + Broadcom protocol registered after `switch_root`.
  - `79.749007`: `hci0: BCM4362A2 'brcm/BCM4362A2.samsung,beyond2lte.hcd' Patch`
    on first probe (`build 0000`).
  - `81.676665`: `hci0: BCM4362A2 (000.017.017) build 0173` (~1.93 s patchram at
    2 Mbps).
  - `82.192049`: `Bluetooth: MGMT ver 1.23`.
- **Service timeline**:
  - `beyond2lte-bt-setup.service`: `80.275955` -> `82.928405` (`2.652 s`),
    logging `hci0 on serial0-0 already patched (hci_revision=173); skipping rebind`
    and `read=yes changed=yes before_eq_after=no matches_target=yes class=bcm4375b1-default->valid-unicast-global`.
  - `bluetooth.service`: started at `89.035979`, before `greetd` (`96.005370`).
- **Live DT property**:
  `hexdump -C /sys/firmware/devicetree/base/soc@0/usi@108400c0/serial@10840000/bluetooth/max-speed`
  = `00 1e 84 80` (`2000000`).
- **`sudo /usr/local/sbin/s10-bt-health`**: `status=healthy`, `powered=yes`,
  `power_state=on`, `pairable=yes`, `address_type=public`,
  `bdaddr_class=valid-unicast-global`, `matches_target=yes`, `powered_flips=0`,
  `exit_code=0`.
- **`bluetoothctl --timeout 6 scan on`**: exit `0`, discovered multiple BLE
  devices.
- **`make -C tools/s10-bt test`**: `65/65` tests passed (`19` setup, `16`
  pairing, `9` retry, `21` health).
- **Companion checks on same boot**: `wlan0` UP with IPv4/IPv6, `s10-g3d-render 3`
  `207 frames / 68.9 fps`, `s10-sensorhub.service` + `iio-sensor-proxy.service`
  active (`15` IIO devices including `ssp-bcm477x-*`), `s5k2l4-capture.service`
  exited `0`, `mmcli -L` reports `[Samsung] SM-G975F`, `/dev/watchdog0` active
  (`60 s`), `/sys/fs/pstore/` empty, `tainted == 4100`.

---

## 14. SCO-over-HCI DT Routing on Linux 7.3.8 (`fix/7.3-bt-sco-hci-routing`, `7.3.8-g645d36d44f5b`)

### 14.1 Root cause
`arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts` (`&serial1/bluetooth`)
omitted `brcm,bt-pcm-int-params`, leaving `BCM4375B1` at its reset default
(`SCO_Routing=0`, external PCM pins — unconnected on `beyond2lte`, which has
no ABOX PCM link). Querying `Read_SCO_PCM_Int_Param` (`hcitool cmd 0x3f 0x001d`)
returned `00 01 00 00 00`, whereas writing `01 02 00 01 01` (`Write_SCO_PCM_Int_Param`
`0x3f 0x001c`) sets `SCO_Routing=1` (HCI transport) and persists across
`HCI_Reset` (`0x03 0x0003`).

### 14.2 Change
- `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`: added
  `brcm,bt-pcm-int-params = [01 02 00 01 01];` (per
  `Documentation/devicetree/bindings/net/bluetooth/brcm,bluetooth.yaml` and
  `arch/arm64/boot/dts/nvidia/tegra210-smaug.dts`) under `&serial1/bluetooth`
  (commit `645d36d44f5b5`).

### 14.3 Measured cold-boot verification on `mb007` (`7.3.8-g645d36d44f5b`)
- **Live DT property**:
  `hexdump -C /sys/firmware/devicetree/base/soc@0/usi@108400c0/serial@10840000/bluetooth/brcm,bt-pcm-int-params`
  returns `01 02 00 01 01`.
- **Automatic post-boot controller routing**:
  `sudo hcitool cmd 0x3f 0x001d` (`Read_SCO_PCM_Int_Param`) returns
  `01 1D FC 00 01 02 00 01 01` (`SCO_Routing=1` HCI transport) automatically
  after cold boot without manual HCI commands.
- **Health & unit suites**:
  - `sudo /usr/local/sbin/s10-bt-health --json`: `status=healthy`,
    `powered=true`, `pairable=true`, `address_type=public`,
    `bdaddr_class=valid-unicast-global`, `matches_target=yes`,
    `powered_flips=0`, `exit_code=0`.
  - `make -C tools/s10-bt test`: `68/68` tests passed (`19` setup, `17`
    pairing, `9` retry, `23` health).
- **System health**: `systemctl is-system-running == running` (`0` failed units),
  `dmesg -l err,crit,alert,emerg` empty, `debian-s10-boot-health-gate`
  `effective_default=debian-s10.conf` (`last_result=healthy`). Live A2DP/HFP
  audio still awaits a physical Bluetooth peripheral.

---

## 15. Non-Blocking `beyond2lte-bt-setup.service` & Tightened Polling (`#513`, `7.3.8-g5b658a70cfdc`)

- Updated [`tools/s10-bt/beyond2lte-bt-setup.service`](../../tools/s10-bt/beyond2lte-bt-setup.service)
  with `DefaultDependencies=no`, `After=sysinit.target local-fs.target
  sys-kernel-debug.mount`, `Conflicts=shutdown.target`, and
  `Before=bluetooth.service bluetooth.target shutdown.target` (keeping
  `WantedBy=multi-user.target`) so `multi-user.target` and `graphical.target`
  no longer block on the `1.9 s` BCM4375 patchram transfer.
- Tightened `DEFAULT_POLL_INTERVAL` (`0.25 -> 0.05`) and
  `wait_for_hci_revision(..., poll_interval=0.1)` (`0.5 -> 0.1`), and made
  `HCI_AUTO_OFF` polling opt-in (`wait_auto_off=0.0`) in
  [`tools/s10-bt/s10-bt-setup.py`](../../tools/s10-bt/s10-bt-setup.py) (`make -C
  tools/s10-bt test`: `70/70 OK`).
- **Cold-boot verification (`measured` on `mb007`,
  `boot_id=88404296-2a90-45c2-9c92-4d36b7c65447`):** `beyond2lte-bt-setup.service`
  dropped off `systemd-analyze critical-chain` (`2.028 s -> 1.930 s`),
  `multi-user.target` moved from `@4.528s` (`[9.614026]`) to `@3.274s`
  (`[8.296096]`), `graphical.target` moved from `@4.702s` (`[9.788188]`) to
  `@3.359s` (`[8.381419]`), `s10-bt-health --json` reported `status=healthy`
  (`powered=true`, `pairable=true`, `matches_target=yes`,
  `bdaddr_class=valid-unicast-global`, `powered_flips=0`), and `0` failed units
  (`system`, `debian@1000`, `user@10000`); see
  [bt-setup-fast-513.md](bt-setup-fast-513.md).
