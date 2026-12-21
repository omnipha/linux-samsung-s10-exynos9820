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

## Audio subsystem bring-up (CS47L93, CS35L40 amps, ABOX cards) (#55)

### Evidence categorization & hardware verification

Evidence items are categorized as follows:
- `measured`: Live measurements on test unit mb013 running kernel `7.2.0-rc2-g4335ac7b815f`.
- `stock evidence`: Values verified from the device `dtbo` partition (read-only copy, BEYOND1LTE EUR OPEN rev 17, 19, 26 compared).
- `reference`: Values ported from `arch/arm64/boot/dts/exynos/exynos9820-beyond2lte.dts` or shared SoC DTSI definitions.

### Codec & amplifier pin assignments and properties

| Signal / Device | SoC Pin / Interface | DT Property | Classification | Notes |
| --- | --- | --- | --- | --- |
| Codec SPI interface | SPI2 (`spi@10470000`, `usi2`) | `status = "okay"`, `samsung,mode = <USI_MODE_SPI>` | Reference (beyond2lte) | Common Exynos 9820 USI2 controller |
| Codec CS | gpp0-7 | `cs-gpios = <&gpp0 7 GPIO_ACTIVE_LOW>` | Reference (pinctrl dtsi) | `spi2_cs` pin group |
| Codec Reset | gpg1-0 | `reset-gpios = <&gpg1 0 GPIO_ACTIVE_LOW>` | Stock evidence (pin) + reference (flag) | Pin `gpg1-0` verified on BEYOND1LTE stock DTBO (`codec-reset`). Stock flag is ACTIVE_HIGH; the DTS uses ACTIVE_LOW as on beyond2lte. `madera-core.c` drives reset with raw values (`gpiod_set_raw_value_cansleep`), so the DT flag only affects the probe-time initial level, not the reset sequence |
| Codec IRQ | gpa2-2 | `interrupts-extended = <&gpa2 2 IRQ_TYPE_LEVEL_LOW>` | Stock evidence | Verified on BEYOND1LTE stock DTBO (`gpa2-2`, `codec-irq`) |
| Codec SPI max clock | 25 MHz | `spi-max-frequency = <25000000>` | Stock evidence | 25 MHz (`0x17d7840`) in stock DTBO |
| Codec supplies | LDO17M / LDO18M | `AVDD`, `DBVDD1`, `CPVDD1`, `CPVDD2`, `DCVDD` supplies | Reference (beyond2lte) | S2MPS19 PMIC regulators from `exynos9820-common.dtsi` |
| Codec DMIC & mode config | Internal routing | `cirrus,dmic-ref`, `cirrus,inmode`, `cirrus,out-mono` | Stock evidence + reference | Stock DTBO uses 4-cell dmic-ref `<0 0 1 1>`, 8-cell inmode `<0 0 0 0 0 0 1 1>`, 6-cell out-mono `<0 0 0 1 0 0>`. The DTS zero-pads inmode to 24 cells and dmic-ref to 6 cells (binding `cirrus,madera.yaml`: unspecified entries default to 0, functionally identical; same form as the tested beyond2lte DTS) |
| Amplifier I2C bus | HSI2C38 (`i2c@109a0000`, `usi17`) | `clock-frequency = <400000>` | Stock evidence | Stock DTBO fragment attaches to `hsi2c_38` at 400 kHz |
| Amplifier interrupt | gpm24-0 | `interrupts-extended = <&gpm24 0 IRQ_TYPE_LEVEL_LOW>` | Stock evidence | Stock DTBO `amp-int` pin on `gpm24-0` |
| Speaker amp (Bottom) | I2C `0x40` | `compatible = "cirrus,cs35l40"`, `reg = <0x40>` | Stock evidence | Stock DTBO specifies `cirrus,cs35l40` at `0x40` (DSP part `cs35l40-bot`, right-channel amp) |
| Speaker amp reset | gph1-1 | `reset-gpios = <&gph1 1 GPIO_ACTIVE_HIGH>` | Stock evidence | Stock DTBO `spk-amp-rst-n` on `gph1-1` |
| Receiver amp | I2C `0x41` | `compatible = "cirrus,cs35l40"`, `reg = <0x41>` | Stock evidence | Stock DTBO specifies `cirrus,cs35l40` at `0x41` (DSP part `cs35l40-rcv`) |
| Receiver amp reset | gph1-2 | `reset-gpios = <&gph1 2 GPIO_ACTIVE_HIGH>` | Stock evidence | Stock DTBO `rcv-amp-rst-n` on `gph1-2` |
| Boost peak current | 4100 mA | `cirrus,boost-peak-milliamp = <4100>` | Stock evidence | Stock DTBO value `0x1004` (4100 mA) on both amplifiers |
| Boost inductor / cap | 1000 nH / 10 uF | `cirrus,boost-ind-nanohenry = <1000>`, `cirrus,boost-cap-microfarad = <10>` | Reference (beyond2lte) | Standard internal boost circuitry values |
| Amplifier ASP / GPIO2 | Hi-Z / open-drain INTB | `cirrus,asp-sdout-hiz = <3>`, `cirrus,gpio2-src-select = <2>`, `cirrus,gpio2-output-enable` | Reference (beyond2lte) | Deviation from stock: the vendor DTBO uses a `cirrus,gpio-config2` child (src-select 4, push-pull); mainline uses the flat open-drain form. Both amps share one level-low IRQ on `gpm24-0`, which suits open-drain + shared handling. Stock `cirrus,right-channel-amp` on the 0x40 amp is not expressible in the mainline binding; channel order relies on ABOX `samsung,amplifiers` + `set_channel_map`, untested until boot |
| Audio CMU & ABOX | 0x18c00000 / 0x18c50000 | `audio-probe@18c00000`, `abox-speaker-card`, `abox-mic-card` | Reference (beyond2lte) | S10 ABOX test card drivers (`snd-soc-s10-abox`, `snd-soc-s10-mic`) |
| I2C Aliases | `i2c0`, `i2c1`, `i2c2` | `i2c0 = &hsi2c10`, `i2c1 = &hsi2c45`, `i2c2 = &hsi2c38` | Reference (beyond2lte) | Enforces deterministic numbering: `hsi2c10` -> i2c-0, `hsi2c45` -> i2c-1, `hsi2c38` -> i2c-2 |

### Device tree additions (`exynos9820-beyond1lte.dts`)

- Added `#include <dt-bindings/clock/exynos9820.h>` to provide `CLK_DOUT_CMU_AUD_CPU` for `audio_probe`.
- Added `aliases` node mapping `i2c0 = &hsi2c10`, `i2c1 = &hsi2c45`, and `i2c2 = &hsi2c38`.
- Added `amp_int: amp-int-pins` under `&pinctrl_cmgp` (`gpm24-0`, function EINT, pull none).
- Enabled `&usi2` (`USI_MODE_SPI`) and `&spi2` with child `cs47l93: codec@0` (`cirrus,cs47l93`).
- Enabled `&usi17` (`USI_MODE_I2C`) and `&hsi2c38` (400 kHz) with child nodes `speaker_amp: amplifier@40` and `receiver_amp: amplifier@41`, using stock compatible `"cirrus,cs35l40"` supported by mainline `cs35l41-i2c.c` (`of_device_id` line 65).
- Enabled `&pinctrl_aud` with `power-domains = <&pd_aud>`.
- Added `&soc` with `audio_probe: audio-probe@18c00000`, `abox_speaker_card: abox-speaker-card`, and `abox_mic_card: abox-mic-card`.

