# Galaxy S10 (`beyond1lte`) bring-up evidence

Hardware evidence and bring-up measurements for Samsung Galaxy S10 (SM-G973F, `beyond1lte`). Public logs and notes must not contain serial numbers, MAC/IP addresses, credentials or firmware payloads.

## Running DTB source identification (mb013)

### Environment
- Unit: mb013 (Samsung Galaxy S10 SM-G973F)
- Running kernel: `7.2.0-rc2-g4335ac7b815f #1 SMP PREEMPT Wed Nov 25 12:04:19 CET 2026 aarch64`
- Default boot entry: `/boot/loader/entries/pmos-s10-4335ac7b.conf` (configured as default in `/boot/loader/loader.conf`)
- Boot entry configuration:
  - `linux vmlinuz-7.2.0-rc2-g4335ac7b815f`
  - `initrd initramfs-7.2.0-rc2-g4335ac7b815f-beyond1lte`
  - `devicetree dtbs/exynos/7.2.0-rc2-g4335ac7b815f-beyond1lte.dtb`
- Booted DTB binary: `/boot/dtbs/exynos/7.2.0-rc2-g4335ac7b815f-beyond1lte.dtb`
  - SHA-256: `29ed2a094d86ab834aac1cd193a92b33c9a1b4cbeb97d915b2141a23d62bf61b`

