# BCM4773 / BCM47752 GNSS and Sensor Hub Transport on `beyond2lte` (SM-G975F)

Architecture, hardware evidence, GPIO conflict resolution, mainline transport design, and userspace bring-up plan for issues [#8](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/8) (GNSS/GPS) and [#5](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/5) (sensor hub transport prerequisite) on the Samsung Galaxy S10+ (`beyond2lte`, SM-G975F).

Every claim below is labeled with its evidence class: **Stock** (extracted from this unit's stock DTBO/recovery logs or pinned vendor kernel `LineageOS/android_kernel_samsung_exynos9820` commit `4bcfb0263b21`), **Reference** (`gangg111/S10Plus_Linux` commit `b194b70a` on SM-G975F or `butztill/s10-linux` commit `d8135b24` on SM-G973F `beyond1lte`), **Measured** (read directly on this SM-G975F under mainline Linux), or **Not measured** (pending coordinator one-shot boot).

---

## 1. Hardware Topology

- **Shared GNSS + Sensor Hub IC**: GNSS is not a separate UART or I2C peripheral on `beyond2lte`. Location (GNSS) and all motion/environment sensors (accelerometer/gyroscope, magnetometer, barometer, under-display ALS, optical proximity) are hosted inside a single **Broadcom BCM47752** IC (named `BCM4773@0`, compatible `ssp,BCM4773`, in Samsung's vendor device trees). [**Stock**; **Reference (SM-G975F)**]
- **Board revision matching**: Stock Android on this SM-G975F reported `ro.boot.revision = 26` and `ro.boot.dtbo_idx = 9`, matching stock DTBO overlay 09 (`/dev/sda13` merged onto base DTB `/dev/sda12`; vendor source `exynos9820-beyond2lte_eur_open_26.dts` + `exynos9820-sensorhub.dtsi`). [**Stock**]
- **Bus & Clocks**:
  - Controller: `spi17` (`spi@10970000`), which is the SPI function of **USI16** (`usi@109700c0`) in `PERIC1`. [**Stock**; **Reference**]
  - USI sysreg mode register: `<&sysreg_peric1 0x1048>`, mode `USI_MODE_SPI` (`2`). [**Stock**; **Reference**]
  - Interrupt: `GIC_SPI 426` (`INTREQ__USI16_USI`). [**Stock**]
  - CMU_PERIC1 clocks: mux `0x02a0` (`CLK_MOUT_PERIC1_USI16_USI_USER`), divider `0x1830` (`CLK_DOUT_PERIC1_USI16_USI`), gates `0x2108` (`IPCLK`) and `0x210c` (`PCLK`). [**Stock**; **Reference**]
  - SPI parameters: Mode 3 (`spi-cpol`, `spi-cpha`), max frequency 25 MHz, 64-byte FIFO, GPIO chip select (`cs-gpios = <&gph0 3 GPIO_ACTIVE_LOW>` because SSI frames exceed the 64-byte hardware FIFO and require manual CS hold across the full transfer). [**Stock**; **Reference**]
- **Core Power Rail (`vdd_mcu_1p8`)**:
  - Main PMIC `S2MPS19` **LDO21M** (`ldo21m`), 1.8 V, `regulator-always-on`. [**Stock**: `exynos9820-beyond2lte_common.dtsi` `LDO21M`]
  - On mainline Linux, the bootloader leaves LDO21M disabled, causing the hub to stay completely silent until `ldo21m` is declared and enabled via ACPM. [**Reference (SM-G975F & SM-G973F)**; on this unit: **Measured** on 5th one-shot run `7.2.0-rc2-g2b8c4b98fc4b`: `vdd_mcu_1p8` `state=enabled`, `1800000 µV` at boot]

---

## 2. Pinout and Resolution of the GPS Power-Enable Conflict

### Complete SPI17 / BCM4773 Pin Table (SM-G975F `beyond2lte`)

| Role | Stock DT property | Mainline DT property | SoC Pin | Stock global GPIO | Stock recovery log | Live boot debugfs (no SPI17 driver) | Evidence class |
| --- | --- | --- | --- | ---: | ---: | --- | --- |
| SPI17 CLK / MOSI / MISO | `spi17_bus` | `spi17_bus` | `gph0-0`, `gph0-1`, `gph0-2` (func 2) | — | — | — | **Stock** / **Reference** |
| SPI17 Chip Select | `controller-data/cs-gpio` | `cs-gpios` (active-low) | `gph0-3` | 217 | — | CON=0 DAT=0 PUD=1 | **Stock** / **Measured (boot)** |
| Host Request (IRQ) | `ssp-host-req` | `host-req-gpios`, IRQ `host-req` (`LEVEL_HIGH`) | `gpa1-7` | **15** | `15` | CON=0 DAT=0 PUD=1 | **Stock** / **Measured (boot)** |
| MCU Request (AP->Hub wake) | `ssp-mcu-req` | `mcu-req-gpios` | `gpg4-1` | **167** | `167` | CON=0 DAT=0 PUD=1 | **Stock** / **Measured (boot)** |
| MCU Response (Hub->AP ack) | `ssp-mcu-resp` | `mcu-resp-gpios` | `gpg4-2` | **168** | `168` | CON=0 DAT=0 PUD=1 | **Stock** / **Measured (boot)** |
| GPS / Hub Standby Power Enable | `ssp-gps-pwr-en` | `gps-pwr-en-gpios` | **`gpg0-2`** | **145** | **`145`** | CON=0 DAT=0 PUD=1 | **Stock** / **Measured (boot)** |
| Batch Wake / AP Sleep | `ssp-batch-wake-irq` | `batch-wake-gpios` | `gpa0-5` | **5** | `5` | CON=0 DAT=0 PUD=1 | **Stock** / **Measured (boot)** |
| Sensor Hub Interrupt | `ssp-shub-int` | `shub-int-gpios`, IRQ `shub-int` (`EDGE_FALLING`) | `gpa4-0` | **32** | `32` | CON=0 DAT=0 PUD=1 | **Stock** / **Measured (boot)** |
| Legacy Hub Power GPIO | `ssp-pwr-en` (absent) | *(unused; powered by `ldo21m`)* | *(none)* | `-2` (`-ENOENT`) | `-2` | — | **Stock** |

### Conflict Resolution: `gpg0-2` vs `gpg0-6`, `ssp-pwr-en=-2`, GPIO `145`, and Live `CON=0/DAT=0`

Issue #8 noted three apparent contradictions regarding GPS power enable. Cross-checking the Exynos 9820 pinctrl bank layout (`drivers/pinctrl/samsung/pinctrl-exynos-arm64.c`), the vendor kernel source (`drivers/sensorhub/brcm/ssp_dev.c`, `drivers/sensorhub/brcm/bbdpl/bcm_gps_spi.c`, `arch/arm64/boot/dts/samsung/exynos9820-sensorhub.dtsi`), and this unit's two stock recovery `last_kmsg` logs resolves all three without ambiguity:

1. **Exact stock GPIO arithmetic confirms GPIO `145` is `gpg0-2` (not `gpg0-6`)** [**Stock**]:
   Summing the Exynos 9820 pin banks in registration order (`pinctrl0` ALIVE through `pinctrl5` PERIC0):
   - `pinctrl0` (ALIVE): `gpa0`(8: 0–7), `gpa1`(8: 8–15), `gpa2`(8: 16–23), `gpa3`(8: 24–31), `gpa4`(2: 32–33), `gpq0`(7: 34–40), `etc0`(6: 41–46) → total 47.
     - Cross-check: `gpa0-5` = **5** (batch-wake), `gpa1-2` = **10** (NFC IRQ), `gpa1-7` = **15** (host-req), `gpa2-6` = **22** (NFC clkreq), `gpa4-0` = **32** (shub-int).
   - `pinctrl1` (AUD): `gpb0`(5), `gpb1`(8), `gpb2`(4) → +17 (base 64).
   - `pinctrl2` (CMGP): `gpm0`..`gpm31` (32×1) → +32 (base 96).
   - `pinctrl3` (FSYS0): `gpf0`(6) → +6 (base 102).
   - `pinctrl4` (FSYS1): `gpf1`(6), `gpf2`(3), `gpf3`(3) → +12 (base 114).
   - `pinctrl5` (PERIC0): `gpp0`(8: 114–121), `gpp1`(8: 122–129), `gpp2`(8: 130–137), `gpp3`(5: 138–142), **`gpg0`(8: 143–150)**, `gpg1`(8: 151–158), `gpg2`(7: 159–165), `gpg4`(4: 166–169).
     - **`gpg0-2` = `143 + 2 = 145`** — exact match to the stock recovery log (`ssp-gps-pwr-en=145`). (`gpg0-6` would be `143 + 6 = 149`.)
     - Cross-check: `gpg4-1` = `166 + 1 =` **167** (MCU-req), `gpg4-2` = `166 + 2 =` **168** (MCU-resp); in `pinctrl6`, `gpp6-2` = **188** (NFC enable), `gpp6-3` = **189** (NFC firm). Every single stock recovery GPIO number matches identically.

2. **`ssp-pwr-en=-2` is a separate, optional property — not a failure of `ssp-gps-pwr-en`** [**Stock**]:
   - In `drivers/sensorhub/brcm/ssp_dev.c` (`ssp_parse_dt()`), the driver queries optional `of_get_named_gpio(np, "ssp-pwr-en", 0)` for legacy boards with a dedicated hub power-enable GPIO and logs `[SSPBBD] ssp-pwr-en=-2` (`-ENOENT`) when omitted. On Exynos 9820 (`beyond2lte`), core MCU power comes from PMIC `LDO21M` (`ssp-vdd-mcu-1p8 = "vdd_mcu_1p8"`), so `ssp-pwr-en` is intentionally omitted.
   - Separately, `drivers/sensorhub/brcm/bbdpl/bcm_gps_spi.c` (`bcm_spi_probe()`) queries `of_get_named_gpio(np, "ssp-gps-pwr-en", 0)`, which resolves `<&gpg0 2 0x0>` to stock GPIO **145**, configures it as output LOW (`0`), and exports `/sys/class/sec/gps/GPS_PWR_EN`.

3. **Why standalone DTBO decompilation pointed to `gpg0-6`** [**Stock**]:
   - Unapplied DTBO overlays (`/dev/sda13`) encode external phandle references (such as `&gpg0` in `ssp-gps-pwr-en = <&gpg0 2 0x0>`) as placeholder integers patched via `__fixups__` when merged onto the base DTB (`/dev/sda12`). Decompiling overlay 09 standalone without applying `__fixups__` caused that placeholder integer to collide with a local pinctrl phandle in the overlay (`gpg0-6`).

4. **Why live mainline `debugfs` read `gpg0-2` as `CON=0, DAT=0, PUD=1` and stock recovery logged `GPS: false`** [**Measured (boot)**; **Stock**]:
   - On the running mainline kernel (`7.2.0-rc2-g4335ac7b815f`), no `spi17` node or driver exists, so `gpg0-2` stays in its bootloader default state (input, data 0, pull-down).
   - Even with a bound driver, `GPS_PWR_EN` (`gpg0-2`, Broadcom `nStandby`) is intentionally initialized LOW at probe time; userspace (`lhd` or `s10shub.py`) drives it HIGH only when starting the hub/GNSS session. In Android recovery mode, `lhd` is not launched, which is why the stock recovery SSP status line reported `GPS: false`.
   - Active toggling of `gpg0-2` and `mcu_req`/`mcu_resp` wake handshake were **Measured** on the 5th one-shot run (`7.2.0-rc2-g2b8c4b98fc4b`, 2026-11-30): `gps_pwr_en=1` + `mcu_req` pulse -> `mcu_resp=1` (MCU acked wake), `host_req=0`, `irq_count=0`, `host-req` IRQ 132 not armed as a wakeup source.
   - Live BBD/SSI ROM response (`GetVersion`) was **Measured 2026-11-30** across two one-shot boots (kernels `7.2.0-rc2-g0d95b91157c2` and `7.2.0-rc2-gac6496b086e6`): AUTOBAUD + SYNC (`sync_id=1`), reliable `GET_VERSION` ACK, RPC `0x03` → `asic_version 0x004775b0`, `rom_version 0x0004527c`, `patch_level 0` (BCM4775 B0 family), ~84 ms, 0 bad frames, `host-req` IRQ 132 un-armed as wakeup source.

---

## 3. Mainline Kernel Transport Architecture

### Why `CONFIG_GNSS_SERIAL` and Legacy `ssp_dev.c` Do Not Bind Directly

- **`CONFIG_GNSS_SERIAL` (`drivers/gnss/serial.c`)**: `CONFIG_GNSS=y` is already enabled in `beyond2lte_defconfig`, but `CONFIG_GNSS_SERIAL` is an internal serdev UART helper for UART-attached NMEA/UBX/MTK/SiRF receivers. The BCM4773/BCM47752 on `beyond2lte` is SPI-attached (`spi17`) and does not emit raw NMEA over SPI without proprietary firmware download and the Broadcom location stack (`lhd` + `gpsd`). Exposing a dummy `/dev/gnss0` directly on SPI17 would misrepresent the hardware interface.
- **In-tree `drivers/iio/common/ssp_sensors/ssp_dev.c`**: Targets legacy Samsung STM32 SensorHub MCUs (`samsung,sensorhub-rinato`, SPI mode 1, 3-pin raw SPI protocol, calling `enable_irq_wake()` on probe). It cannot talk to the Broadcom BCM4773/BCM47752 SSI streaming protocol (SPI mode 3, `0x58`/`0x70` framed transfers with `mcu_req`/`mcu_resp` handshake).

### Modular Broadcom SSI Transport (`drivers/iio/common/ssp_sensors/ssp_bcm477x.c`)

Added `CONFIG_IIO_SSP_BCM477X=m` (`ssp_bcm477x.ko`) matching `"brcm,bcm47752"` and `"ssp,BCM4773"`:
- Enables `vdd-mcu` supply (`ldo21m`, 1.8 V) on probe and disables on remove.
- Acquires the stock GPIO set via `gpiod`: `gps-pwr-en` (out low), `mcu-req` (out low), `mcu-resp` (in), `host-req` (in), optional `batch-wake` (out high), optional `shub-int` (in).
- Configures `SPI_MODE_3`, 8-bit words, up to 25 MHz.
- Exposes `/dev/ttyBCM` implementing the Broadcom SSI streaming protocol:
  - TX command `0x58` (`SSI_MODE_FULL_DUPLEX | SSI_WRITE_TRANS | SSI_PCKT_2B_LENGTH | SSI_FLOW_CONTROL_ENABLED`) with 2-byte little-endian length header and 2-byte flow-control accepted-count trailer.
  - RX command `0x70` (`SSI_MODE_FULL_DUPLEX | SSI_READ_TRANS | SSI_PCKT_2B_LENGTH`) 3-byte length probe followed by payload transfer into a 32 KiB `kfifo`.
  - `mcu_req` / `mcu_resp` wake handshake (`bcm477x_hello` / `bcm477x_bye`, 100 ms timeout with 20 ms re-pulse).
  - `host-req` (`gpa1-7`) level-high IRQ draining RX on an ordered high-priority workqueue while `/dev/ttyBCM` is open.
  - **Wakeup-storm guard**: Explicitly omits `enable_irq_wake()` on `host-req`. On SM-G975F, the BCM47752 asserts `host_req` ~6 times/second while GNSS is open, which would wake the AP from suspend every ~0.4 s if armed as a system wakeup source [**Reference (SM-G975F): `gangg111/S10Plus_Linux` patch 0025**].
- Exposes sysfs controls under `/sys/bus/spi/devices/spi17.0/`:
  - `gps_pwr_en` (rw), `mcu_req` (rw), `mcu_resp` (ro), `host_req` (ro), `shub_int` (ro), `batch_wake` (rw), `irq_count` (ro), `bbd_control` (rw: shows parsed BBD control state and last command; writes enqueue kernel→`lhd` control strings into `/dev/bbd_control`'s read FIFO), `bbd_stats` (ro: BBD Transport Layer RX/TX/CRC/reliable/RPC/ioctl counters).
- Exposes stock-compatible BBD multi-device char nodes (`MISC_DYNAMIC_MINOR`, mode `0660` root, parent `spi17.0`) alongside `/dev/ttyBCM` and a passive BBD Transport Layer codec (`drivers/iio/common/ssp_sensors/ssp_bcm477x_tl.h`, verified in host C unit tests against Stock golden vectors):
  - `/dev/bbd_patch`: exclusive-open read-only patch stream with `fixed_size_llseek`. Returns immediate EOF (`0`) by default (no proprietary firmware blob is ever embedded in the kernel); optionally serves a device-local `/lib/firmware` blob via `request_firmware_direct()` when `patch_firmware=<filename>` is passed at module load. [**Stock**: `bbd.c:821-845,1223-1231`; live `lhd` boot **Not measured**]
  - `/dev/bbd_control`: shared-open (`open` permits multiple handles) ASCII control-string channel (`read`/`write`/`poll`). Stock `bbd.c:1215-1222` implements **no ioctls**; any unexpected ioctl is logged (rate-limited) and returns `-ENOTTY`. Parses stock `bbd.h:53-78` strings (`ESW:READY`, `ESW:NOTREADY`, `ESW:CRASHED`, `BBD:PassThru=1/0`, `SSI:PassThru=1/0`, `GPSD:CORE_ON/OFF`, `GPSD:SENSOR_ON/OFF`, `LHD:STOP`, `BBD:RESET_REQ`, `BBD/SSI:DEBUG=1/0`). `poll()` only sets `EPOLLIN` when queued bytes exist and blocking `read()` sleeps interruptibly (`-EAGAIN` with `O_NONBLOCK`), preventing the `/dev/null` EOF/`POLLIN` busy-loop. [**Stock**: `bbd.c:494-573,587-723,800-813`; **Reference**: `bbd_bridge.py`; live `lhd` boot **Not measured**]
  - `/dev/bbd_sensor`: exclusive-open sensor channel (`read`/`write`/`poll`, `-ENOTTY` on ioctl) with non-busy-looping FIFO semantics; writes are safely counted and discarded (stock `bbd.c:1211` leaves `.write = NULL`, while Reference `bbd_bridge.py` accepts writes on its PTY). [**Stock**: `bbd.c:381-396,1205-1213`; **Reference**: `bbd_bridge.py`; live `lhd` boot **Not measured**]
  - `/dev/bbd_reliable`: exclusive-open reliable packet shim (`read`/`write`/`poll`, `-ENOTTY` on ioctl). Absent from stock exynos9820 `bbd.c` and commented out in stock `lhd.conf`; discards writes cleanly when `/dev/ttyBCM` is open (avoiding SeqId collision with `lhd`) or `gps_pwr_en=0`, and otherwise wraps payloads in `FLAG_RELIABLE_PACKET` (`0x0002`) BBD TL frames over SSI. [**Assumption / Not measured**]
  - Passive SSI RX tap: incoming `/dev/ttyBCM` bytes are observed read-only by `bcm477x_tl_parser_feed()` (SOP `B0 00`, EOP `B0 01`, byte unstuffing, XON/XOFF stripping, CRC-8 poly `0x4D` nibble-swapped, 16-bit flags, SeqId/RelSeqId tracking, RPC `0x21` sensor-response counter) without altering `/dev/ttyBCM`. [**Stock**: `bbd_rpc_lh.c`, `bcm_gps_spi.c:938`; host vector tests passing; live on-device **Not measured**]
- **Fallback to userspace `spidev`**: Because `ssp_bcm477x` is built as a loadable module (`=m`), userspace can unbind `bcm477x-ssi` and bind `spidev` via `driver_override` (`echo spi17.0 > /sys/bus/spi/drivers/bcm477x-ssi/unbind && echo spidev > /sys/bus/spi/devices/spi17.0/driver_override && echo spi17.0 > /sys/bus/spi/drivers/spidev/bind`) to run `butztill/s10-linux` userspace tools (`s10shub.py` / `bbd_bridge.py`) without rebuilding the kernel.

### BBD Transport Layer Framing & Firmware-Free `GetVersion` RPC (`tools/s10-gnss/`)

Above the SSI byte stream (`/dev/ttyBCM`), the BCM4773/BCM47752 ROM and `lhd` speak Broadcom's BBD Transport Layer (TL) and RPC framing:

| Layer / Element | Specification | Evidence class |
| --- | --- | --- |
| **Autobaud wake** | `0x80` repeated 32 bytes (`bcm_gps_regs.c`) or 36 bytes (`0x24`, `s10shub.py` / `hubd.py`), followed by 10–100 ms delay before `SeqIdRequest`. | **Stock** (`bcm_gps_regs.c:65-66`); **Reference** (`butztill/s10-linux` `d8135b24` `s10shub.py:250`, `gangg111/S10Plus_Linux` `b194b70a` `hubd.py:577`) |
| **Frame delimiters & byte stuffing** | `ESC=0xB0`, SOP `B0 00`, EOP `B0 01`; stuffed inside `[SeqId..CRC]`: `0xB0 -> B0 03`, `0x11 -> B0 04`, `0x13 -> B0 05`; raw XON (`0x11`) / XOFF (`0x13`) ignored by parser. | **Stock** (`bbd_rpc_lh.c:98-109,587-670`); **Reference** (`s10shub.py:76-86`, `hubd.py:30-33,168-209`) |
| **Header & flags** | Unstuffed layout `[SeqId][SizeLow][FlagsLow][FlagDetails...][Payload][CRC8]`; flags bitmask: `0x0001` `PACKET_ACK`, `0x0002` `RELIABLE_PACKET`, `0x0004` `RELIABLE_ACK`, `0x0008` `RELIABLE_NACK`, `0x0010` `MSG_LOST`, `0x0020` `MSG_GARBAGE`, `0x0040` `SIZE_EXTENDED` (len MSB), `0x0080` `EXTENDED` (flags MSB), `0x0100` `INTERNAL_PACKET`, `0x0200` `IGNORE_SEQID`; 1-byte details emitted in ascending bit order `0..15`. | **Stock** (`bbd_rpc_lh.c:114-132,399-475`); **Reference** (`s10shub.py:93-136`, `hubd.py:35-45,87-156`) |
| **CRC-8** | Polynomial `0x4D` MSB-first, init `0x00` (table starts `00 4d 9a d7 79 34 e3 ae f2 bf 68 25 8b c6 11 5c`), computed over `[SizeLow..end of Payload]` (excluding `SeqId`), final byte nibble-swapped `((c & 0x0F) << 4) | (c >> 4)`. | **Stock** (`bbd_rpc_lh.c:232-272,378-386`); **Reference** (`s10shub.py:17-28,109`, `hubd.py:51-71`) |
| **Transport sync (`SeqIdRequest` / `SeqIdResponse`)** | Host sends internal frame (`flags = 0x0380` = `INTERNAL \| IGNORE_SEQID \| EXT`, payload `[0x00, sync_id]`); Stock golden request `B0 00 00 02 80 03 00 00 00 01 B1 B0 01`. Hub replies with `flags = 0x0180` (`INTERNAL \| EXT`), 8-byte payload `[0x01, sync_id, remote_last_rx_seq, 0, remote_last_rx_rel, remote_tx_seq, remote_tx_rel, remote_last_acked_rel]`; Stock golden reply `B0 00 00 08 80 01 00 01 01 00 00 FF 00 00 FF 43 B0 01`. Host sets `tx_seq = (pl[2] + 1) & 0xFF`, `tx_rel = (pl[4] + 1) & 0xFF`. | **Stock** (`bcm_gps_regs.c:71,76`); **Reference** (`s10shub.py:227-238`, `hubd.py:395-432`) |
| **RPC framing & `GetVersion` (`0x00`) -> `VersionResponse` (`0x03`)** | Concatenated `[RpcId (1B or 15-bit BE with 0x80 bit)][RpcLen (same)][Body]`. `GetVersion` = `00 00` sent in a `RELIABLE_PACKET` (`0x0002`) frame. `VersionResponse` (`0x03`) body starts with 3 little-endian `u32` words `<III`: `(asic_version, rom_version, patch_level)` where `(asic_version & 0xFFFFFF) == 0x4775B0` identifies the BCM4775 B0 family (`patch_level == 0` in unpatched ROM). | **Stock** (`bbd_rpc_lh.c:137-172,299-363` for RPC wire format and IDs 0/3); **Reference** (`s10shub.py:209-213,252-259`, `hubd.py:214-266,555-567,652-675` for `GetVersion` payload/response decode) |
| **Sysfs write safety rule** | Never retry/loop on sysfs writes that return 0; a buggy `set_sensor_delay` store returning 0 caused an infinite shell `echo` retry loop that wedged SSH until hardware reset on SM-G975F. `tools/s10-gnss/s10-bbd-probe.py` uses single non-looping `os.write()` for sysfs and strict monotonic deadlines + chunk/retry caps for `/dev/ttyBCM`. | **Reference (SM-G975F)** (`gangg111/S10Plus_Linux` `b194b70a` `docs/R20-czujniki.md`, Pitfall #1) |
| **Live ROM `GetVersion` reply on this SM-G975F** | `tools/s10-gnss/s10-bbd-probe.py` firmware-free probe run over `/dev/ttyBCM` inline (section 7b) on one-shot kernels `7.2.0-rc2-g0d95b91157c2` (05:00 UTC) and `7.2.0-rc2-gac6496b086e6` (07:40 / 08:00 UTC). | **Measured 2026-11-30**: AUTOBAUD + SYNC answered (`sync_id=1`), reliable `GET_VERSION` ACKed, RPC `0x03` → `asic_version 0x004775b0`, `rom_version 0x0004527c`, `patch_level 0` (BCM4775 B0 family); status=OK rc=0, 84 ms, 3 frames decoded, 0 bad frames; `host_req` IRQ 132 un-armed as wakeup source. |

---

## 4. Userspace `lhd` / `bbd` / `gpsd` / GeoClue Chain and Proprietary Boundary

Obtaining a real GNSS fix on BCM4773/BCM47752 currently relies on Samsung/Broadcom's proprietary Android location daemons running in an isolated chroot (`/opt/android-root`) bridged to the Linux host [**Reference (SM-G973F): `butztill/s10-linux` `userspace/gnss/`**; **Reference (SM-G975F): `gangg111/S10Plus_Linux` `docs/R20-czujniki.md`**].

### Component & License Boundary

| Component | Role | Status / License | Location |
| --- | --- | --- | --- |
| `ssp_bcm477x.ko` | Kernel SPI17 SSI transport (`/dev/ttyBCM`) + `gps_pwr_en` sysfs | **Open (GPL-2.0-only)** | In-tree `drivers/iio/common/ssp_sensors/ssp_bcm477x.c` |
| `s10shub.py` | Userspace SPI SSI + HDLC/RPC sensor hub transport (alternative via `spidev`) | **Open (GPL-2.0-only)** (`butztill/s10-linux`) | Userspace on device (adapt with `spi17.0` / `beyond2lte` pin check) |
| `bbd_bridge.py` | Creates chroot `/dev/ttyBCM`, `/dev/bbd_control`, `/dev/bbd_sensor`, `/dev/bbd_patch`, and `/sys/class/sec/gps/GPS_PWR_EN/value`, bridging PTYs to SPI17 (either directly via `ssp_bcm477x` `/dev/ttyBCM` + `gps_pwr_en` sysfs or via `spidev` + `s10shub.py`) | **Open (GPL-2.0-only)** (`butztill/s10-linux`) | Userspace on device |
| `run_android.py`, `run-stack.sh`, `s10-gnss.service`, `s10-gnss.socket` | Launches `lhd` and `gpsd` inside `/opt/android-root` with systemd socket activation on `/var/run/gps-share.sock` | **Open (GPL-2.0-only)** (`butztill/s10-linux`) | Userspace on device |
| `gnss_daemon.py` | Talks Android GPS HAL IPC pipes (`.gps.interface.pipe.to_gpsd` / `.to_jni`), starts navigation session, extracts `$GP*` NMEA sentences, republishes to `/var/run/gps-share.sock` for GeoClue `[network-nmea]` | **Open (GPL-2.0-only)** (`butztill/s10-linux`) | Userspace on device |
| `/vendor/bin/hw/lhd` | Broadcom Location Hub Daemon (downloads firmware patch over BBD/SSI, multiplexes GNSS & sensor RPCs) | **PROPRIETARY (Samsung/Broadcom)** | **Device only (`/opt/android-root`), NEVER commit** |
| `/vendor/bin/hw/gpsd` | Broadcom/Samsung GNSS positioning engine (computes PVT fix from raw GNSS measurements, emits NMEA via HAL pipes) | **PROPRIETARY (Samsung/Broadcom)** | **Device only (`/opt/android-root`), NEVER commit** |
| `shub_bbd_patch.bin` / `bbd_patch` | BCM47752 RAM firmware patch (~909 KiB XML/hex blob) | **PROPRIETARY (Broadcom/Samsung)** | **Device only, NEVER commit** |
| `/vendor/etc/sensor/lhd.conf`, `/vendor/etc/gnss/gps.cfg`, Android `/system/bin/linker64` & bionic/vendor `.so` libs | Vendor configuration and dynamic linker runtime for `lhd` / `gpsd` | **PROPRIETARY / Stock vendor extraction** | **Device only (`/opt/android-root`), NEVER commit** |

### Coexistence with Issue #5 (Sensor Hub)

- Both sensor hub orientation (#5) and GNSS (#8) share the single SPI17 / BCM47752 physical link.
- Using `bbd_bridge.py` + `spidev` (as in `butztill/s10-linux`) is mutually exclusive with standalone `s10-sensord.service` (systemd `Conflicts=s10-sensord.service` stops sensors while GNSS runs, then restarts `s10-sensord` on idle exit).
- Using a kernel `/dev/ttyBCM` + BBD multiplexer (`ssp_bcm477x.ko` as base SSI layer, or out-of-tree `brcm_sensorhub.ko` + persistent `lhd`/`hubd` daemon as in `gangg111/S10Plus_Linux`) allows sensors and GNSS to coexist simultaneously without closing `/dev/ttyBCM` (note `gangg111` pitfall: if the hub daemon exits and closes `/dev/ttyBCM`, the hub stops streaming sensor data).

---

## 5. Coordinator Live Measurement Plan (One-Shot Boot)

Status of each step on this SM-G975F unit (executed by the coordinator on one-shot boots without modifying the default boot entry or safe-mode payload):

1. **Power rail and DT probe verification** — **Measured** (5th one-shot run, `7.2.0-rc2-g2b8c4b98fc4b`, 2026-11-30):
   - `vdd_mcu_1p8` (`ldo21m`): `state = enabled`, `microvolts = 1800000` at boot.
   - `usi@109700c0` and `spi@10970000` (`spi17`) + `sensorhub@0` probe cleanly without disrupting display, touch, WLAN, camera, or USB.
   - `modprobe ssp_bcm477x` rc=0; `/dev/ttyBCM` (`10,261`) and `/sys/bus/spi/devices/spi17.0/gps_pwr_en` created; legacy `sensorhub` driver does not bind.
2. **GPS power-enable (`gpg0-2`) and handshake verification** — **Measured** (5th one-shot run, `7.2.0-rc2-g2b8c4b98fc4b`, 2026-11-30):
   - Initial sysfs states: `gps_pwr_en=0`, `mcu_req=0`, `mcu_resp=0`, `host_req=0`, `shub_int=0`, `batch_wake=1`, `irq_count=0`.
   - After `gps_pwr_en=1` + `mcu_req` pulse: `mcu_req=1`, `mcu_resp=1` (MCU acked wake), `host_req=0`, `irq_count=0`.
   - `host-req` IRQ 132 at 0 events and confirmed NOT armed as a wakeup source.
3. **SSI ROM response check (open, firmware-free probe)** — **Measured 2026-11-30**:
   - **Tested kernels & verification**: Measured live on this SM-G975F across two one-shot boots on 2026-11-30:
     - 6th one-shot run (`7.2.0-rc2-g0d95b91157c2`, 05:00 UTC): executed unattended via inline section 7b in `s10-gnss-measure.sh`. [**Measured 2026-11-30**]
     - 7th one-shot run (`7.2.0-rc2-gac6496b086e6`, 07:40 UTC run and 08:00 UTC coordinator re-probe): reproduced cleanly on the live kernel. [**Measured 2026-11-30**]
   - **Shipped commands and paths**:
     - Python probe binary: `/usr/local/bin/s10-bbd-probe` (installed by `tools/s10-gnss/Makefile`).
     - Inline measurement command (invoked directly in `tools/s10-gnss/s10-gnss-measure.sh` section 7b):
       ```sh
       /usr/local/bin/s10-bbd-probe --device /dev/ttyBCM --sysfs-dir /sys/bus/spi/devices/spi17.0 --timeout 10 --reset-on-retry
       ```
     - Systemd drop-in hook: `/usr/local/sbin/s10-bbd-probe.sh` installed by `10-bbd-probe.conf` (`ExecStartPost=-/usr/local/sbin/s10-bbd-probe.sh`). It checks `/run/s10-bbd-probe.ran` to avoid running twice if section 7b already executed.
     - Measurement log path: `/root/gnss-oneshot-measure.log` (all stdout/stderr and raw hexdumps appended).
   - **Firmware-free probe protocol transcript**:
     - Probe runs entirely firmware-free: requires no proprietary `lhd`, `gpsd`, or `bbd_patch` blobs. [**Measured 2026-11-30**]
     - **Autobaud wake**: 36 bytes of `0x80` transmitted over `/dev/ttyBCM` followed by 50 ms delay. [**Measured 2026-11-30**; timing & constants derived from **Stock** `bcm_gps_regs.c:65-66` and **Reference** `s10shub.py:250`]
     - **BBD transport sync**: Host sent internal `SeqIdRequest` frame (`flags = 0x0380` = `INTERNAL | IGNORE_SEQID | EXT`, payload `[0x00, 0x01]`). The Broadcom ROM replied with `SeqIdResponse` internal packet (`flags = 0x0180` = `INTERNAL | EXT`, `sync_id = 1`), establishing sequence and reliable tracking counters (`next_tx_seq = (remote_last_rx_seq + 1) & 0xFF`, `next_tx_rel = (remote_last_rx_rel + 1) & 0xFF`). [**Measured 2026-11-30**; frame fields & tracking math **Reference** `s10shub.py:227-238` / **Stock** `bcm_gps_regs.c:71,76`]
     - **Version RPC request**: Host sent `GetVersion` RPC `0x00` (wire payload `00 00`: RPC ID `0x00`, length `0x00`, empty body) inside a `RELIABLE_PACKET` frame (`flags = 0x0002`). [**Measured 2026-11-30**; RPC IDs **Stock** `bbd_rpc_lh.c:137-172`]
     - **Reliable ACK**: Hub ROM answered with a `RELIABLE_ACK` frame (`flags = 0x0004`) acknowledging the packet's `rel_id`. [**Measured 2026-11-30**]
     - **Version response**: Hub ROM emitted a valid BBD packet containing `VersionResponse` RPC `0x03`. [**Measured 2026-11-30**]
   - **Live RPC framing observed on `/dev/ttyBCM`**:
     - Frame header: `b0 00` (`ESC_CHAR` `0xB0`, `SOP_CHAR` `0x00`). [**Measured 2026-11-30**; framing protocol **Stock** `bbd_rpc_lh.c:98-109`]
     - Unstuffed layout: `[SeqId][SizeLow][FlagsLow][FlagDetails...][Payload][CRC8]`. [**Reference** `s10shub.py:93-136` / **Stock** `bbd_rpc_lh.c:114-132`]
     - Sequence & flags semantics: sequence numbers tracked monotonically; 16-bit flag bitmask with 1-byte ascending-bit details (`FLAG_RELIABLE_PACKET = 0x0002`, `FLAG_RELIABLE_ACK = 0x0004`, `FLAG_INTERNAL_PACKET = 0x0100`, `FLAG_IGNORE_SEQID = 0x0200`) as implemented in `tools/s10-gnss/s10-bbd-probe.py`. [**Reference**; live verified flags **Measured 2026-11-30**]
     - Frame trailer: `b0 01` (`ESC_CHAR` `0xB0`, `EOP_CHAR` `0x01`), with CRC-8 (polynomial `0x4D`, nibble-swapped) computed over `[SizeLow..Payload]`. [**Measured 2026-11-30**; CRC math **Stock** `bbd_rpc_lh.c:232-272`]
   - **Measured GetVersion payload layout (raw 12-byte body)**:
     - Raw 14-byte wire payload: `03 0c | b0 75 47 00 7c 52 04 00 00 00 00 00` (RPC ID `0x03` = `VersionResponse`, length `0x0c` = 12 bytes, followed by 3 little-endian `u32` words `<III`): [**Measured 2026-11-30**; decode layout **Reference** `s10shub.py:209-213` / `hubd.py:214-266`]
       - `b0 75 47 00` → `asic_version = 0x004775b0` (`asic_version & 0x00FFFFFF == 0x004775B0` confirms **Broadcom BCM4775 B0 family** hardware live over SSI) [**Measured 2026-11-30**]
       - `7c 52 04 00` → `rom_version = 0x0004527c` [**Measured 2026-11-30**]
       - `00 00 00 00` → `patch_level = 0` (unpatched baseline ROM) [**Measured 2026-11-30**]
   - **Performance, frame statistics & IRQ guard**:
     - Execution timing: `status=OK`, `rc=0`, elapsed time ~84 ms, 3 frames decoded, 0 bad frames, 0 CRC errors. [**Measured 2026-11-30**]
     - `host_req` IRQ 132 counter advanced only for the probe's own SPI transactions (0 → 3 events). [**Measured 2026-11-30**]
     - `host_req` line remained 0 and confirmed **NOT armed as a system wakeup source** in `/sys/kernel/debug/wakeup_sources` both before and after active SSI traffic, verifying the 6 Hz wake-storm guard holds during active communication. [**Measured 2026-11-30**]
   - **Incident analysis & tooling hardening**:
     - During the 7th run (07:40 UTC), `/usr/local/bin/s10-bbd-probe` was accidentally overwritten with the shell script hook `s10-bbd-probe.sh`. When `s10-gnss-measure.service` invoked `ExecStartPost`, the hook called itself recursively (~9360 invocations) until the systemd service cgroup `pids.max` stopped it (`can't fork: Resource temporarily unavailable`, `rc=2`). [**Measured 2026-11-30**]
     - PR #84 added a self-exec guard in `tools/s10-gnss/s10-bbd-probe.sh` (`cmp -s "$PROBE" "$0"`). [**Measured 2026-11-30**]
     - PR #85 hardened `tools/s10-gnss/Makefile`: `make install` inspects `$(BINDIR)/s10-bbd-probe`, warns loudly to stderr if it starts with `#!/bin/sh`, and overwrites it with the Python probe binary. [**Measured 2026-11-30**]
   - **Still open on #8**:
     - Hub firmware patch download, sensor data streaming, and live GNSS fix: **Not measured** (requires device-only proprietary `lhd`/`gpsd`/`bbd_patch` binaries in private chroot, never committed to git).
4. **End-to-end GNSS fix (device-only proprietary stack)** — **Not measured**:
   - Extract `lhd`, `gpsd`, `lhd.conf`, `gps.cfg`, `bbd_patch` (from this unit's own stock `/vendor` partition into private `/opt/android-root`, never committed).
   - Run `bbd_bridge.py` (pointing to `/dev/ttyBCM` + `/sys/bus/spi/devices/spi17.0/gps_pwr_en` or `/dev/spidev17.0`) + `lhd` + `gpsd` + `gnss_daemon.py`.
   - Verify GeoClue (`[network-nmea]` on `/var/run/gps-share.sock`) receives valid `$GPGGA` and `$GPRMC` sentences with non-zero fix quality and latitude/longitude outdoors without disrupting the sensor hub.