### Kernel configuration baseline

- Measured (`/proc/config.gz` on mb013):
  - `CONFIG_PINCTRL_MADERA=y`
  - `CONFIG_PINCTRL_CS47L92=y`
  - `CONFIG_GPIO_MADERA=y`
  - `CONFIG_MFD_MADERA=y`
  - `CONFIG_MFD_MADERA_SPI=y`
  - `CONFIG_MFD_CS47L92=y`
  - `CONFIG_SND_SOC_S10_ABOX_SESSION=y`
  - `CONFIG_SND_SOC_S10_ABOX=y`
  - `CONFIG_SND_SOC_S10_MIC=y`
  - `CONFIG_SND_SOC_CS35L41_LIB=y`
  - `CONFIG_SND_SOC_CS35L41=y`
  - `CONFIG_SND_SOC_CS35L41_I2C=y`
  - `CONFIG_SND_SOC_CS47L92=y`
  - `CONFIG_SND_SOC_MADERA=y`
  - `CONFIG_MADERA_IRQ=y`
- Reference (`arch/arm64/configs/beyond2lte_defconfig`):
  - All requisite ABOX, Madera, CS47L92, and CS35L41 options are active.

### Live baseline on mb013 (kernel 7.2.0-rc2-g4335ac7b815f)

- Measured:
  - `/proc/asound/cards` = `--- no soundcards ---`.
  - `/proc/device-tree/soc@0/usi@104700c0/status` = `disabled`; no `cs47l93` node present.
  - `/proc/device-tree/soc@0/usi@109a00c0/status` = `disabled`; no `amplifier@40` or `amplifier@41` nodes present.
  - `/proc/device-tree/aliases/` contains no `i2c0`, `i2c1`, or `i2c2` aliases.
  - `/sys/class/i2c-adapter/` does not exist (no I2C adapters currently instantiated).
- Evaluation:
  - No sound card exists until a DTB built from these DTS changes is booted. Issue #56 covers build and release.
  - In accordance with device protection boundaries, test unit mb013 was not flashed, rebooted, or modified.

## Bluetooth patch firmware boot loading (#96)

### Root cause and mechanism
- Measured on `mb013` (kernel `7.2.0-rc2-gcf43bd497a47`): `CONFIG_BT_HCIUART_BCM=y` probes `serial0-0` at ~0.28 s while still in the initramfs, which does not ship device-private `.hcd` firmware; `btbcm` falls back to ROM `build 0000` (`hci_revision=0`).
- Selected mechanism: post-rootfs `systemd` oneshot service (`Documentation/beyond1lte/beyond1lte-bt-firmware.service` + `Documentation/beyond1lte/beyond1lte-bt-firmware`), matching `mb013`'s `systemd 262` init system without modifying `/boot` or committing firmware blobs. See `Documentation/beyond1lte/bluetooth-firmware.md` for full setup and rationale.
- Ordering: `After=local-fs.target sys-kernel-debug.mount`, `Before=bluetooth.service bluetooth.target`, `WantedBy=bluetooth.target multi-user.target`.

### Verification on `mb013` (2026-11-30)
- Mock-sysfs unit tests (`Documentation/beyond1lte/test-beyond1lte-bt-firmware`): 20 passed, 0 failed.
- Installed to `/usr/local/sbin/beyond1lte-bt-firmware` and `/etc/systemd/system/beyond1lte-bt-firmware.service` (no `/boot` changes); `systemd-analyze verify` exited 0; service enabled and active.
- Idempotent start when already patched (`hci_revision=173`): exited 0 in 23 ms without rebinding.
- Live forced reload (`beyond1lte-bt-firmware --force`): completed in 20 s; fresh `dmesg` recorded `BCM4362A2 'brcm/BCM4362A2.samsung,beyond1lte.hcd' Patch`, `BCM4375B1 Beyond E43 Ant0 [Baseline: 0173]`, and `BCM4362A2 (000.017.017) build 0173`; `hci_revision=173`.
- Post-reload `bluetoothctl`: controller `Powered: yes`, `bluetoothctl --timeout 8 scan on` reported `Discovery started`, 9 RSSI events, 13 devices listed (addresses omitted).
- Post-reboot verification on 2026-11-30: initially deferred under the standing no-reboot device-protection boundary on `mb013`; completed after operator reboot below.

### Post-reboot verification on `mb013` (2026-12-01, kernel `7.2.0-rc2-g9d36288c3cee`)
- Unattended boot execution without manual steps:
  - Early boot (`0.29 s`–`1.70 s`) ran unpatched ROM `build 0000` (`firmware Patch file not found`) in initramfs as expected.
  - `beyond1lte-bt-firmware.service` started at `22:59:13 CET` (`8.61 s`), rebound `serial0-0` on `hci_uart_bcm`, loaded `brcm/BCM4362A2.samsung,beyond1lte.hcd` (`Patch`), and exited `0` (`ActiveState=active`, `SubState=exited`, `Result=success`) at `22:59:33 CET` (`27.59 s`), logging `BCM4375B1 Beyond E43 Ant0 [Baseline: 0173]` and `BCM4362A2 (000.017.017) build 0173`.
  - Ordering confirmed: `sshd.service` became active at `22:59:15 CET` in parallel (not delayed); `bluetooth.service` started at `22:59:33 CET` after patching completed and reached `active (running)` at `22:59:34 CET`.
- Live state: `sudo /usr/local/sbin/beyond1lte-bt-firmware --status` reported `serdev=serial0-0`, `hci=hci0`, `firmware=/lib/firmware/brcm/BCM4362A2.samsung,beyond1lte.hcd`, `hci_revision=173`, `patched=yes`; `/sys/kernel/debug/bluetooth/hci0/hci_revision` = `173`; `/run/beyond1lte-bt-firmware.done` present.
- `bluetoothctl`: controller `Powered: yes`, `PowerState: on`, `Roles: central, peripheral`; `bluetoothctl --timeout 8 scan on` reported `Discovery started` (17 RSSI events, 40 unique devices on first scan; 52 RSSI events on second scan) and `bluetoothctl devices` listed 39 devices (addresses omitted).
- Installed files verified byte-identical to repository copies via `cmp`; `systemd-analyze verify`, `sh -n`, and `./Documentation/beyond1lte/test-beyond1lte-bt-firmware` (20 passed, 0 failed) all passed.

## Audio mixer defaults, capture test, and MCLK2 investigation (#97)

### Live baseline on mb013 (kernel 7.2.0-rc2-gcf43bd497a47)
- Hardware state:
  - Playback Card 0 (`S10`): Cirrus CS35L41 smart amps on `hsi2c38` (`0x40` Bottom, `0x41` Receiver).
  - Capture Card 1 (`S10Mic`): Cirrus CS47L93 Madera codec on `spi2.0` (`s10-mic-uaif0`).
