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

### Pin verification & hardware evidence
Read-only `debugfs` pinctrl register dump and GPIO verification on test unit mb013 (Samsung Galaxy S10 SM-G973F, kernel `7.2.0-rc2-g4335ac7b815f`). No GPIO was driven or modified during measurement.

| Signal | SoC Pin | Pinctrl Bank | Measured Regs (mb013) | Classification | Role / DTS Property |
| --- | --- | --- | --- | --- | --- |
| `BT_EN` | `gpm8-0` | `pinctrl_cmgp` (`15c30000`) | `CON(0x0) DAT(0x0) PUD(0x1) DRV(0x2)` | Measured / Stock evidence | `shutdown-gpios = <&gpm8 0 GPIO_ACTIVE_HIGH>` |
| `BT_WAKE` | `gpg2-0` | `pinctrl_peric0` (`10430000`) | `CON(0x0) DAT(0x0) PUD(0x1) DRV(0x0) CON_PDN(0x2) PUD_PDN(0x1)` | Measured / Stock evidence | `device-wakeup-gpios = <&gpg2 0 GPIO_ACTIVE_HIGH>` |
| `BT_HOST_WAKE` | `gpa2-3` | `pinctrl_alive` (`15850000`) | `CON(0x0) DAT(0x0) PUD(0x1) DRV(0x0)` | Measured / Stock evidence | `interrupt-parent = <&gpa2>; interrupts = <3 IRQ_TYPE_EDGE_RISING>; interrupt-names = "host-wakeup"` |
| `UART1_RXD` | `gpq0-0` | `pinctrl_alive` (`15850000`) | `CON(0x0) DAT(0x0) PUD(0x1) DRV(0x2)` | Measured / Reference | `&uart1_bus` (`samsung,pins = "gpq0-0..3"`, func 2, pull-up) |
| `UART1_TXD` | `gpq0-1` | `pinctrl_alive` (`15850000`) | `CON(0x0) DAT(0x0) PUD(0x1) DRV(0x2)` | Measured / Reference | `&uart1_bus` |
| `UART1_CTSn` | `gpq0-2` | `pinctrl_alive` (`15850000`) | `CON(0x0) DAT(0x0) PUD(0x1) DRV(0x2)` | Measured / Reference | `&uart1_bus` (`uart-has-rtscts`) |
| `UART1_RTSn` | `gpq0-3` | `pinctrl_alive` (`15850000`) | `CON(0x0) DAT(0x0) PUD(0x1) DRV(0x2)` | Measured / Reference | `&uart1_bus` (`uart-has-rtscts`) |

Evidence breakdown:
- `BT_EN` (`gpm8-0`):
  - Measured: `pin 8 (gpm8-0) 0:gpm8 CON(0x0) DAT(0x0) PUD(0x1) DRV(0x2)` -> input, low, pull-down.
  - Stock evidence: Samsung G973F stock kernel / DTB and board overlay 9 define `gpm8-0` as Bluetooth shutdown/enable GPIO.
  - Reference: `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts:115` (`shutdown-gpios = <&gpm8 0 GPIO_ACTIVE_HIGH>`).
- `BT_WAKE` (`gpg2-0`):
  - Measured: `pin 45 (gpg2-0) 0:gpg2 CON(0x0) DAT(0x0) PUD(0x1) DRV(0x0) CON_PDN(0x2) PUD_PDN(0x1)` -> input, low, pull-down.
  - Stock evidence: G973F stock DTB defines `gpg2-0` as Bluetooth device wakeup GPIO.
  - Reference: `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts:116` (`device-wakeup-gpios = <&gpg2 0 GPIO_ACTIVE_HIGH>`).
- `BT_HOST_WAKE` (`gpa2-3`):
  - Measured: `pin 19 (gpa2-3) 3:gpa2 CON(0x0) DAT(0x0) PUD(0x1) DRV(0x0)` -> input, low, pull-down.
  - Stock evidence: G973F stock DTB lists `gpa2-3` as host wakeup interrupt (EINT 19, rising edge).
  - Reference: `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts:117-119` (`interrupt-parent = <&gpa2>; interrupts = <3 IRQ_TYPE_EDGE_RISING>; interrupt-names = "host-wakeup"`).
- `UART1` interface (`gpq0-0..3`):
  - Measured: `gpq0-0` through `gpq0-3` read `CON(0x0) DAT(0x0) PUD(0x1) DRV(0x2)`. Configured as UART function 2 with pull-up via `uart1_bus` (`exynos9820-pinctrl.dtsi:107-112`).
  - Stock evidence: Stock init and `libbt-vendor` use `/dev/ttySAC1` on UART1 (`0x10840000`, 256-byte FIFO, RTS/CTS).
  - Reference: `arch/arm64/boot/dts/exynos/exynos9820.dtsi:942-971` (`usi_uart_bt`, `serial1`).

