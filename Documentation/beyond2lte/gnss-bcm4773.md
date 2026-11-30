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
  - On mainline Linux, the bootloader leaves LDO21M disabled, causing the hub to stay completely silent until `ldo21m` is declared and enabled via ACPM. [**Reference (SM-G975F & SM-G973F)**; on this unit: **Not measured**]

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
   - Active toggling of `gpg0-2` and live SPI17 response on this SM-G975F under mainline Linux remain **Not measured** until the coordinator runs a one-shot boot.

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
  - `gps_pwr_en` (rw), `mcu_req` (rw), `mcu_resp` (ro), `host_req` (ro), `shub_int` (ro), `batch_wake` (rw), `irq_count` (ro).
- **Fallback to userspace `spidev`**: Because `ssp_bcm477x` is built as a loadable module (`=m`), userspace can unbind `bcm477x-ssi` and bind `spidev` via `driver_override` (`echo spi17.0 > /sys/bus/spi/drivers/bcm477x-ssi/unbind && echo spidev > /sys/bus/spi/devices/spi17.0/driver_override && echo spi17.0 > /sys/bus/spi/drivers/spidev/bind`) to run `butztill/s10-linux` userspace tools (`s10shub.py` / `bbd_bridge.py`) without rebuilding the kernel.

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

All steps below are **Not measured** on this SM-G975F unit and must be executed by the coordinator on a one-shot boot of this branch (never modifying default boot entry or safe-mode payload):

1. **Power rail and DT probe verification**:
   - Check `/sys/class/regulator/` for `vdd_mcu_1p8` (`ldo21m`): confirm `state = enabled`, `microvolts = 1800000`.
   - Check `dmesg | grep -E "10970000|bcm477x|spi17"`: confirm `usi@109700c0` and `spi@10970000` probe cleanly as `spi17` without disrupting `spi2`, `i2c0..2`, display, touch, WLAN, or USB.
   - Load `modprobe ssp_bcm477x` and confirm `/dev/ttyBCM` and `/sys/bus/spi/devices/spi17.0/gps_pwr_en` exist.
2. **GPS power-enable (`gpg0-2`) and handshake verification**:
   - Read initial sysfs states: `gps_pwr_en=0`, `mcu_req=0`, `mcu_resp=0`, `host_req=0`.
   - Set `echo 1 > /sys/bus/spi/devices/spi17.0/gps_pwr_en`, wait 300 ms, then test `echo 1 > /sys/bus/spi/devices/spi17.0/mcu_req` and read `mcu_resp` (expect `1` when ROM wakes) and targeted debugfs read of `gpg0-2` (expect `CON=1, DAT=1`).
   - Confirm `host_req` IRQ is NOT listed as a wakeup source (`/sys/kernel/debug/wakeup_sources` or `cat /proc/interrupts`).
3. **SSI ROM response check (open, firmware-free)**:
   - Either open `/dev/ttyBCM` (or unbind `bcm477x-ssi` and bind `spidev` to `spi17.0`) and send the BBD transport sync + `GetVersion` RPC (`0x00`) to confirm live ROM ASIC ID response over SPI17.
4. **End-to-end GNSS fix (device-only proprietary stack)**:
   - Extract `lhd`, `gpsd`, `lhd.conf`, `gps.cfg`, `bbd_patch` (from this unit's own stock `/vendor` partition into private `/opt/android-root`, never committed).
   - Run `bbd_bridge.py` (pointing to `/dev/ttyBCM` + `/sys/bus/spi/devices/spi17.0/gps_pwr_en` or `/dev/spidev17.0`) + `lhd` + `gpsd` + `gnss_daemon.py`.
   - Verify GeoClue (`[network-nmea]` on `/var/run/gps-share.sock`) receives valid `$GPGGA` and `$GPRMC` sentences with non-zero fix quality and latitude/longitude outdoors without disrupting the sensor hub.