- Cold-boot baseline:
  - `Bottom Analog PCM Volume` = `0` (silent playback).
  - `Receiver Analog PCM Volume` = `0` (silent playback).
  - `alsa-restore.service` failed at boot with `Cannot open /var/lib/alsa/asound.state: No such file or directory`.
  - Capture on `hw:1,0` unrouted (`AIF1TX1 Input 1` = `'None'`, `AIF1TX2 Input 1` = `'None'`) yielded 0 non-zero samples (0.00%).
  - Kernel log recorded: `madera spi2.0: Missing MCLK2, requires 32kHz clock`.

### Deliverables and verification
- Unit tests (`Documentation/beyond1lte/test-beyond1lte-audio-default`): 20 passed, 0 failed.
- Installed ALSA state file: `Documentation/beyond1lte/asound.state` copied to `/var/lib/alsa/asound.state` (mode 644).
  - Configures `Bottom Analog PCM Volume` = `14` (verified owner-audible level, +14.5 dB).
  - Configures `Receiver Analog PCM Volume` = `0` (safe earpiece level to protect ear during loudspeaker playback).
  - Configures Card 1 capture muxes: `AIF1TX1 Input 1` -> `IN3L` (DMIC1), `AIF1TX2 Input 1` -> `IN4L` (DMIC2).
- Installed helper and service:
  - `Documentation/beyond1lte/beyond1lte-audio-default` installed to `/usr/local/sbin/beyond1lte-audio-default` (mode 755).
  - `Documentation/beyond1lte/beyond1lte-audio-default.service` installed to `/etc/systemd/system/` (mode 644).
  - `Documentation/beyond1lte/beyond1lte-audio-default.openrc` provided for OpenRC installations.
  - Service enabled in systemd (`systemctl enable beyond1lte-audio-default.service`) and started cleanly.
  - `systemd-analyze verify` exited 0.
- State restoration verification:
  - `systemctl restart alsa-restore.service` executed cleanly with exit code 0.
  - Current levels confirmed via `/usr/local/sbin/beyond1lte-audio-default --status`:
    - `Bottom Analog PCM`: 14
    - `Receiver Analog PCM`: 0
    - `AIF1TX1 Input 1`: IN3L
    - `AIF1TX2 Input 1`: IN4L
  - Tested playback via `aplay -D hw:0,0`: executed successfully without errors.

### Capture test verification (`hw:1,0`)
- Test command:
  ```sh
  arecord -D hw:1,0 -f S16_LE -r 48000 -c 2 -d 3 /tmp/capture_test_routed.wav
  ```
- Measured live results (Python wave/struct analysis):
  - Parameters: Signed 16-bit Little Endian, Rate 48,000 Hz, Stereo, Duration 3.0 s.
  - Total frames: 144,000 (288,000 samples).
  - Total non-zero samples: **284,779 (98.88%)**.
  - Channel 1 (top mic / DMIC1 / `IN3L`): **142,583 non-zero samples (99.02%)**, min = -504, max = 191.
  - Channel 2 (bottom mic / DMIC2 / `IN4L`): **142,196 non-zero samples (98.75%)**, min = -523, max = 88.
  - Total RMS amplitude: 75.10.
  - Hardware DMA engine verified active: `/sys/bus/platform/devices/soc@0:abox-mic-card/regs` recorded `WDMA1_CTL=0x400920 STATUS=0xd00080 STR=0xe76b0000 END=0xe76c0000 PERIOD=0x1000 POINT=0xe76b0000 UAIF0_CTL=0x1000014 FMT=0x984f000 DIV=0x17f ROUTE1=0x8`.
  - Pin pad edge transitions: `gpb0 edges: 0 1792 0 0 0 final=0x0`.

### MCLK2 investigation vs DT `clocks`
- Warning: `[ 0.875991] madera spi2.0: Missing MCLK2, requires 32kHz clock`.
- Driver source: `drivers/mfd/madera-core.c:491` in `madera_dev_init()`.
- Binding reference: `Documentation/devicetree/bindings/mfd/cirrus,madera.yaml` documents optional `clocks` ("mclk1", "mclk2", "mclk3"), where MCLK2 is an always-on 32kHz clock.
- Root cause: `arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts` does not specify `clocks` in `cs47l93: codec@0`. `devm_clk_bulk_get_optional()` returns 0 with `mclk[MADERA_MCLK2].clk = NULL`, prompting the driver warning.
- Impact evaluation:
  - `clk_prepare_enable(NULL)` safely returns 0 without error.
  - Audio capture in `snd-soc-s10-mic.c:239-245` clocks the codec SYSCLK dynamically via FLL1 locked to `AIF1BCLK` (1.536 MHz BCLK supplied by Exynos ABOX UAIF0), independent of MCLK2.
  - Mainline Exynos 9820 currently does not model or export an S2MPS19 PMIC 32kHz clock provider node to DT.
  - Finding: The warning is **benign** and does not impact codec functionality, capture, or playback.

### Post-reboot verification on `mb013` (2026-12-01, kernel `7.2.0-rc2-g9d36288c3cee`)
- Unattended boot restoration without manual steps:
  - `alsa-restore.service` ran at `22:59:13 CET` (`ActiveState=active`, `SubState=exited`, `Result=success`, `ExecMainStatus=0`), followed by `beyond1lte-audio-default.service` (`22:59:13`–`22:59:14 CET`, `Result=success`, `ExecMainStatus=0`, `0 changes made` — all four target controls already restored).
  - Live mixer state confirmed via `/usr/local/sbin/beyond1lte-audio-default --status` and `amixer -c 0 contents`: `Bottom Analog PCM Volume = 14`, `Receiver Analog PCM Volume = 0` (Digital PCM `817` / `0 dB`), `AIF1TX1 Input 1 = IN3L`, `AIF1TX2 Input 1 = IN4L`.
  - Installed `/usr/local/sbin/beyond1lte-audio-default` and `/etc/systemd/system/beyond1lte-audio-default.service` verified byte-identical to repository copies via `cmp`; `/var/lib/alsa/asound.state` persisted by `alsa-restore.service` with the expected control values.
- Unattended audible playback verification (simultaneous acoustic loopback, no manual mixer step):
  - Played a 1.5 s 1000 Hz stereo sine wave (`-10.5 dBFS`, `48 kHz`, `S16_LE`) via `aplay -D hw:0,0` (exit `0`) while recording 3.0 s via `arecord -D hw:1,0` (exit `0`).
  - Both microphones physically captured the radiated 1000 Hz tone:
    - Ch1 (`DMIC1` / `IN3L`): Goertzel @ 1000 Hz rose from `0.07` (pre-tone lead-in) to `1723.73` during playback (adjacent 800/1200 Hz bins `0.09`/`0.10`, >84 dB narrowband SNR; RMS `1224.30`, peak `1995`) and dropped to `0.01` (RMS `18.79`, peak `43`) in post-tone tail.
    - Ch2 (`DMIC2` / `IN4L`): Goertzel @ 1000 Hz rose from `0.15` (pre-tone lead-in) to `65.51` during playback (adjacent 800/1200 Hz bins `0.08`/`0.05`, >58 dB narrowband SNR; 1000 Hz dominant peak across 500–2000 Hz sweep by >110×; RMS `88.27`, peak `265`) and dropped to `0.02` (RMS `16.00`, peak `31`) in post-tone tail.
