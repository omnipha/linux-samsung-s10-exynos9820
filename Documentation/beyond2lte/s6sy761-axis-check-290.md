# Galaxy S10+ (`beyond2lte`) `s6sy761` Touchscreen Axis Check After `input_mt_init_slots()` (Issue #290)

This note documents moving the `ABS_X` / `ABS_Y` validation in
`drivers/input/touchscreen/s6sy761.c` after `input_mt_init_slots()` so the
driver does not emit a false `s6sy761 0-0048: the axis have not been set`
warning on every boot (issue `#290`).

Every statement below is tagged by evidence class: **measured** (directly
observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Change (`in-tree`)

- **`drivers/input/touchscreen/s6sy761.c`**:
  - In `s6sy761_probe()`, `input_set_abs_params()` populates
    `ABS_MT_POSITION_X` / `ABS_MT_POSITION_Y`, and
    `touchscreen_parse_properties()` applies any DT overrides to those
    multitouch axes; `input_mt_init_slots(..., INPUT_MT_DIRECT)` is what copies
    `ABS_MT_POSITION_X` -> `ABS_X` and `ABS_MT_POSITION_Y` -> `ABS_Y`.
  - Moved the `!input_abs_get_max(sdata->input, ABS_X) || !input_abs_get_max(sdata->input, ABS_Y)`
    check immediately after `input_mt_init_slots()` so both firmware `max_x` /
    `max_y` and DT overrides copied into `ABS_X` / `ABS_Y` are validated.

---

## 2. Verification (`mb007`, `7.2.0-rc2-ga0abe44073c3`) (`measured`)

Booted cleanly on `7.2.0-rc2-ga0abe44073c3` (`tainted=4100`, `0`
Oops/BUG/WARNING/Call Trace/cut here/panic in `dmesg` / `journalctl -k -b 0`,
`/sys/fs/pstore` empty):

- **Zero false axis warning and verified input axes**:
  - `journalctl -k -b 0` has `0` occurrences of `the axis have not been set`.
  - `dmesg` reports:
    - `input: s6sy761 as /devices/platform/soc@0/104b00c0.usi/104b0000.i2c/i2c-0/0-0048/input/input3`
  - `/sys/class/input/input3/name` is `s6sy761` (`event3`).
  - `EVIOCGABS` ioctl on `/dev/input/event3`:
    - `ABS_X (0x00)`: `min=0 max=4096`
    - `ABS_Y (0x01)`: `min=0 max=4096`
    - `ABS_MT_POSITION_X (0x35)`: `min=0 max=4096`
    - `ABS_MT_POSITION_Y (0x36)`: `min=0 max=4096`
- **Companion checks on the same boot**:
  - `wlan0`: `UP`, default gateway ping `4/4` (`0%` packet loss, avg `2.862 ms`).
  - GPU (`s10-g3d-render 3`): `renderer: Mali-G76 MC12 (Panfrost)`,
    `frames: 204 elapsed: 3.01s fps: 67.7`; `/sys/class/devfreq/18500000.gpu`
    `trans_stat` transitioned `156000000 -> 433000000 -> 156000000`
    (`Total transition : 2`); `G3D` power domain `off-0` after render.
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`,
    `pairable=yes`, `exit_code=0`.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`):
    `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL`, and `NFC_CMD_DEV_DOWN` succeeded (`nfc0`).
  - USB/DWC3: `10c00000.usb` bound to `dwc3`; `10b00000.phy` bound to `exynos5_usb3drd_phy`.
  - Display & S2DOS05: `card1-DSI-1` `connected`; `s2dos05-vdd1` `1600000 uV enabled`,
    `s2dos05-vdd2` `1800000 uV enabled`, `s2dos05-vdd5` `3000000 uV enabled`.
  - IIO & Hall: `max86915` `in_intensity_ir_raw=22092`; `sx9330`
    `in_proximity0_raw=0`, `in_proximity1_raw=3960`; `GPIO Hall Effect Sensor` present (`input2`).
  - Watchdog: `/sys/class/watchdog/watchdog0` `state=active`, `timeout=60` (`S3C2410 Watchdog`).
  - Hardware TRNG (`/dev/hwrng`): `dd if=/dev/hwrng of=/dev/null bs=4096 count=4`
    copied `16384` bytes (`86.0KB/s`).
  - `/sys/devices/soc0`: `family=Samsung Exynos`, `machine=Samsung Galaxy S10+ (SM-G975F)`,
    `revision=11`, `soc_id=EXYNOS9820`.
  - Audio capture (no output): `arecord -D hw:S10Mic,0 -f S16_LE -r 48000 -c 2 -d 1`
    recorded `187.5K` WAV cleanly.
  - Camera & OIS: `/usr/local/bin/s5k2l4-capture-onboot` exited `0`; `4-0051`
    (`s10-ois-mcu`) `hw=CDA1 fw=MA1M`.
  - Thermal zones: `12/12` zones enabled (`max170xx_battery`, `cpucl2-thermal`,
    `cpucl1-thermal`, `cpucl0-thermal`, `g3d-thermal`, `isp-thermal`, `ap-thermal`,
    `usb-thermal`, `wf-thermal`, `chg-thermal`, `wpc-thermal`, `pa-thermal`).
  - PL330 DMA (`pdma0`): `32` channels under `/sys/class/dma/`.
  - MFC (`tools/s10-mfc/s10-mfc-test`): `12/12` H.264/HEVC enc/dec pipelines passed (`rc=0`).
  - Battery (`max170xx_battery`): `cycle_count=586`, `status=Full`, `capacity=99`.