### Source identification
1. The running DTB was compiled alongside kernel `7.2.0-rc2-g4335ac7b815f` from the PR #49 branch `issue-44-reserved-memory` (commit `4335ac7b815f`).
2. PR #49 was merged into `main` as commit `e725b9a77c68cb0054152bf8e863546ce7649d96`.
3. Subsequent commit `4a5dc8ddc1470bd1af8187e8ce3798e0fb5f6090` (PR #50) updated only documentation files in `Documentation/beyond2lte/` and did not modify any DTS sources.
4. Investigation of previous question regarding `ramoops@fd910000`:
   - Issue #53 noted that the live DTB on mb013 has `ramoops@fd910000`, which was not explicitly defined in `arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts`.
   - In PR #49, `ramoops@fd910000` was moved into `arch/arm64/boot/dts/exynos/exynos9820-common.dtsi` (lines 141–147) alongside the firmware `debug_snapshot` and `ect` reserved-memory blocks.
   - `exynos9820-beyond1lte.dts` includes `exynos9820-common.dtsi` at line 9. Consequently, `beyond1lte` inherits `ramoops@fd910000` and all reserved-memory blocks from `common.dtsi`.
   - Structural and property comparison of `/boot/dtbs/exynos/7.2.0-rc2-g4335ac7b815f-beyond1lte.dtb` with `/proc/device-tree` confirms identical node structure across `reserved-memory`, `opp-tables`, `chosen`, `battery`, `gpu`, `pcie_wifi`, `regulator-wlan`, and `usbdrd`.
5. Conclusion: The DTB running on mb013 originates directly from the repository's `beyond1lte` device tree sources at commit `4335ac7b815f` / `e725b9a77` / `4a5dc8ddc`.

## USB Gadget (dwc3 peripheral)

### Measured live baseline on mb013
- Controller node: `/soc@0/usb@10c00000` (`samsung,exynos850-dwusb3`), enabled (`status = "okay"`) via `exynos9820-common.dtsi:386-390`.
- Core node: `/soc@0/usb@10c00000/usb@0` (`snps,dwc3`).
- In the running DTB and live `/proc/device-tree`, neither `dr_mode` nor `maximum-speed` was set because `exynos9820.dtsi:1015-1021` leaves them unspecified and `beyond1lte.dts` lacked an override.
- Kernel dmesg evidence:
  `[    0.204540] dwc3 10c00000.usb: Configuration mismatch. dr_mode forced to gadget`
- Runtime state:
  - UDC registered: `10c00000.usb` under `/sys/class/udc/`.
  - Configfs gadget: `g1` active with `functions/ncm.usb0`, bound to `10c00000.usb`.
  - Network interface: `usb0` initialized and UP (`<NO-CARRIER,BROADCAST,MULTICAST,UP>`).

### DTS Override
- Reference: `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts:72-75`:
  ```dts
  &usbdrd_dwc3 {
      dr_mode = "peripheral";
      maximum-speed = "high-speed";
  };
  ```
- Override applied to `arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts`:
  ```dts
  &usbdrd_dwc3 {
      dr_mode = "peripheral";
      maximum-speed = "high-speed";
  };
  ```
- Effect: Explicitly specifies peripheral role and high-speed operation for the DWC3 core on `beyond1lte`, resolving the DWC3 driver configuration mismatch warning and matching the verified `beyond2lte` configuration.

## Ramoops / pstore reserved-memory verification (#54)

### Repository DTS status and inheritance
- Defined node: `arch/arm64/boot/dts/exynos/exynos9820-common.dtsi:141-147`:
  ```dts
  ramoops@fd910000 {
      compatible = "ramoops";
      reg = <0x0 0xfd910000 0x200000>;
      record-size = <0x40000>;
      console-size = <0x40000>;
      pmsg-size = <0x40000>;
  };
  ```
- Inclusion: `arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts:9` includes `exynos9820-common.dtsi`.
- Result: `beyond1lte` inherits `ramoops@fd910000` directly from the common include.
- Issue satisfaction: The requirement to add `ramoops@fd910000` with size 0x200000 at 0xfd910000 (record/console/pmsg sizes 0x40000 each) matching the `beyond2lte` reference is already fully satisfied in the repository tree. No duplicate node is added to `exynos9820-beyond1lte.dts` to prevent redundancy.

### Memory layout and overlap verification
Reserved memory regions surrounding `ramoops@fd910000` in `exynos9820-common.dtsi`:
- `modem_if@f0000000`: `0xf0000000`–`0xfb8fffff` (size: `0xb900000`, 185 MiB)
- `cp_ram_logging@fb900000`: `0xfb900000`–`0xfd8fffff` (size: `0x2000000`, 32 MiB)
- `debug_snapshot_header@fd900000`: `0xfd900000`–`0xfd90ffff` (size: `0x10000`, 64 KiB)
- `ramoops@fd910000`: `0xfd910000`–`0xfdb0ffff` (size: `0x200000`, 2048 KiB / 2 MiB)
- `debug_snapshot_platform@fdb10000`: `0xfdb10000`–`0xfdf0ffff` (size: `0x400000`, 4 MiB)

Verification result:
- `modem_if` (`0xf0000000` + `0xb900000` = `0xfb900000`) abuts `cp_ram_logging`.
- `cp_ram_logging` (`0xfb900000` + `0x2000000` = `0xfd900000`) abuts `debug_snapshot_header`.
- `debug_snapshot_header` (`0xfd900000` + `0x10000` = `0xfd910000`) abuts `ramoops`.
- `ramoops` (`0xfd910000` + `0x200000` = `0xfdb10000`) abuts `debug_snapshot_platform`.
- No overlap exists between `ramoops@fd910000` and `modem_if`, `cp_ram_logging`, or any other reserved memory region.

### Live device tree verification (mb013)
Node `/proc/device-tree/reserved-memory/ramoops@fd910000`:
- `compatible`: `"ramoops"`
- `reg`: `<0x0 0xfd910000 0x200000>`
- `record-size`: `<0x40000>` (256 KiB)
- `console-size`: `<0x40000>` (256 KiB)
- `pmsg-size`: `<0x40000>` (256 KiB)

### Live kernel dmesg evidence (mb013)
```
[    0.000000] OF: reserved mem: 0x00000000fd910000..0x00000000fdb0ffff (2048 KiB) map non-reusable ramoops@fd910000
[    0.075141] pstore: Using crash dump compression: deflate
[    0.075150] printk: legacy console [ramoops-1] enabled
[    0.075704] pstore: Registered ramoops as persistent store backend
[    0.075712] ramoops: using 0x200000@0xfd910000, ecc: 0
```

### Runtime pstore filesystem status
- Mount: `none on /sys/fs/pstore type pstore (rw,nosuid,nodev,noexec,relatime)`
- Status: Active and registered as persistent store backend.

### Crash and reboot test
- Result: not performed, device protection.
- Rationale: In accordance with device protection boundaries, intentional panics (`/proc/sysrq-trigger`) and device reboot on test unit mb013 are out of scope.

## Bluetooth controller & UART HCI bring-up (#52)

### Pin assignments
Assignments copied from `exynos9820-beyond2lte.dts` (same SoC, same combo chip family) and the upstream `brcm,bcm4329-bt` binding. They are NOT verified on beyond1lte hardware: debugfs pinctrl registers were not readable on the test unit (permission denied), and no stock G973F DTB was compared.

| Signal | SoC pin | DT property | Classification |
| --- | --- | --- | --- |
| BT_EN | gpm8-0 | `shutdown-gpios = <&gpm8 0 GPIO_ACTIVE_HIGH>` | Reference (beyond2lte) |
| BT_WAKE | gpg2-0 | `device-wakeup-gpios = <&gpg2 0 GPIO_ACTIVE_HIGH>` | Reference (beyond2lte) |
| BT_HOST_WAKE | gpa2-3 | `interrupts = <3 IRQ_TYPE_EDGE_RISING>` | Reference (beyond2lte) |
| UART1 RXD/TXD/CTS/RTS | gpq0-0..3 | `uart1_bus`, `uart-has-rtscts` | Reference (pinctrl dtsi) |

### Chip and firmware
- Measured (dmesg, mb013): Wi-Fi is `BCM4375/5` on PCIe (`brcmfmac4375b1-pcie`), firmware `18.38.8.5 (B1 Network/rsdb)`.
- The Bluetooth part of the combo is expected to be `BCM4362A2` (LMP subversion 0x1111); firmware file name from the driver's search path: `brcm/BCM4362A2.samsung,beyond1lte.hcd`. Not measured: no controller is up yet, so no `.hcd` is loaded.
- Firmware policy: no firmware blobs in the repo; the `.hcd` is loaded at runtime from the device's private firmware path.

### Device tree additions (`exynos9820-beyond1lte.dts`)
`&usi_uart_bt` and `&serial1` (`uart1_bus`, `uart-has-rtscts`) enabled; child `bluetooth` with `brcm,bcm4329-bt`, `shutdown-gpios`, `device-wakeup-gpios`, host-wakeup interrupt; pin groups `bt_en` (cmgp), `bt_wake` (peric0), `bt_hostwake` (alive).

### Kernel configuration
- `beyond2lte_defconfig`: `BT_RFCOMM=y`, `BT_HIDP=y` added.
- `defconfig`: `BT_RFCOMM` enabled as module.
- Verified present: `BT`, `BT_HCIUART`, `BT_HCIUART_BCM`, `SERIAL_DEV_BUS`.

### Live baseline on mb013 (kernel 7.2.0-rc2-g4335ac7b815f)
- `/proc/device-tree/soc@0/usi@108400c0/status` = `disabled`; no `bluetooth` child; only `/dev/ttySAC0` (console) exists.
- `bluetoothd` (BlueZ) running; `bluetoothctl show` -> no controller.
- A rebuilt DTB from this DTS is required before any on-device BT verification (#56). Post-boot verification steps belong to #52/#56: `hci0` appears, `bluetoothctl scan on`, stable BD address, pairing.