- Unattended standalone capture verification (`arecord -D hw:1,0 -f S16_LE -r 48000 -c 2 -d 3`):
  - Recorded 144,000 frames (288,000 samples), **286,137 / 288,000 non-zero samples (99.35%)**: Ch1 (`DMIC1` / `IN3L`) 142,887/144,000 (99.23%, min `-437`, max `159`, RMS `77.70`); Ch2 (`DMIC2` / `IN4L`) 143,250/144,000 (99.48%, min `-495`, max `135`, RMS `98.18`); total RMS `88.53`.
  - Active capture DMA confirmed via `/sys/bus/platform/devices/soc@0:abox-mic-card/regs`: `WDMA1_CTL=0x400921 STATUS=0x80500078 ... UAIF0_CTL=0x1000016 FMT=0x984f000 DIV=0x17f ROUTE1=0x8`.
- Boot `dmesg` again showed benign `[    1.105345] madera spi2.0: Missing MCLK2, requires 32kHz clock` followed by `CS47L93 silicon revision 1`, with zero kernel errors during playback or capture.
- Validation checks: `sh -n`, `systemd-analyze verify`, and `./Documentation/beyond1lte/test-beyond1lte-audio-default` (20 passed, 0 failed) all passed. See `Documentation/beyond1lte/audio-mixer.md` Section 6 for full tables.

## Rear main camera (S5K2L4) DT bring-up & capture prep (#126)

### Evidence categorization
- `measured`: Live measurements on test unit `mb013` running kernel `7.2.0-rc2-g9d36288c3cee`.
- `stock evidence`: Verified from `mb013`'s read-only stock `dtb` (`/dev/sda12`) and `dtbo` (`/dev/sda13`) partitions across all 9 `BEYOND1LTE EUR OPEN` overlays (revisions 17, 18, 19, 20, 21, 22, 23, 24, 26). All 9 revisions are identical for S5K2L4, `fimc_is_sensor0`, `hsi2c_0`, `hsi2c_24` (S2MPB02 BUCK1), and `hsi2c_42` (S2MPB03 LDO1–LDO6).
- `reference`: Mainline driver bindings and register/clock definitions shared with Exynos 9820 (`exynos9820-beyond2lte.dts`, `drivers/media/platform/samsung/exynos9820-camera/`).

### Stock overlay verification (S5K2L4 / CSIS0 / PMICs)

| Signal / Block | Stock `beyond1lte` (base DTB + DTBO rev 17–26) | Mainline DT (`exynos9820-beyond1lte.dts`) | Classification | Notes |
| --- | --- | --- | --- | --- |
| Sensor module / I2C addr | `fimc-is-2l4@10` (`reg = <0x10>`, `id = 0`, `position = 0` rear) | `s5k2l4: sensor@10` (`compatible = "samsung,s5k2l4"`, `orientation = <1>`, `rotation = <270>`) | Stock evidence + reference | All 9 revisions identical; `rev_reg` matches `0xa102` |
| `sensor_i2c_ch` / I2C bus | `sensor_i2c_ch = <0>`, `hsi2c_0` (`/hsi2c@10860000`, USI `0x10821008`, SPI 410 / `0x19a`, 1 MHz, `fast-plus-mode`, `reset-before-trans`) | `&usi0` (`0x108600c0`, `sysreg_peric1 0x1008`) + `hsi2c_cam0` (`0x10860000`, SPI 410, 1 MHz) | Stock evidence | Pins `gpc0-0`, `gpc0-1`: idle func 0 (`hsi2c0-bus-in`), active func 2 drv 0 (`hsi2c0_bus`) |
| `gpio_reset` | `gpio_reset = <&gpg2 6 1>` (`gpg2-6`) | `reset-gpios = <&gpg2 6 GPIO_ACTIVE_LOW>` | Stock evidence (pin) + reference (flag) | `s5k-cis.c` asserts reset with `GPIOD_OUT_HIGH` (physical LOW) and deasserts after MCLK |
| `mclk_ch` / `gpio_mclk` | `mclk_ch = <0>`, `gpio_mclk = <&gpc1 4 1>`, `sensor_mclk0_out` (func 1, pull-down, drv 0) / `sensor_mclk0_fn` (func 2, pull-none, drv 0) | `camera_clock_cis0` (`0x1a243008`, `CLK_DOUT_CMU_CIS_CLK0`), `s10_mclk0_idle` / `s10_mclk0_active` on `gpc1-4` | Stock evidence + reference | All 9 revisions identical; `EXYNOS7_PIN_DRV_LV1` = `0` |
| `gpio_ois_reset` | `gpio_ois_reset = <&gpg0 6 1>` (`gpg0-6` via `pinctrl_peric0`) | Not wired in `s5k-cis` | Stock evidence | Verified across all 9 revisions; OIS/AF MCU is separate from raw CIS capture and unused by `s5k-cis.c` |
| CSIS receiver / PHY / DMA | `fimc_is_sensor@17030000` (`csi_ch = 0`, SPI 309 / `0x135`, DMA SPI 315 / `0x13b`, `sensor0-ch-mode0` `0x170a0000`), `camif-wdma-top@170E0000`, `dphy_m4s4_csis0@17020500` (`phy` `0x19160b00`, `isolation = 0x70c`, `reset = 0`) | `camera_csis0: camera-csis@17030000` (4 data lanes, `samsung,pmu-phy-offset = <0x70c>`, `samsung,phy-reset-bit = <0>`, `samsung,phy-dc-combo`) | Stock evidence + reference | Links `csis0_ep` <-> `s5k2l4_ep` (`923 MHz`, `676 MHz`) |
| Main camera PMIC (S2MPB03) | `s2mpb03_pmic@56` on `hsi2c_42` (`0x15d30000`, USI `0x15c22010`, SPI 79 / `0x4f`, `hsi2c42_bus` `gpm6-0`/`gpm7-0` func 3 drv 0) | `&usi_cmgp1` (`0x15d300c0`, `sysreg_cmgp 0x2010`) + `hsi2c_cmgp1` + `s2mpb03@56` | Stock evidence | LDO1 `1.05 V` (`core`), LDO2 `1.10 V` (`vddq`), LDO3 `1.80 V` (`iovdd`), LDO4 stock `0.70–1.025 V` / DT fixed `1.025 V` (`retention`), LDO5 `2.40 V` (`avdd24`), LDO6 `2.80 V` (`avdd28`). Fixed `1.025 V` on LDO4 matches stock max and `s5k-cis.c` (enables without calling `regulator_set_voltage`) |
| Sub-PMIC (S2MPB02 BUCK1) | `s2mpb02_pmic@59` on `hsi2c_24` (`0x10920000`, USI10 `0x10821038`, SPI 422 / `0x1a6`, `hsi2c24_bus` `gpp6-0`/`gpp6-1` func 2 drv 0); `s2mpb02-buck1` `1.30 V`, `boot-on`, `always-on` | `usi_sub_pmic` (`0x109200c0`, `sysreg_peric1 0x1038`) + `hsi2c_sub_pmic` + `s2mpb02@59` (`s2mpb02_buck1`) | Stock evidence | Required by `s10-s2mpb03.c` (`s10_s2mpb02_buck1_require`); secondary rails for other cameras intentionally omitted |
| ISPPRE power & clocks | Exynos 9820 ISPPRE domain (`pd_isppre`) & CMU_ISPPRE (`0x17000000`) | `camera_isppre_hold` (root node, avoids `simple_bus_reg` warning), `camera_clock_isppre@17000000` | Reference | All 7 camera modules already check `of_machine_is_compatible("samsung,beyond1lte")` |

