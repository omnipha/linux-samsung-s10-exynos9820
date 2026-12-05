# Galaxy S10+ (`beyond2lte`) Exynos ChipID Controller (`/sys/devices/soc0`) (Issue #277)

This note documents enabling the `chipid@10000000` DT node and `EXYNOS9820`
(`0xE9820000`) SoC ID mapping in `exynos-chipid` on `beyond2lte` (issue `#277`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`Documentation/devicetree/bindings/hwinfo/samsung,exynos-chipid.yaml`**:
  - Added `samsung,exynos9820-chipid` to the compatible enum.
- **`drivers/soc/samsung/exynos-chipid.c` (`CONFIG_EXYNOS_CHIPID=y`)**:
  - Added `{ "EXYNOS9820", 0xE9820000 }` to `soc_ids[]`.
- **`arch/arm64/boot/dts/exynos/exynos9820.dtsi`**:
  - Enabled `chipid@10000000` (removed `#if 0`) with `compatible = "samsung,exynos9820-chipid", "samsung,exynos850-chipid"` and `reg = <0x10000000 0x100>`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-gfb6637885ca3`) (`measured`)

Booted cleanly on `7.2.0-rc2-gfb6637885ca3` (`tainted = 4100`, `0` Oops/BUG/panic/abort/WARNING
in `dmesg`, `/sys/fs/pstore` empty):

- **Driver probe & `/sys/devices/soc0`**:
  - `/sys/bus/platform/drivers/exynos-chipid/10000000.chipid` bound (`module/exynos_chipid`).
  - `/sys/devices/soc0/family`: `Samsung Exynos`
  - `/sys/devices/soc0/machine`: `Samsung Galaxy S10+ (SM-G975F)`
  - `/sys/devices/soc0/revision`: `11`
  - `/sys/devices/soc0/soc_id`: `EXYNOS9820`
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `2/2` (`0%` packet loss, `2.607 ms` avg).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `201` frames in `3.00s` (`67.0 fps`).
  - Bluetooth (`s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded.
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`; `s2dos05-vdd1` `1600000 uV enabled`, `s2dos05-vdd2` `1800000 uV enabled`, `s2dos05-vdd5` `3000000 uV enabled`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=25313`; `sx9330` `in_proximity0_raw=0`, `in_proximity1_raw=199`; `GPIO Hall Effect Sensor` present.
  - Watchdog: `/dev/watchdog0`, `state=active`, `timeout=60`.
  - Hardware TRNG (`/dev/hwrng`): `dd if=/dev/hwrng of=/dev/null bs=4096 count=4` copied `16384` bytes (`87.3KB/s`).
  - Audio capture (no output): `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.
  - Camera & OIS: `s5k2l4-capture-onboot` succeeded (`frame_bytes=6096384`, `frame_mean_10bit=64.141`, `capture rc=0`); `4-0051` (`s10-ois-mcu`) `hw=CDA1 fw=MA1M`.
  - Wireless charger: `/sys/class/power_supply/wireless` (`IDT/Renesas` `IDT P9320`, `online=0`).
