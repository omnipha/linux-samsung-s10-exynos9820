# Exynos 9820 USB Host Mass Storage and Boot-Time PD Role on `beyond2lte` (Issue #208)

DWC3 reference clock and quirks, UTMI PHY host/device role configuration, and
initial `max77705-typec` PD data-role synchronization for
[#208](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/208) on
Samsung Galaxy S10+ (`SM-G975F`, `beyond2lte`, unit `mb007`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Implementation Summary (`in-tree`)

- **`arch/arm64/boot/dts/exynos/exynos9820.dtsi`**:
  - Wires the `"ref"` clock (`CLK_GOUT_FSYS0A_USB31DRD_I_USB31DRD_REF_CLK_40`,
    66.67 MHz) on `usbdrd_dwc3` (`usb@10c00000/usb@0`) so DWC3 programs
    `GUCTL.REFCLKPER` for the actual 66.67 MHz reference clock instead of the
    default 24 MHz period.
  - Adds DWC3 host stability properties on `usbdrd_dwc3`:
    `snps,quirk-frame-length-adjustment = <0x20>`, `snps,has-lpm-erratum`,
    `snps,dis-u2-freeclk-exists-quirk`, and `snps,dis_u2_susphy_quirk` (aligned
    with Exynos 9820 vendor reference and mainline `gs101.dtsi`).
- **`drivers/phy/samsung/phy-exynos5-usbdrd.c`**:
  - Adds `exynos850_usbdrd_utmi_set_role()` and `.set_mode = exynos850_usbdrd_phy_set_mode`
    on `exynos850_usbdrd_phy_ops` (and tracks `phy_drd->mode` in
    `struct exynos5_usbdrd_phy`).
  - When `!phy_drd->sw`, `PHY_MODE_USB_HOST` enables `UTMI_DP_PULLDOWN |
    UTMI_DM_PULLDOWN` and clears `UTMI_FORCE_BVALID | UTMI_FORCE_VBUSVALID` and
    `HSP_VBUSVLDEXT | HSP_VBUSVLDEXTSEL`; non-host modes restore the device-mode
    force bits and clear pulldowns. `exynos850_usbdrd_utmi_init()` applies the
    saved `phy_drd->mode` through the same helper.
- **`drivers/usb/typec/max77705-typec.c`**:
  - Includes `MAX77705_PD_DATAROLE | MAX77705_PD_PSRDY` in the initial `!any`
    sync path in `max77705_usbc_work()` (matching the `resync` path) so a USB
    host adapter connected before kernel probe sets the `usb_role_switch` and
    `typec` data role automatically at boot.

---

## 2. Verification on `mb007` (`7.2.0-rc2-g52ec00ff10a1`) (`measured`)

Verified after cold-booting `7.2.0-rc2-g52ec00ff10a1` (branch
`issue-208-usb-host`, commit `52ec00ff1`) with a USB mass-storage SSD
(`152d:0562`, `MZ7WD120HCFV-000`) attached across boot:

1. **Boot-time USB role & DWC3 registers (no manual role switch)**:
   - `/sys/class/usb_role/10c00000.usb-role-switch/role`: `host`
   - `/sys/class/typec/port0/data_role`: `[host] device`
   - `/sys/class/typec/port0/power_role`: `source [sink]`
   - `dmesg`: `max77705-usbc 1-0025: CCIC hw 0x1a fw 1A.00`, xHCI probed on
     `10c00000`, `usb 1-1: new high-speed USB device number 2 using xhci-hcd`,
     `sd 1:0:0:0: [sdf] Attached SCSI disk` (`234441648` 512-byte sectors,
     `111.79 GiB`), zero `Babble Detected`, zero `PEC` reset loops, zero I/O errors.
   - `/sys/kernel/debug/usb/10c00000.usb/regdump`:
     `GUCTL = 0x03816802`, `GFLADJ = 0x83a2e020`, `GUSB2PHYCFG(0) = 0x00102500`.
2. **Bulk-IN direct reads on `/dev/sdf`**:
   - `sudo fdisk -l /dev/sdf`: `Disklabel type: dos`, `Disk identifier: 0x2c567725`
     (no partitions present on disk).
   - `sudo dd if=/dev/sdf of=/dev/null bs=1M count=100 iflag=direct`:
     `100+0 records in/out`, `104857600 bytes (100.0MB) copied, 5.762470 seconds, 17.4MB/s`.
   - `sudo dd if=/dev/sdf of=/dev/null bs=4K count=1000 iflag=direct`:
     `1000+0 records in/out`, `4096000 bytes (3.9MB) copied, 1.128639 seconds, 3.5MB/s`.
   - Zero USB/SCSI errors in `dmesg`.
3. **`s2idle` suspend/resume & subsystem checks**:
   - All 8 CPUs booted with C2 enabled (`state1/disable=0`, `usage` 4949..16906).
   - `sudo rtcwake -m mem -s 4`: `/sys/power/suspend_stats/success` `0 -> 1`,
     `fail: 0`. Post-resume `role` remained `host` (`[host] device`), and
     `sudo dd if=/dev/sdf of=/dev/null bs=1M count=20 iflag=direct` passed
     (`20971520 bytes (20.0MB) copied, 1.249381 seconds, 16.0MB/s`) with zero errors.
   - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `211 frames`, `3.01s`, `70.1 fps`.
   - WLAN (`wlan0`): `UP`, gateway ping `3/3` received, `0% packet loss`, `2.878/3.314/4.092 ms`.
   - `/dev/video0..2` and `/dev/watchdog0..1` present.

## 3. Not Measured on This Run

- USB 3.x SuperSpeed enumeration (attached `152d:0562` negotiated high-speed
  `480` Mbps on bus 1) and filesystem mount (`/dev/sdf` had an empty DOS partition
  table).
- Hot-unplug / switch back to USB device mode (remained connected in host mode
  throughout this remote run).