### DTB compile check
- Built with kbuild (`make O=/tmp/out-126 ARCH=arm64 LLVM=1 W=1 exynos/exynos9820-beyond1lte.dtb` using LLVM 21 on ARM64):
  - Result: **clean build**, exit 0, `52,559` bytes, zero new `W=1` warnings (pre-existing `simple_bus_reg` warnings only on `interrupt-controller@10100000`, `abox-speaker-card`, and `abox-mic-card`).
  - Decompiled DTB verified via `dtc -I dtb -O dts`: all 19 camera/USI/I2C/PMIC/pinctrl nodes, all 7 regulators (`s2mpb02-buck1`, `s2mpb03-ldo1..6`), and bidirectional `csis0_ep` <-> `s5k2l4_ep` endpoint phandles present.

### Live baseline and capture readiness on `mb013` (kernel `7.2.0-rc2-g9d36288c3cee`)
- Measured running state:
  - All 7 camera kernel modules are already built (`=m`) and installed under `/lib/modules/7.2.0-rc2-g9d36288c3cee/kernel/drivers/media/platform/samsung/exynos9820-camera/` (`exynos9820-csis`, `s5k-cis`, `s10-cis-clock`, `s10-isppre-clock`, `s10-isppre-hold`, `s10-s2mpb02`, `s10-s2mpb03`).
  - `/proc/device-tree` lacks all camera nodes; `/dev/video*` does not exist; `sudo modprobe exynos9820-csis` fails with `Resource temporarily unavailable` (`-EAGAIN`) because `s10_isppre_held` remains `false` without the `camera-isppre-hold` DT node.
  - `# CONFIG_OF_OVERLAY is not set` in `/proc/config.gz`, so DT nodes cannot be injected at runtime without booting a DTB built from the updated DTS.
  - `CmaTotal: 61440 kB` (`CmaFree: 45056 kB`), matching the `beyond2lte` budget for `2016x1512` capture (`4 × 6.1 MiB`).
- Prepared rootfs prerequisites on `mb013` (no `/boot` modifications, no reboot):
  - Installed GPL-2.0 register table `firmware/samsung/s10/s5k2l4.s5k` to `/lib/firmware/samsung/s10/s5k2l4.s5k` (`0644`, `9057` bytes, SHA-256 `b9a47b96c8068aebd0d386c942a53f63c78a17218edb08969374dad395a61239`, verified byte-identical via `cmp`).
  - Compiled and installed `/usr/local/bin/s5k2l4-capture` (`0755`, built cleanly with `gcc -O2 -Wall -Wextra -Werror` from `tools/s10-camera/s5k2l4-capture.c`).
- Pending operator action:
  - Deploy the rebuilt `exynos9820-beyond1lte.dtb` to `/boot` and perform an operator-authorized reboot (or one-shot boot) of `mb013`, then load the camera modules and run:
    ```sh
    for m in s10-isppre-hold s10-isppre-clock s10-s2mpb02 s10-s2mpb03 s10-cis-clock s5k-cis exynos9820-csis; do sudo modprobe "$m"; done
    sudo env S5K2L4_SKIP=3 S5K2L4_EXPOSURE=25232 S5K2L4_GAIN=512 /usr/local/bin/s5k2l4-capture /root/s5k2l4-frame.raw 2016 1512 4
    ```

## Phosh/Phoc touchscreen orientation sync across rotations (#182)

### Root cause & measured baseline on `mb013` (`7.2.0-rc2-g9d36288c3cee`, Phoc `0.59.0`)
- Display: `simpledrm` `card0-Unknown-1` (`1440x3040@60 Hz`, `dummy-panel` `66x140 mm`, `'is-builtin': <false>`).
- Touch: `s6sy761` (`/dev/input/event1`, `platform-104b0000.i2c`, `0-0048`), `evdev` `ABS_X/Y/MT_POSITION_X/Y = 0..4096`, `ABS_MT_SLOT = 0..15`.
- Phoc `0.59.0` (`phoc_output_is_builtin()`) only recognizes `LVDS-`, `eDP-`, `DSI-`, `DPI-` (and `WL-`/`X11-`/`HEADLESS-` under `fake-builtin`), does not parse `WL_OUTPUT` from udev, and cannot match `Unknown-1`'s empty `(null)/(null)/(null)` make/model/serial via `gsettings`. As a result, `wlr_cursor_map_input_to_output()` is never called for `s6sy761`, so `wlr_cursor` skips `apply_output_transform()` and maps raw portrait touch coordinates linearly onto rotated landscape surfaces (`90`/`180`/`270` broken).

### Userspace fix & verification
- Added `Documentation/beyond1lte/90-beyond1lte-touchscreen.rules`, `Documentation/beyond1lte/beyond1lte-touch-rotation`, `Documentation/beyond1lte/beyond1lte-touch-rotation.service`, `Documentation/beyond1lte/install-beyond1lte-touch-rotation`, `Documentation/beyond1lte/test-beyond1lte-touch-rotation`, and `Documentation/beyond1lte/phosh-display-touch.md`.
- `beyond1lte-touch-rotation` watches `zwlr_output_manager_v1`, updates `/var/lib/beyond1lte-touch/matrix.env` for `Unknown-*` (while forcing identity `1 0 0 0 1 0` if a native `DSI-*` connector is present), and triggers udev `remove`+`add` on `s6sy761` (`event1`) so `libinput` reloads `LIBINPUT_CALIBRATION_MATRIX` live without restarting Phoc.
- Verified live and after cold-restarting `greetd.service` + `udev` `event1` + `beyond1lte-touch-rotation.service` on `mb013`:
  - `s6sy761` `udevadm` property and `libinput_device_config_calibration_get_matrix()` matched expected matrices across `normal`, `90`, `180`, and `270`.
  - Wayland `wl_touch.down` tap accuracy across 4 targets per transform (`scale=4.0`, `360x760` / `760x360`) landed within `0.11` logical pixels across all 4 transforms (verified via fullscreen `zwlr_layer_shell_v1` overlay + `uinput` `0..4096` virtual touchscreen importing `/var/lib/beyond1lte-touch/matrix.env`).
  - Unit tests (`./Documentation/beyond1lte/test-beyond1lte-touch-rotation`: 6/6 passed) and `udevadm verify` passed. (Full host reboot not triggered from within the `mb013`-hosted automation session.)

## Bluetooth Phosh UI / early-boot patchram & UART baudrate (#211)

- Root cause on `mb013` (`7.2.0-rc2-g2357922d9c22`, `phosh 0.59.0-r1`, `gnome-bluetooth 47.2`, `bluez 5.87`):
  - `hci_uart_bcm` missed `BCM4362A2.samsung,beyond1lte.hcd` in initramfs at `4.875 s`; `beyond1lte-bt-firmware.service` rebound `serial0-0` at `6.481 s` and uploaded 176,645 bytes at `115200` bps (no `max-speed` in DT), blocking `bluetooth.service` until `27.352 s`, 14.4 s after `phosh` became ready at `12.959 s`.
  - Controlled AT-SPI verification confirmed Phosh and `gnome-bluetooth` hide/grey-out Bluetooth UI during the unbind/rebind window (`[NO_HCI_NO_BLUEZ]`) and recover dynamically once `hci0` + `org.bluez` appear without restarting `phosh`; `gnome-control-center bluetooth` sets `Pairable: yes` and `Discoverable: yes` automatically while open.
