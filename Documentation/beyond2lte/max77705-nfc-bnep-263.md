# Galaxy S10+ (`beyond2lte`) MAX77705 MFD/USB Type, Cold-Boot NFC `DEV_UP`, and Bluetooth BNEP (Issues #263, #6)

This note documents the fixes and on-device verification for issue `#263`
(cleaning up `max77705` MFD/charger warnings and enabling Bluetooth BNEP) and
the cold-boot `s3fwrn5` first-attempt `DEV_UP` fix for `#6`.

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`drivers/mfd/max77705.c`**:
  - Removed the dead `"max77705-charger"` platform cell (`max77705-charger`
    binds as a standalone I2C client at `0x69`).
  - Guarded registration of the optional `"max77705-rgb"` cell with
    `of_get_compatible_child(dev->of_node, "maxim,max77705-rgb")` so boards
    without an RGB LED node (such as `beyond2lte`) do not emit
    `Failed to locate of_node [id: -1]`.
- **`drivers/power/supply/max77705_charger.c`**:
  - Added `POWER_SUPPLY_PROP_USB_TYPE` and `.usb_types`
    (`UNKNOWN | C | PD`), reading `POWER_SUPPLY_PROP_USB_TYPE` from
    `max77705-usbc` when online (falling back to `POWER_SUPPLY_USB_TYPE_C`,
    and reporting `POWER_SUPPLY_USB_TYPE_UNKNOWN` when offline).
- **`drivers/nfc/s3fwrn5/i2c.c` & `drivers/nfc/s3fwrn5/phy_common.c`**:
  - Retry `-ENXIO` alongside `-EREMOTEIO` in `s3fwrn5_i2c_write()` (Exynos
    HSI2C reports `-ENXIO` on NACK when the chip is in standby).
  - Extended post-reset cold-boot settle delay in `s3fwrn5_phy_power_ctrl()`
    to `msleep(100)` before the first NCI reset.
- **`arch/arm64/configs/beyond2lte_defconfig`**:
  - Enabled `CONFIG_BT_BNEP=m`, `CONFIG_BT_BNEP_MC_FILTER=y`, and
    `CONFIG_BT_BNEP_PROTO_FILTER=y`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-g84472dbfe9bb`) (`measured`)

Booted cleanly on `7.2.0-rc2-g84472dbfe9bb` (`tainted = 4100`, `0` Oops/BUG/WARNING
in `dmesg`, `/sys/fs/pstore` empty):

- **MAX77705 MFD & `usb_type`**:
  - `0` `Failed to locate of_node` lines in `dmesg`.
  - `/sys/class/power_supply/max77705-charger/usb_type`: `Unknown C [PD]`.
  - `/sys/class/power_supply/max77705-charger/uevent`:
    `POWER_SUPPLY_USB_TYPE=Unknown C [PD]`.
  - `journalctl -b 0 -u upower`: `0` `without usb_type property` warnings;
    `upower -d` reports `max77705_usbc` (`online: yes`) and
    `max77705_charger` (`online: yes`).
- **Bluetooth BNEP**:
  - `journalctl -b 0 -u bluetooth`: `0` `kernel lacks bnep-protocol support`
    warnings (`Bluetooth daemon 5.87`).
  - `lsmod | grep bnep`: `bnep 28672 2` (loaded automatically).
- **Cold-boot first-attempt NFC `DEV_UP` (`#6`)**:
  - On the very first NFC invocation after cold boot,
    `sudo python3 tools/s10-nfc/s10-nfc-trigger.py --oneshot` succeeded with
    `EXIT=0` (`NFC_CMD_DEV_UP succeeded on nfc0`, `NFC_CMD_START_POLL succeeded
    on nfc0`, `dmesg`: `nfc nfc0: rfreg configuration update:
    sec_s3fwrn5_rfreg.bin`), with `0` `-110 (ETIMEDOUT)` errors, followed by
    `--down` (`NFC_CMD_DEV_DOWN succeeded on nfc0`).
- **Companion checks on the same boot**:
  - `wlan0`: `UP` (`LOWER_UP`), default gateway ping `2/2` (`0%` packet loss).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `205` frames in
    `3.00s` (`68.3 fps`).
  - Bluetooth (`s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`,
    `exit_code=0`.
  - Camera (`s5k2l4-capture-onboot`): `2016x1512` raw capture `rc=0`
    (`mean 64.050`).
  - Display & PMIC: `card1-DSI-1` `connected`/`enabled`; `s2dos05-vdd1`
    `1600000 uV`, `s2dos05-vdd2` `1800000 uV`, `s2dos05-vdd5` `3000000 uV`.
  - IIO sensors: `max86915` (`iio:device1`) `in_intensity_ir_raw = 13979`;
    `sx9330` (`iio:device8`) `in_proximity0_raw = 0`, `in_proximity1_raw = 3286`.
  - Hall sensors (`/dev/input/event2`): `GPIO Hall Effect Sensor`.
  - ALSA cards: `S10` (`s10-abox`), `S10Mic` (`s10-mic`).
  - `clkout1`: `26000000 Hz`, `clk_enable_count = 1`.
  - Watchdog: `/dev/watchdog0` (`S3C2410 Watchdog`), `state = active`,
    `timeout = 60`.

### Not Measured
- Physical NFC tag read/detect over RF (requires physical NFC tag; `#6` remains
  open for physical tag verification).
- Bluetooth PAN data transfer over `bnep0` with a peer device.
