<!-- SPDX-License-Identifier: GPL-2.0-only -->

# Samsung Galaxy S10 S3FWRN5 NFC Integration

Driver adaptations, device tree bindings, clock-out helper, and userspace trigger service for the Samsung S3FWRN5 NFC controller on Exynos 9820 (Galaxy S10 series).

Adapted from [butztill/s10-linux](https://github.com/butztill/s10-linux/tree/d8135b2465b3a9f1c0e7f1f6be71451ad185b303) at commit `d8135b2465b3a9f1c0e7f1f6be71451ad185b303` (SM-G973F, `beyond1lte`). Retains SPDX identifiers and upstream attribution.

## Evidence Classes

- **Stock (this unit SM-G975F beyond2lte)**:
  - Board revision 26 (`ro.boot.revision = 26`), matching stock DTBO overlay 09 (`ro.boot.dtbo_idx = 9`).
  - Stock DTBO describes `sec-nfc@27` on `hsi2c20` (`hsi2c@108e0000`) at 400 kHz.
  - Pin routing: enable GPIO `gpp6-2`, firmware-mode GPIO `gpp6-3`, clock request `gpa2-6` (`oscclk_nfc`), IRQ `gpa1-2` (parent `gpa1` cell index 2).
  - Supply: `VDD_NFC_1P8` (S2MPS19 PMIC LDO22, `ldo22m`).
  - Stock recovery `last_kmsg` logs confirm `sec_nfc` probe success with IRQ GPIO 10, enable 188, firmware 189, clock-request 22 (stock numbering).
  - Live boot debugfs pinctrl read: `gpp6-2`, `gpp6-3`, `gpa2-6`, and `gpa1-2` read as function 0, data 0, PUD 1.
- **Reference (other model SM-G973F beyond1lte, butztill/s10-linux d8135b24)**:
  - Driver adaptation in `drivers/nfc/s3fwrn5/` and `net/nfc/nci/` for Samsung S3FWRN5 NCI operation.
  - PMU CLKOUT1 clock enable helper (`s10-nfc-clkout.c`).
  - Basic NCI operation and physical tag detection verified on `beyond1lte`.
- **Measured (this unit SM-G975F beyond2lte on kernel 7.2.0-rc2-g44bf8060a201)**:
  - `/sys/class/nfc/nfc0` present at boot; `s3fwrn5_i2c` bound to `/soc@0/usi@108e00c0/i2c@108e0000/nfc@27`.
  - IRQ 126 (`gpa1-2`) registered with edge rising trigger.
  - PMU `0xa0c` clock polarity verified: bit 0 is `CLKOUT_DISABLE` (`CLK_GATE_SET_TO_DISABLE` CCF semantics). Reset value is `0x1` (disabled). Writing `0x0` un-gates the 26 MHz `oscclk` output (`0x1 -> 0x0`). Polarity is not inverted.
  - Hardware I2C transaction verified: I2C writes to address `0x27` succeed when enable pin `gpp6-2` is LOW (0).
  - Netlink interface: Generic Netlink family `"nfc"` (ID 22) responds with device name `nfc0` and supported protocol mask `0xde`. Multicast group `"events"` is ID 6.

## Architecture & Components

1. **Device Tree & Clock Bindings**:
   - `include/dt-bindings/clock/exynos9820.h` & `drivers/clk/samsung/clk-exynos9820.c`: Added `USI08_USI` / `hsi2c20` clocks (`CLK_MOUT_PERIC1_USI08_USI_USER`, `CLK_DOUT_PERIC1_USI08_USI`, `CLK_GOUT_PERIC1_USI08_USI_IPCLK`, `CLK_GOUT_PERIC1_USI08_USI_PCLK`).
   - `arch/arm64/boot/dts/exynos/exynos9820.dtsi`: Added USI controller `usi_nfc: usi@108e00c0` and I2C adapter `hsi2c20: i2c@108e0000`.
   - `arch/arm64/boot/dts/exynos/exynos9820-common.dtsi`: Added PMIC regulator `ldo22m` (`VDD_NFC_1P8`).
   - `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts`: Enabled `usi_nfc` and `hsi2c20` with child node `sec_nfc: nfc@27` using both `"sec-nfc"` and `"samsung,s3fwrn5-i2c"` compatible strings.
2. **Kernel Driver Porting**:
   - `drivers/nfc/s3fwrn5/i2c.c`: Added compatible string `"sec-nfc"` to `of_s3fwrn5_i2c_match`.
   - `drivers/nfc/s3fwrn5/core.c`: Configured `sec_s3fwrn5_rfreg.bin` loading fallback if full firmware file is absent.
   - `drivers/nfc/s3fwrn5/firmware.c` & `nci.c`: Use `request_firmware_direct` to prevent early-boot timeouts, and expose module parameters for clock configuration.
   - `net/nfc/nci/ntf.c` & `rsp.c`: Diagnostic logging of proprietary NCI notifications and responses.
3. **Clock-Out Helper (`tools/s10-nfc/s10-nfc-clkout.c`)**:
   - Out-of-tree kernel module to configure PMU register `0xa0c` (CLKOUT1 pad "OSC_NFC") feeding the NFC chip XI clock.
   - Bit 0: `CLKOUT_DISABLE` (0 = un-gated / ON, 1 = gated / OFF).
   - Bits [13:8]: MUX selector (0 = `oscclk` 26 MHz TCXO).
   - Module includes `module_exit()` for clean unload and restoration of gate state.
4. **Userspace Trigger & Event Daemon (`tools/s10-nfc/s10-nfc-trigger.py`)**:
   - Standalone Python 3 script using standard library netlink sockets (`NETLINK_GENERIC`, family 22).
   - Automatically checks and loads `s10-nfc-clkout` if needed.
   - Waits for `/sys/class/nfc/nfc0`.
   - Issues `NFC_CMD_DEV_UP` (command 2) to power on the controller and trigger NCI reset & initialization.
   - Issues `NFC_CMD_START_POLL` (command 6, protocols `0xde`) to poll for tags.
   - Joins multicast group `"events"` (ID 6) and logs tag detections (`NFC_EVENT_TARGETS_FOUND`) to stdout/journal.
5. **Systemd Service (`tools/s10-nfc/mb007-nfc.service`)**:
   - Systemd unit invoking `s10-nfc-trigger.py`.
   - Kept out of the default boot path (`WantedBy` omitted from install target); manually enabled or started by the coordinator:
     ```bash
     systemctl start mb007-nfc.service
     journalctl -u mb007-nfc -f
     ```

## Boundaries & Constraints

- Proprietary RF configuration binaries (`sec_s3fwrn5_rfreg.bin`) and firmware payloads remain on the device only and are never committed.
- No tag UIDs, keys, or personal credentials are committed.