- Changes & verification (`beyond1lte` only):
  - `arch/arm64/boot/dts/exynos/exynos9820-beyond1lte.dts`: added `max-speed = <2000000>;` under `&serial1/bluetooth`; built `exynos/exynos9820-beyond1lte.dtb` with `W=1` and installed to `/boot/dtbs/exynos/7.2.0-rc2-g2357922d9c22-beyond1lte.dtb` (`cmp` verified).
  - Updated `Documentation/beyond1lte/beyond1lte-bt-firmware` (waits on in-progress `hdev->setup()` before rebind), added `20-beyond1lte-bt-firmware.files` + `install-beyond1lte-bt-firmware`, and expanded `test-beyond1lte-bt-firmware` (30/30 pass, `sh -n` and `systemd-analyze verify` clean).
  - Installed tools and packed device-local `BCM4362A2.samsung,beyond1lte.hcd` into `/boot/initramfs-7.2.0-rc2-g2357922d9c22-beyond1lte` (`xz -t` and `cpio -t` verified); verified `phosh` UI + `gnome-control-center bluetooth` + `pulseaudio` (`module-bluez5-discover`) after `systemctl restart greetd`. (Full OS reboot and physical BT speaker pairing/A2DP playback remain pending operator reboot / speaker in pairing mode.)
- Debian 13 (`7.3.8-g096d34b20b7b`) follow-up on `mb013` (2026-12-20):
  - Pre-install audit: live DT `max-speed = 2000000`, `/lib/firmware/brcm/BCM4362A2.samsung,beyond1lte.hcd`, and #237/#251 BlueZ files were present; `beyond1lte-bt-firmware`, `beyond1lte-bt-firmware.service`, `20-beyond1lte-bt-firmware.files`, and `.hcd` in `/boot/initramfs-7.3.8-g096d34b20b7b-fw` were missing (`build 0000`, `hci_revision=0`).
  - Backed up `/boot/initramfs-7.3.8-g096d34b20b7b-fw` to `/var/backups/beyond1lte-211/` and ran `install-beyond1lte-bt-firmware --pack-initramfs /boot/initramfs-7.3.8-g096d34b20b7b-fw` (exit 0, `cmp` identical, `systemd-analyze verify` clean, `xz -t` OK, `439` cpio entries, `test-beyond1lte-bt-firmware` 37/37 pass). Boot entries untouched (`/boot/loader/loader.conf` default remains `k7.3.8-g096d34b20b7b.conf`; `initramfs-debian-s10-fw` untouched).
  - Live `systemctl start beyond1lte-bt-firmware.service` exited 0 in `4.67 s` (`2.065 s` `.hcd` upload at `2 Mbps`, `build 0173`, `hci_revision=173`); idempotent re-run skipped rebind; `bluetoothctl show` `Powered: yes`, `Pairable: yes`; `10 s` scan saw `55` devices (`24` RSSI events, addresses/names omitted).
  - Not verified: **second cold boot** (reboot not authorized; operator check pending) and **A2DP playback** (`0` paired/trusted/connected, `0` A2DP Sink `0000110b` devices, `1` unpaired `audio-card` device; Debian 13 lacks `libspa-0.2-bluetooth` and `wireplumber`, `Audio Source` `0000110a` not registered). See `Documentation/beyond1lte/bluetooth-firmware.md` Section 7.

## Front camera (S5K3J1) DT bring-up & capture (#191)

- Stock DT/DTBO verification (`mb013`, `/dev/sda12` + `/dev/sda13` rev 8 `fimc-is_sensor_3j1@10`, `position = 1`, `id = 1`):
  - `hsi2c_cam2` (`0x10880000`, `usi_cam2`, `gpc0-4/5`, 1 MHz `fast-plus-mode`, `reset-before-trans`), `reset-gpios = <&gpg2 5 GPIO_ACTIVE_LOW>`, `camera_subcam_mux` on `<&gpg4 3 GPIO_ACTIVE_HIGH>` (`mux_state = 0`).
  - `camera_clock_cis1` (`0x1a24300c`, `CLK_DOUT_CMU_CIS_CLK1`, 26 MHz) with `gpc1-5` (`s10_mclk1_idle` / `s10_mclk1_active` on `hsi2c_cam2`).
  - `s2mpb02` rails: `buck2` `1.30 V` (`pre`), `ldo13` `2.95 V` (`avdd`), `ldo6` `1.80 V` (`iovdd`), `ldo5` `1.05 V` (`dvdd`).
  - `camera_csis2` (`17050000.camera-csis`, D-PHY `0x19162300`, DMA `0x170c0000`, PMU `0x730`, reset bit `1`, SPI 311/317), 4 data lanes (`1 2 3 4`), link frequency `903.5 MHz`.
- Measured on `mb013` (`7.2.0-rc2-g3d6920058489`, `cma=256M`, `CmaTotal 262144 kB`):
  - `s5k-cis 6-0010: s5k3j1: model 0x30a1 revision 0xa101`; `exynos9820-csis 17050000.camera-csis: camera ready: video1` (rear `s5k2l4 5-0010` intact on `video0`); `gpio-mux camera-subcam-mux: 2-way mux-controller registered`; `/lib/firmware/samsung/s10/s5k3j1.s5k` SHA-256 `ef8decfa6393ee9729d725e5fb2aa366391accde0d8bc24ac309041320c85c89`.
  - Live debugfs during active stream: `gpg4` `gpio-3` (`mux`) `out lo`, `gpg2` `gpio-5` (`reset`) `out hi ACTIVE LOW` (deasserted; `out lo` when idle), `s10-cis1-output` `26000000 Hz` enabled, regulators `VDD_EXT_1P3_PB02` `1300 mV` / `VDDD_1.05V_VT` `1050 mV` / `VDDIO_1.8V_VT` `1800 mV` / `VDDA_2.95V_VT` `2950 mV` all enabled, zero CSIS/DMA errors.
  - Light proof (`1824x1368` BA10, `/usr/local/bin/s5k3j1-capture`, `exposure=1427`, `gain=512`, default `V4L2_CID_VBLANK=63`):
    - `white:torch=0`, `s2mpb02:strobe=0`: `4,990,464` B, `min=48`, `max=292`, `mean=63.751`, `std=2.765`, `>70=0.812%`, SHA-256 `44a4f271c2b8aeb23894850499700d39b580b247eff597c01531d29d3a4e1e92`.
    - `white:torch=10` (max, strobe off): `4,990,464` B, `min=50`, `max=615`, `mean=73.746`, `std=26.833`, `>70=38.722%`, SHA-256 `d017b1e2c25497de2bd26c104de6295b02a28d22b321dc65ee7da65e86f5ea71`.
  - Non-black structured scene captures with extended `V4L2_CID_VBLANK=10000` on `/dev/v4l-subdev1` and `white:torch=10`:
    - `1824x1368` (`exposure=11364`, `gain=512`; `torch=0` control `mean=64.547`, `std=5.032`, `max=877`): `4,990,464` B, `min=55`, `max=1023`, `mean=135.853`, `std=134.320`, `>70=97.925%`, SHA-256 `423d54dea09f5ce1b30dfe8620fe16f3127c3c1bd17926020770c706b458ac4a`.
    - `3648x2736` (`exposure=12732`, `gain=512`): `19,961,856` B, `min=9`, `max=1023`, `mean=111.057`, `std=101.329`, `>70=93.124%`, SHA-256 `054029feff63c7a3c96e7e8aff47b8e46910bf8d507f2ad157e26f82cca791b1`.
  - Rebased onto `origin/main` (`eebef6870e8b1`); `make O=out ARCH=arm64 LLVM=1 W=1 exynos/exynos9820-beyond1lte.dtb` clean (`56,502` B, zero new warnings).

