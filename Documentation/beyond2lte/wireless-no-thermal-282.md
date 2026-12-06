# Galaxy S10+ (`beyond2lte`) Wireless Charger `no_thermal` Fix (Issue #282)

This note documents setting `.no_thermal = true` on `s10_mfc_psy_desc` in
`drivers/power/supply/s10-mfc-charger.c` so `power_supply_core` does not
register a broken `thermal_zone` for the unpowered IDT P9320 transceiver in
standby (issue `#282`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Change (`in-tree`)

- **`drivers/power/supply/s10-mfc-charger.c`**:
  - Added `.no_thermal = true` to `s10_mfc_psy_desc` (`name = "wireless"`, `type = POWER_SUPPLY_TYPE_WIRELESS`).
  - Previously, when no Qi pad was present (`wpc_det=0`) and `tx_enable=0`, `s10_mfc_get_property()` returned `-ENODATA` for `POWER_SUPPLY_PROP_TEMP`, causing `power_supply_core`'s registered `wireless` thermal zone to log `Temperature check failed (-61)` at boot and `Unable to get temperature, disabling!` at `+3` minutes.
  - Wireless coil temperature continues to be monitored by `wpc-thermal` (`exynos_adc` thermistor).

---

## 2. Verification (`mb007`, `7.2.0-rc2-gff52e2004dda`) (`measured`)

Booted cleanly on `7.2.0-rc2-gff52e2004dda` (`tainted = 4100`, `0` Oops/BUG/WARNING/panic in `dmesg`, `/sys/fs/pstore` empty), verified past `+3` minutes uptime (`216.59 s`):

- **Thermal zones & `dmesg` / `journalctl -k -b 0`**:
  - `0` occurrences of `Temperature check failed (-61)` or `Unable to get temperature, disabling!` at boot and past `+3` minutes uptime (`216.59 s`).
  - `/sys/class/thermal/thermal_zone0..11`: all `12` zones in `mode=enabled` with valid temperatures (`max170xx_battery` `29500`, `cpucl2-thermal` `60000`, `cpucl1-thermal` `60000`, `cpucl0-thermal` `60000`, `g3d-thermal` `52000`, `isp-thermal` `53000`, `ap-thermal` `48823`, `usb-thermal` `32106`, `wf-thermal` `38056`, `chg-thermal` `41432`, `wpc-thermal` `33811`, `pa-thermal` `36860`); no `wireless` thermal zone registered.
- **`s10-mfc-charger` (`7-003b`), `power_supply/wireless`, `hwmon`, and `tx_enable` (`0 -> 1 -> 0`)**:
  - Standby (`tx_enable=0`): `/sys/class/power_supply/wireless` reports `present=0`, `online=0`, `voltage_now=0`, `current_now=0`, `model_name=IDT P9320`, `manufacturer=IDT/Renesas`; `hwmon` (`name=wireless`, `temp1_label=temp`) and `wireless/temp` return `-ENODATA` (`No data available`); `wc-uno-vbus` `disabled` (`5000000 uV`), `usb-otg-vbus` `disabled` (`5000000 uV`).
  - TX enabled (`echo 1 > /sys/bus/i2c/devices/7-003b/tx_enable`): `wc-uno-vbus` `enabled` (`5000000 uV`), `usb-otg-vbus` remained `disabled`; `present=1`, `temp=0`, `hwmon*/temp1_input=0`; `chip_id` `0x20 rev=8`, `fw_version` `major=0x0000 minor=0x0144 prmc=0x0042`, `telemetry` `op_mode=0 vout_mv=0 vrect_mv=0 iout_ma=0 die_temp_c=0 op_freq_khz=0 tx_min_khz=0 tx_max_khz=0`.
  - TX disabled (`echo 0 > /sys/bus/i2c/devices/7-003b/tx_enable`): `tx_enable=0`, `wc-uno-vbus` `disabled`, `usb-otg-vbus` `disabled`.
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `2/2` (`0%` packet loss, `3.094 ms` avg).
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `205` frames in `3.01s` (`68.2 fps`).
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded.
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card*-DSI-1` `connected`; `s2dos05-vdd1` `1600000 uV enabled`, `s2dos05-vdd2` `1800000 uV enabled`, `s2dos05-vdd5` `3000000 uV enabled`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=24327`; `sx9330` `in_proximity0_raw=0`, `in_proximity1_raw=4978`; `GPIO Hall Effect Sensor` present.
  - Watchdog: `/dev/watchdog0`, `state=active`, `timeout=60`.
  - Hardware TRNG (`/dev/hwrng`): `dd if=/dev/hwrng of=/dev/null bs=4096 count=4` copied `16384` bytes (`87.1KB/s`).
  - `/sys/devices/soc0`: `family=Samsung Exynos`, `machine=Samsung Galaxy S10+ (SM-G975F)`, `revision=11`, `soc_id=EXYNOS9820`.
  - Audio capture (no output): `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1` recorded `187.5K` WAV cleanly.
  - Camera & OIS: `/usr/local/bin/s5k2l4-capture-onboot` exited `0` (`2016x1512`, `frame_bytes=6096384`, `frame_mean_10bit=64.003`, `capture rc=0`); `4-0051` (`s10-ois-mcu`) `hw=CDA1 fw=MA1M`.
  - PL330 DMA (`pdma0@1a2e0000`): `32` channels under `/sys/class/dma/`, `dmatest` `100 tests, 0 failures` (`2632.19 iops`, `21715 KB/s`), unloaded cleanly.
