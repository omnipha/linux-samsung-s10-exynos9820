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