## Sustained ext4 write stability on `7.3.8-g096d34b20b7b` (#371)

- Device: `mb013` (Galaxy S10, SM-G973F, `beyond1lte`), Debian 13 trixie, `Cpus_allowed_list: 0-5`, `RuntimeWatchdogSec=60s`.
- Kernel: `7.3.8-g096d34b20b7b`, boot entry `k7.3.8-g096d34b20b7b.conf` (default unchanged), boot ID `3cdd55c8-51e8-47c6-9928-8dbfeeefa3c1`.
- Ancestry check: `git merge-base --is-ancestor 3629caacc9e1 096d34b20b7b` = exit `0`.
- Active `#44` items from `3629caacc9e1` on running `7.3.8-g096d34b20b7b`:
  - Retained: `reg_dummy` `regulator-always-on`/`regulator-boot-on`, `ufshcd_parse_gear_limits()` in `ufs-exynos.c`, `set_boost` removed in `cpufreq-dt.c`, `# CONFIG_PM_AUTOSLEEP is not set`, `CONFIG_CPU_FREQ_DEFAULT_GOV_SCHEDUTIL=y`, `# CONFIG_CPU_FREQ_GOV_POWERSAVE is not set`, `# CONFIG_SLUB_DEBUG is not set`, `CONFIG_PSTORE=y` (`ramoops@fd910000`, `2048 KiB`).
  - Relaxed on `7.3.8` line: `CONFIG_CPU_IDLE=y`, `CONFIG_ARM_PSCI_CPUIDLE=y`, `cpu-idle-states` active, `policy4` max `2314000 kHz`, `policy6` max `2530000 kHz`.
  - Not wired in `exynos9820-beyond1lte.dts` (`beyond2lte`-only in `3629caacc9e1`): `mali-supply`, UFS `vdd-hba`/`vcc`/`vccq`/`vccq2-supply`, `limit-hs-gear = <2>` (UFS runs `FAST series_B G_3 L_2`; `ufshcd_populate_vreg` assumes supplies enabled).
- Boot fallbacks verified intact (non-empty artifacts): `issue34.conf`, `safemode.conf`, `fsck.conf`.
- Workload window: `2026-12-20T22:21:08Z` to `2026-12-20T22:54:24Z` (`1996 s` / `33m16s`), file-level writes on mounted `/` (`/dev/sda32`, ext4), `fio-3.39` (`direct=0`, buffered + `fsync`/`fdatasync`) + metadata churn worker (`5` parallel writers overlapping `~29 min`):
  - `fio` group (`seq_a` 1 MiB write `fsync=64` 2G, `seq_b` 256 KiB write `fdatasync=128` 2G, `rand_4k` 4 KiB randwrite `fsync=256` 1G; `runtime=1922.3 s`): `77,866,598,400 B` (`72.52 GiB`) written, `39,558 KiB/s` (`38.63 MiB/s`), `265.29` write IOPS, `509,949` write IOs, `1,901` sync ops, `327,680 B` read. (`mixed_rw_unlink` exited early with `error=5` reading 0-byte file under `create_on_open=1`; folded into group report.)
  - `fio` replacement `mixed_64k_extra` (64 KiB `randrw` 80/20 `fsync=64` 1G, no `create_on_open`, `runtime=1740.0 s`): `8,929,673,216 B` (`8.32 GiB`) written, `2,236,940,288 B` (`2.08 GiB`) read, `5,011 KiB/s` (`4.89 MiB/s`) write bw, `78.31` write IOPS, `136,256` write IOs, `2,129` sync ops, `error=0`, `rc=0`.
  - `meta_worker` (`tar -cf`, `tar -xf`, `find -delete`, `cp -a`, `sync -f`, `rm -rf`): `85` cycles completed.

| Metric | Before (`22:21:01Z`) | After (`22:54:24Z`) | Delta / Notes |
|---|---|---|---|
| `uname -r` | `7.3.8-g096d34b20b7b` | `7.3.8-g096d34b20b7b` | No reboot |
| `boot_id` | `3cdd55c8-51e8-47c6-9928-8dbfeeefa3c1` | `3cdd55c8-51e8-47c6-9928-8dbfeeefa3c1` | Same boot |
| `proc_tainted` | `0` | `0` | Clean |
| `dmesg` `EXT4-fs error` | `0` | `0` | `0` during run |
| `dmesg` `EXT4-fs`/JBD2/UFS/SCSI warn/err | `0` | `0` | `0` during run |
| `dmesg` `BUG`/`Oops`/`soft lockup`/`panic`/`KASAN`/`Call Trace` | `0` | `0` | `0` during run |
| `dmesg` `segfault` | `0` | `0` | `0` during run |
| `oom_kill` (`/proc/vmstat`) | `0` | `0` | `0` during run |
| `/sys/fs/ext4/sda32/errors_count` | `0` | `0` | `first/last_error_time=0` |
| `/sys/fs/pstore/` | empty | empty | No crash dump |
| `tune2fs -l /dev/sda32` state | `clean` | `clean` | `Last checked: Sat Nov 21 23:54:26 2026` |
| `session_write_kbytes` | `2529256` | `120194540` | `+117665284 KiB` (`112.21 GiB`, `57.57 MiB/s` avg) |
| `lifetime_write_kbytes` | `254697315` | `372362599` | `+117665284 KiB` (`112.21 GiB`) |
| `/proc/diskstats` `sda32` sectors written | `5059992` | `240390560` | `+235330568` (`120,489,250,816 B` / `112.21 GiB`) |
| `MemAvailable` (MiB) | `5282` | `5283` | Telemetry min/max/avg: `5256` / `5424` / `5345` (`n=32`) |
| `MemFree` (MiB) | `175` | `3951` | Telemetry min/max/avg: `44` / `2753` / `951` (`n=32`) |
| `max170xx_battery` temp (°C) | `29.5` | `29.8` | Telemetry min/max/avg: `29.3` / `29.8` / `29.6` (`n=32`); bat `99%` `Full` |
| `cpucl2` / `cpucl1` / `cpucl0` / `g3d` (°C) | `44`/`43`/`43`/`43` | `48`/`46`/`45`/`45` | Max `49`/`52`/`53`/`45`, avg `46.0`/`44.6`/`45.3`/`44.8` (`n=32`) |
| `load1` | `0.52` | `3.35` | Telemetry min/max/avg: `0.5` / `7.2` / `6.2` (`n=32`) |