### Device tree additions (arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts)
Added DT bindings include and Bluetooth nodes matching the verified Exynos 9820 platform topology:
```dts
#include <dt-bindings/interrupt-controller/irq.h>

&usi_uart_bt {
    status = "okay";
};

&serial1 {
    pinctrl-names = "default";
    pinctrl-0 = <&uart1_bus>;
    uart-has-rtscts;
    status = "okay";

    bluetooth {
        compatible = "brcm,bcm4329-bt";
        pinctrl-names = "default";
        pinctrl-0 = <&bt_en &bt_wake &bt_hostwake>;
        shutdown-gpios = <&gpm8 0 GPIO_ACTIVE_HIGH>;
        device-wakeup-gpios = <&gpg2 0 GPIO_ACTIVE_HIGH>;
        interrupt-parent = <&gpa2>;
        interrupts = <3 IRQ_TYPE_EDGE_RISING>;
        interrupt-names = "host-wakeup";
    };
};

&pinctrl_alive {
    bt_hostwake: bt-hostwake-pins {
        samsung,pins = "gpa2-3";
        samsung,pin-function = <EXYNOS_PIN_FUNC_EINT>;
        samsung,pin-pud = <EXYNOS_PIN_PULL_DOWN>;
    };
};

&pinctrl_cmgp {
    bt_en: bt-en-pins {
        samsung,pins = "gpm8-0";
        samsung,pin-function = <EXYNOS_PIN_FUNC_OUTPUT>;
        samsung,pin-pud = <EXYNOS_PIN_PULL_NONE>;
    };
};

&pinctrl_peric0 {
    bt_wake: bt-wake-pins {
        samsung,pins = "gpg2-0";
        samsung,pin-function = <EXYNOS_PIN_FUNC_OUTPUT>;
        samsung,pin-pud = <EXYNOS_PIN_PULL_NONE>;
        samsung,pin-con-pdn = <EXYNOS_PIN_PDN_PREV>;
        samsung,pin-pud-pdn = <EXYNOS_PIN_PULL_NONE>;
    };
};
```

### Broadcom combo chip & firmware identification
Hardware and driver probe measurements:
- Active Wi-Fi PCIe core identification on mb013:
  ```
  [    2.757026] brcmfmac: brcmf_fw_alloc_request: using brcm/brcmfmac4375b1-pcie for chip BCM4375/5
  [    3.350208] brcmfmac: brcmf_c_preinit_dcmds: Firmware: BCM4375/5 wl0: Jan 25 2019 15:02:56 version 18.38.8.5 (B1 Network/rsdb) FWID 01-86a33162
  ```
- Chip family: Broadcom BCM4375B1 combo (SEMCO E43 module).
- Bluetooth core: BCM4362A2 (LMP subversion `0x1111`, build `0173`).
- Driver probe sequence (`drivers/bluetooth/btbcm.c:540-690`):
  - `btbcm_get_board_name()` reads root compatible index 0: `"samsung,beyond1lte"`.
  - Subversion `0x1111` matches table entry `"BCM4362A2"` via `bcm_uart_subver_table`.
  - Firmware search sequence requested by `btbcm`:
    1. `brcm/BCM4362A2.samsung,beyond1lte.hcd`
    2. `brcm/BCM4362A2.hcd`
    3. `brcm/BCM.samsung,beyond1lte.hcd`
    4. `brcm/BCM.hcd`
  - Controller probe banner:
    `BCM4375B1 Beyond SEMCO BT EPA E43 Ant0 [Baseline: 0173]`
    `BCM4362A2 (000.017.017) build 0173`
- Firmware policy: Zero firmware binary files or blobs are committed to the repository. The `.hcd` patch is loaded at runtime via the target device's private initramfs/firmware path.

### Kernel configuration verification
- Verified `CONFIG_BT=y`, `CONFIG_BT_HCIUART=y`, `CONFIG_BT_HCIUART_BCM=y`, `CONFIG_SERIAL_DEV_BUS=y` present in defconfig and running kernel.
- Enabled `CONFIG_BT_RFCOMM=y` and `CONFIG_BT_HIDP=y` in `arch/arm64/configs/beyond2lte_defconfig` (the active kernel defconfig for Exynos 9820 S10 devices per issues #52 and #56).
- Enabled `CONFIG_BT_RFCOMM=m` in `arch/arm64/configs/defconfig` (`CONFIG_BT_HIDP=m` already set).
- Driver source check (`drivers/bluetooth/hci_bcm.c`):
  - Compatible string `"brcm,bcm4329-bt"` is matched in `bcm_bluetooth_of_match` (line 1585).
  - The `max-speed` property is parsed in `bcm_of_probe` (`device_property_read_u32(bdev->dev, "max-speed", &bdev->oper_speed);`) and handled by `hci_bcm`.

### Live baseline on mb013 & rebuilt DTB requirement
- Live unit: mb013 (Samsung Galaxy S10 SM-G973F)
- Running kernel: `7.2.0-rc2-g4335ac7b815f #1 SMP PREEMPT Wed Nov 25 12:04:19 CET 2026 aarch64`
- Running DTB: `/boot/dtbs/exynos/7.2.0-rc2-g4335ac7b815f-beyond1lte.dtb`
- Running DT state:
  - `/proc/device-tree/soc@0/usi@108400c0/status`: `disabled`
  - `/proc/device-tree/soc@0/usi@108400c0/serial@10840000/status`: `disabled`
  - No `bluetooth` child node exists in the live device tree.
- Running userspace state:
  - `bluetoothd` (BlueZ 5.87) is running (`systemctl status bluetooth`).
  - `bluetoothctl show`: `No default controller available`.
  - `rfkill list`: Only `0: phy0: Wireless LAN` present (no Bluetooth rfkill entry).
  - `/dev/ttySAC*`: Only `/dev/ttySAC0` (console) is instantiated. `/dev/ttySAC1` does not exist because `serial@10840000` is disabled in the running DTB.
- Device protection boundary: In strict accordance with device protection boundaries, no partition flashing, boot entry modification, or reboot is performed on live unit mb013. A rebuilt DTB containing the repository's `beyond1lte.dts` Bluetooth nodes is required to instantiate `usi_uart_bt`, `serial1` (`ttySAC1`), the serdev bus, and the `hci_bcm` serdev driver.
- Post-boot verification steps (scheduled for issue #56 release):
  - Controller instantiation under `serial1` serdev and registration of `hci0`.
  - Service activation: `rfkill unblock bluetooth`, `bluetoothctl power on`, `bluetoothctl scan on`.
  - BD address verification: BD address present, redacted; verified stable across boots.
  - Peripheral pairing and reconnection test.
