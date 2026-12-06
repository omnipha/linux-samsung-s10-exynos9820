# Galaxy S10+ (`beyond2lte`) S3FWRN5 NFC Driver Hardening & Trigger Tool Fix

This note documents the NFC driver and userspace trigger improvements on branch `feature/nfc-s3fwrn5-and-dt-cleanup`, verified on `mb007` running `7.2.0-rc2-gd8b31a3cd24a`:

1. **`drivers/nfc/s3fwrn5/core.c`**: downgrade `-ENOENT` from `s3fwrn5_fw_request_firmware()` in `s3fwrn5_firmware_init()` to `dev_dbg` instead of `dev_err("Failed to get fw file, ret=%02x\n", ret)`. On `beyond2lte`, `s3fwrn5_nci_post_setup()` intentionally uses built-in chip firmware with `sec_s3fwrn5_rfreg.bin` when `sec_s3fwrn5_firmware.bin` is absent.
2. **`drivers/nfc/s3fwrn5/i2c.c`**:
   - Enable optional `vdd` regulator via `devm_regulator_get_enable_optional(&client->dev, "vdd")` in `s3fwrn5_i2c_probe()` (wired to `VDD_NFC_1P8` / `ldo22m` in DT).
   - Add two-stage standby wakeup retry in `s3fwrn5_i2c_write()` (`10-15 ms` first, then `100-110 ms` on `-EREMOTEIO` / `-ENXIO`) and log persistent write errors with `dev_warn_ratelimited()`.
3. **`tools/s10-nfc/s10-nfc-trigger.py` & `tools/s10-nfc/test-nfc-trigger.py`**: treat `-EINVAL` (`-22`) from `NFC_CMD_STOP_POLL` cleanly in `NfcNetlinkClient.stop_poll()` when `NETLINK_URELEASE` has already stopped polling, with unit test coverage in `TestNfcTrigger.test_stop_poll_already_idle`.

Note: An earlier attempt on this branch to relocate `dummy-panel` out of `framebuffer@ca000000` was reverted (`d8b31a3cd`) because it left `ca000000.framebuffer` stuck in deferred probe waiting on `/chosen/dummy-panel`.

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`drivers/nfc/s3fwrn5/core.c`**:
  - Log `-ENOENT` from `s3fwrn5_fw_request_firmware(fw_info)` at `dev_dbg` (`"No fw file (%s), using chip firmware\n"`), preserving `dev_err` for other errors.
- **`drivers/nfc/s3fwrn5/i2c.c`**:
  - Include `<linux/regulator/consumer.h>` and call `devm_regulator_get_enable_optional(&client->dev, "vdd")` in `s3fwrn5_i2c_probe()`, propagating non-`-ENODEV` errors via `dev_err_probe()`.
  - In `s3fwrn5_i2c_write()`, retry after `usleep_range(10000, 15000)` before falling back to `usleep_range(100000, 110000)` on `-EREMOTEIO` or `-ENXIO`, and log persistent failures with `dev_warn_ratelimited()`.
- **`tools/s10-nfc/s10-nfc-trigger.py` & `tools/s10-nfc/test-nfc-trigger.py`**:
  - Return `0` in `stop_poll()` on `-errno.EINVAL`.
  - Added `test_stop_poll_already_idle` covering `-22` (returns `0`) and `-5` (returns `-5`).

---

## 2. Verification (`mb007`, `7.2.0-rc2-gd8b31a3cd24a`) (`measured`)

Booted cleanly on `7.2.0-rc2-gd8b31a3cd24a` (`0` Oops/BUG/WARNING/Call Trace in `journalctl -k -b 0`, `/sys/fs/pstore` empty, `systemctl --failed --no-pager` `0 loaded units listed`, `tainted` `4100`, `greetd` `active`):

- **Display / DRM (`measured`)**:
  - `Initialized simpledrm 1.0.0 for ca000000.framebuffer on minor 0` and `Initialized exynos 1.0.0 for 19030000.display-controller on minor 1` present in `journalctl -k -b 0` with `0` `deferred probe` lines.
  - `/sys/class/drm/` exposes `card0` / `renderD128` (`18500000.gpu` Panfrost `Mali-G76`) and `card1` / `card1-DSI-1` (`19030000.display-controller`).
- **NFC on cold boot (`measured`)**:
  - `/sys/kernel/debug/regulator/regulator_summary`: `VDD_NFC_1P8` (`1800mV`) active with consumers `5-0057-vdd` and `5-0027-vdd`.
  - `sudo python3 tools/s10-nfc/s10-nfc-trigger.py --oneshot`: `NFC_CMD_DEV_UP` and `NFC_CMD_START_POLL` succeeded on `nfc0` (`supported_protocols=0xde`).
  - `sudo python3 tools/s10-nfc/s10-nfc-trigger.py --down`: `NFC_CMD_DEV_DOWN` succeeded on `nfc0`.
  - `journalctl -k -b 0`: `nfc nfc0: rfreg configuration update: sec_s3fwrn5_rfreg.bin` and `nfc nfc0: rfreg configuration update: success`, with `0` `Failed to get fw file` error lines, `0` `wait_for_completion_interruptible_timeout` errors, and `0` `NFC_CMD_STOP_POLL returned error -22` messages.
  - `python3 tools/s10-nfc/test-nfc-trigger.py`: `Ran 4 tests in 0.001s` (`OK`).
- **Companion subsystems on the same boot (`measured`)**:
  - `wlan0`: connected (`5620.0 MHz`), RX/TX active.
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `207` frames in `3.01s` (`68.7 fps`).
  - MFC (`tools/s10-mfc/s10-mfc-test`): all 6 H.264/HEVC encode+decode pipelines (`128x128`, `1920x1080`, `3840x2160`) passed.
  - Sensorhub (`s10-sensorhub.service` `active`): 6 SSP IIO sensors (`ssp-bcm477x-{accel,gyro,magn,press,prox,als}`) registered under `/sys/bus/iio/devices/`.
  - Camera (`s5k2l4-capture`): `4032x3024` `BA10` capture succeeded (`24385536` bytes, `frame_min_10bit=0`, `frame_max_10bit=432`, `frame_mean_10bit=64.158`, `frame_gt70_pct=12.032`).
  - Bluetooth (`/usr/local/sbin/s10-bt-health`): `status=healthy`, `powered=yes`, `pairable=yes`, `exit_code=0`.
  - Haptics (`tools/s10-haptics/s10-haptic-check.sh`): `HAPTIC_PROFILE_CHECK_OK` (`/dev/input/event0 -> max77693-haptic`).
  - `watchdog0` & `watchdog1` present; C2 `cpuidle/state1/usage` active across all 8 CPUs; `12/12` thermal zones reporting (`29.5..58.0 °C`); `s10-cp-bringup` and `ModemManager` `active` (`mmcli -L` detects Samsung modem); `max77705-usbc` and `max77705-charger` online; `arecord -D hw:1,0 -f S16_LE -r 48000 -c 2 -d 1 /dev/null` succeeded (capture-only; no audio output).