- Non-ext4 messages during workload window (`journalctl -b 0 --since "2026-12-20 23:20:00"`, 3 lines total): 2× `systemd-journald: Under memory pressure, flushing caches.` and 1× `brcmf_msgbuf_rxbuf_ctrl_post: Failed to alloc SKB`. Boot-time `irq 128: nobody cared` (`t=12.175 s`) predated the workload (tracked in `#238`).
- Scope: `beyond1lte` only; does not apply S10+ (`beyond2lte`) results and does not close `#44` or `#377`.

## Backlight optical luminance proof on `7.3.8-g0860dabd419c` (#190)

- Device: `mb013` (Galaxy S10, SM-G973F, `beyond1lte`), `7.3.8-g0860dabd419c`, `tainted=0`.
- Backlight: `/sys/class/backlight/s6e3ha9-beyond1` (`type=raw`, `max_brightness=255`, `brightness=128`, `bl_power=0`), below `card0-Unknown-1` (`connected`, `enabled`, `On`, `1440x3040`).
- AOR register writes (`dynamic_debug` on `drivers/video/backlight/s6e3ha9_beyond1_bl.c`): `255 -> 0x0014`, `128 -> 0x0463`, `100 -> 0x0476`, `10 -> 0x0ba4`, `0 -> 0x0bc9`; `0` driver errors.
- Sensor availability: `/sys/bus/iio/devices/` empty (no ALS/CHUB/SSP IIO driver); `s5k3j1` (`6-0010`, `/dev/video1`) optical capture used instead. Values are uncalibrated 10-bit sensor digital numbers (DN), not SI lux/cd/m².
- Method: `greetd` stopped temporarily, `/dev/fb0` (`1440x3040` `XR24`) filled full-black (`0x00`) or full-white (`0xff`), `0.5 s` settle per step, `s5k3j1-capture` `1824x1368` `BA10` (`4` buffers, `2` warmup skipped, `gain=512`). `VBLANK` restored to `63`, `brightness` restored to `128`, `/dev/fb0` cleared, `greetd` restarted.
- Sweep 1 (`VBLANK=63`, `exposure=1427`, `gain=512`):

| Case | `fb` | `actual` | `mean` (10-bit DN) | `std` | `max` | `>70` (%) |
|---|---|---:|---:|---:|---:|---:|
| `v63_black_bl0` | `black` | `0` | `63.630` | `2.765` | `377` | `0.615` |
| `v63_white_bl0` | `white` | `0` | `63.837` | `2.789` | `390` | `0.805` |
| `v63_white_bl10` | `white` | `10` | `63.940` | `2.802` | `417` | `0.919` |
| `v63_white_bl128` | `white` | `128` | `69.477` | `4.208` | `422` | `37.712` |
| `v63_white_bl255` | `white` | `255` | `72.058` | `5.202` | `426` | `58.343` |
| `v63_black_bl255` | `black` | `255` | `63.648` | `2.777` | `414` | `0.637` |

- Sweep 2 (`VBLANK=10000`, `exposure=11000`, `gain=512`, full-frame `mean` net vs `black_pre_0=64.103`, center `200x200` ROI net vs `64.581`):

| Step | `fb` | `actual` | AOR | `mean` | Net | `std` | `max` | `>70` (%) | `center` | `sha256` (prefix) |
|---|---|---:|---|---:|---:|---:|---:|---:|---:|---|
| `black_pre_0` | `black` | `0` | `0x0bc9` | `64.103` | `+0.000` | `3.381` | `894` | `1.166` | `64.581` | `7d64e088076f` |
| `white_up_0` | `white` | `0` | `0x0bc9` | `65.574` | `+1.471` | `3.641` | `898` | `5.414` | `67.899` | `eb70d5f51dbf` |
| `white_up_10` | `white` | `10` | `0x0ba4` | `66.455` | `+2.352` | `3.851` | `928` | `10.669` | `69.772` | `2eba5f0361d5` |
| `white_up_50` | `white` | `50` | `0x0a1e` | `76.951` | `+12.848` | `7.485` | `943` | `81.181` | `92.575` | `fcd79c4f41d1` |
| `white_up_92` | `white` | `92` | `0x0476` | `109.344` | `+45.241` | `21.825` | `987` | `99.903` | `162.973` | `af305dc5efeb` |
| `white_up_126` | `white` | `126` | `0x0476` | `109.373` | `+45.270` | `21.823` | `987` | `99.908` | `162.987` | `4447d1921fb0` |
| `white_up_128` | `white` | `128` | `0x0463` | `109.766` | `+45.663` | `22.011` | `977` | `99.914` | `163.920` | `b8e84f63b8bc` |
| `white_up_165` | `white` | `165` | `0x014f` | `124.818` | `+60.715` | `28.869` | `1017` | `99.996` | `196.701` | `f3e30ebf3bf8` |
| `white_up_223` | `white` | `223` | `0x014f` | `124.777` | `+60.674` | `28.852` | `1019` | `99.995` | `196.675` | `cc747d83744f` |
| `white_up_255` | `white` | `255` | `0x0014` | `130.066` | `+65.963` | `31.271` | `1023` | `99.998` | `208.195` | `9b800e324f48` |
| `white_dn_128` | `white` | `128` | `0x0463` | `109.807` | `+45.704` | `21.973` | `1010` | `99.921` | `164.089` | `9fd2dd7f4613` |
| `white_dn_10` | `white` | `10` | `0x0ba4` | `66.478` | `+2.375` | `3.948` | `953` | `10.830` | `69.740` | `f04a89652106` |
| `white_dn_0` | `white` | `0` | `0x0bc9` | `65.536` | `+1.433` | `3.781` | `958` | `5.304` | `67.670` | `0210f64e9863` |
| `black_post_255` | `black` | `255` | `0x0014` | `64.101` | `-0.002` | `3.604` | `972` | `1.230` | `64.626` | `e1e0108f7c9c` |
| `black_post_0` | `black` | `0` | `0x0bc9` | `64.033` | `-0.070` | `3.604` | `954` | `1.146` | `64.587` | `e6033afedb90` |

- Net ratios (`white` above `black_pre_0`): full-frame `255/0 = 44.8×`, `255/10 = 28.0×`; center ROI `255/0 = 43.3×`, `255/10 = 27.7×`.
- Controls: `black` `0 -> 255` delta `-0.002 DN` (`center +0.045 DN`), ruling out electrical/AOR crosstalk.
- AOR plateaus match table: `92..126` (`0x0476`) `Δ=+0.029 DN`; `165..223` (`0x014f`) `Δ=-0.041 DN`.
- Up/down repeatability: `128` `Δ=+0.041 DN`, `10` `Δ=+0.023 DN`, `0` `Δ=-0.038 DN`.
- Post-sweep checks: `s6e3ha9-beyond1` `128/255` (`actual=128`, `bl_power=0`, `type=raw`), `card0-Unknown-1` `connected`/`enabled`/`On`/`1440x3040`, `greetd=active`, `s6sy761` (`input1`), `wlp1s0` `UP`/`LOWER_UP`, audio cards `0 S10` / `1 S10Mic`, UDC `not attached`, `s6e3ha9` `dmesg` errors `0`, `vblank=63`, `tainted=0`.
- Note: initial `VBLANK=30000` failed `STREAMON` (`-110`, `s5k-cis 6-0010`); `VBLANK=63` and `VBLANK=10000` succeeded `0` errors.
- Scope: `beyond1lte` only; calibrated SI lux not measured (no ALS IIO device).
