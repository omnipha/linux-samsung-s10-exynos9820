# Galaxy S10+ (`beyond2lte`) `max17042_battery` `cycle_count` Scaling (Issue #286)

This note documents scaling `MAX17042_Cycles` (`0x17`) from `1%`-of-cycle units
to integer full cycles in `drivers/power/supply/max17042_battery.c` so
`/sys/class/power_supply/max170xx_battery/cycle_count` and `upower` report true
battery charge cycles on `beyond2lte` (`maxim,max77705-battery`, issue `#286`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Change (`in-tree`)

- **`drivers/power/supply/max17042_battery.c`**:
  - In `max17042_get_property()` (`POWER_SUPPLY_PROP_CYCLE_COUNT`), divide the
    raw `MAX17042_Cycles` (`0x17`) register value by `100` when
    `chip->chip_type != MAXIM_DEVICE_TYPE_MAX77759`.
  - MAX17042/MAX17047/MAX17050/MAX17055 (and MAX77705) report `Cycles` (`0x17`)
    in `1%`-of-cycle units (`0..65535%` = `0..655.35` cycles), whereas
    `Documentation/ABI/testing/sysfs-class-power` defines `cycle_count` in
    integer full cycles. `MAX77759` is left untouched.

---

## 2. Verification (`mb007`, `7.2.0-rc2-ga9e8b30c0adf`) (`measured`)

Booted cleanly on `7.2.0-rc2-ga9e8b30c0adf` (`tainted=4100`, `0` Oops/BUG/WARNING/panic in `dmesg` / `journalctl -k -b 0`, `/sys/fs/pstore` empty):

- **`/sys/class/power_supply/max170xx_battery` & `upower -d`**:
  - `cycle_count`: `586` (previously `58672` raw `1%` units; `POWER_SUPPLY_CYCLE_COUNT=586` in `uevent`).
  - `upower -d` (`battery_max170xx_battery`): `charge-cycles: 586`, `state: fully-charged`, `percentage: 99%`, `energy: 13.1655 Wh`, `energy-full: 13.1655 Wh`, `energy-full-design: 13.2593 Wh`, `capacity: 99.2926%`.
  - Other `max170xx_battery` attributes: `status=Full`, `health=Good`, `present=1`, `technology=Li-ion`, `capacity=99`, `charge_full=3783000`, `charge_full_design=3958000`, `charge_now=3930000`, `voltage_now=4337343`, `temp=295` (`29.5 °C`).
- **Other `power_supply` nodes**:
  - `max77705-charger`: `type=USB`, `status=Full`, `health=Good`, `present=1`, `online=1`, `usb_type=Unknown C [PD]`, `constant_charge_current=2850000`, `constant_charge_voltage=4350000`, `input_current_limit=1650000`.
  - `max77705-usbc`: `type=USB`, `online=1`, `usb_type=C [PD]`, `voltage_now=9000000`, `current_max=3000000`.
  - `wireless`: `type=Wireless`, `model_name=IDT P9320`, `manufacturer=IDT/Renesas`, `present=0`, `online=0`, `voltage_now=0`, `current_now=0`.
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `4/4` (`0%` packet loss, `3.001 ms` avg).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `201` frames in `3.00s` (`66.9 fps`).
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - NFC (`sudo python3 tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded (`nfc0`).
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`; `s2dos05-vdd1` `1600000 uV enabled`, `s2dos05-vdd2` `1800000 uV enabled`, `s2dos05-vdd5` `3000000 uV enabled`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=22350`; `sx9330` `in_proximity0_raw=0`, `in_proximity1_raw=4289`; `GPIO Hall Effect Sensor` present.
  - Watchdog: `/dev/watchdog0`, `state=active`, `timeout=60` (`S3C2410 Watchdog`).
  - Hardware TRNG (`/dev/hwrng`): `dd if=/dev/hwrng of=/dev/null bs=4096 count=4` copied `16384` bytes (`90.9KB/s`).
  - `/sys/devices/soc0`: `family=Samsung Exynos`, `machine=Samsung Galaxy S10+ (SM-G975F)`, `revision=11`, `soc_id=EXYNOS9820`.
  - Audio capture (no output): `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.
  - Camera & OIS: `/usr/local/bin/s5k2l4-capture-onboot` exited `0`; `4-0051` (`s10-ois-mcu`) `hw=CDA1 fw=MA1M`.
  - Thermal zones: `12/12` zones enabled (`max170xx_battery`, `cpucl2-thermal`, `wpc-thermal`, `pa-thermal`, `cpucl1-thermal`, `cpucl0-thermal`, `g3d-thermal`, `isp-thermal`, `ap-thermal`, `usb-thermal`, `wf-thermal`, `chg-thermal`), no `wireless` thermal zone.
  - PL330 DMA (`pdma0`): `32` channels under `/sys/class/dma/`.
  - `lscpu` cacheinfo: `L1d: 384 KiB (8 instances)`, `L1i: 384 KiB (8 instances)`, `L2: 2.5 MiB (4 instances)`, `L3: 4 MiB (2 instances)`.
