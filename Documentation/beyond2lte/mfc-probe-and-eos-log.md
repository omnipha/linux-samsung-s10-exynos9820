# Galaxy S10+ (`beyond2lte`) S5P-MFC Probe Firmware & Decoder EOS Log Cleanup

This note documents the `s5p-mfc` log-noise fixes on branch `feature/mfc-probe-and-eos-log`, verified on `mb007` running `7.2.0-rc2-g2994ac99575f`:

1. **`drivers/media/platform/samsung/s5p-mfc/s5p_mfc_ctrl.{c,h}` & `s5p_mfc.c`**: split `s5p_mfc_try_load_firmware()` from `s5p_mfc_load_firmware()` via `__s5p_mfc_load_firmware(dev, quiet)` so opportunistic preload in `s5p_mfc_probe()` uses `firmware_request_nowarn()` and `mfc_debug(2, ...)` when rootfs/firmware is not yet mounted, while `s5p_mfc_open()` and resume continue to use `request_firmware()` and `mfc_err()`.
2. **`drivers/media/platform/samsung/s5p-mfc/s5p_mfc_dec.c`**: downgrade normal `V4L2_DEC_CMD_STOP` EOS drain messages (`"EOS: empty src queue..."` and `"EOS: marking last buffer of stream"`) in `vidioc_decoder_cmd()` from `mfc_err` to `mfc_debug(2, ...)`, matching `s5p_mfc_enc.c`.

Every statement below is tagged by evidence class: **measured** (directly observed on `mb007`) or **in-tree** (verified in repository source).

---

## 1. Changes (`in-tree`)

- **`drivers/media/platform/samsung/s5p-mfc/s5p_mfc_ctrl.c` & `s5p_mfc_ctrl.h`**:
  - Factor firmware loading into `static int __s5p_mfc_load_firmware(struct s5p_mfc_dev *dev, bool quiet)`.
  - Use `firmware_request_nowarn()` and `mfc_debug(2, "Firmware not available during probe; deferring load\n")` when `quiet` is `true`, and preserve `request_firmware()` and `mfc_err(...)` when `quiet` is `false`.
  - Expose `s5p_mfc_try_load_firmware(struct s5p_mfc_dev *dev)` alongside `s5p_mfc_load_firmware(struct s5p_mfc_dev *dev)`.
- **`drivers/media/platform/samsung/s5p-mfc/s5p_mfc.c`**:
  - Call `s5p_mfc_try_load_firmware(dev)` in `s5p_mfc_probe()`.
- **`drivers/media/platform/samsung/s5p-mfc/s5p_mfc_dec.c`**:
  - Replace `mfc_err(...)` with `mfc_debug(2, ...\n)` for both normal `V4L2_DEC_CMD_STOP` drain paths in `vidioc_decoder_cmd()`.

---

## 2. Verification (`mb007`, `7.2.0-rc2-g2994ac99575f`) (`measured`)

Booted cleanly on `7.2.0-rc2-g2994ac99575f` (`0` Oops/BUG/WARNING/Call Trace in `journalctl -k -b 0`, `/sys/fs/pstore` empty, `systemctl --failed --no-pager` `0 loaded units listed`, `tainted` `4100`, `greetd` `active`):

- **MFC probe & EOS logs (`measured`)**:
  - `journalctl -k -b 0 -p err` has `0` `Direct firmware load for mfc_fw.bin` / `s5p-mfc-v13.fw` errors and `0` `Firmware is not present in the /lib/firmware directory nor compiled in kernel` errors on boot.
  - `s5p-mfc 188d0000.codec` registered decoder `/dev/video4` and encoder `/dev/video5`.
  - `sudo ./tools/s10-mfc/s10-mfc-test`: all 6 H.264/HEVC encode+decode pipelines passed:
    - `H264 128x128`: enc `4 chunks in 0.004s`, dec `3/3 in 0.003s`
    - `HEVC 128x128`: enc `4 chunks in 0.003s`, dec `3/3 in 0.002s`
    - `H264 1920x1080`: enc `10 chunks in 0.215s`, dec `9/9 in 0.076s`
    - `HEVC 1920x1080`: enc `10 chunks in 0.181s`, dec `9/9 in 0.069s`
    - `H264 3840x2160`: enc `4 chunks in 0.304s`, dec `3/3 in 0.093s`
    - `HEVC 3840x2160`: enc `4 chunks in 0.232s`, dec `3/3 in 0.085s`
  - `journalctl -k -b 0 -p err` after `s10-mfc-test`: `0` `EOS: empty src queue` / `EOS: marking last buffer` errors.
- **Companion subsystems on the same boot (`measured`)**:
  - Display / DRM: `Initialized simpledrm 1.0.0 for ca000000.framebuffer on minor 0` and `Initialized exynos 1.0.0 for 19030000.display-controller on minor 1` with `0` `deferred probe` lines; `card0`/`renderD128` (`18500000.gpu`) and `card1`/`card1-DSI-1` (`19030000.display-controller`) present.
  - `wlan0`: connected (`5620.0 MHz`), RX/TX active.
  - GPU (`s10-g3d-render 3`): `Mali-G76 MC12 (Panfrost)`, `203` frames in `3.01s` (`67.5 fps`).
  - Sensorhub (`s10-sensorhub.service` `active`): 6 SSP IIO sensors (`ssp-bcm477x-{accel,gyro,magn,press,prox,als}`) present.
  - Camera (`s5k2l4-capture`): `4032x3024` `BA10` capture succeeded (`24385536` bytes, `frame_min_10bit=0`, `frame_max_10bit=421`, `frame_mean_10bit=64.167`, `frame_gt70_pct=12.045`).
  - Bluetooth (`/usr/local/sbin/s10-bt-health --json`): `status=healthy`, `powered=true`, `pairable=true`, `exit_code=0`.
  - NFC (`tools/s10-nfc/s10-nfc-trigger.py --oneshot` + `--down`): `NFC_CMD_DEV_UP`, `NFC_CMD_START_POLL` (`0xde`), and `NFC_CMD_DEV_DOWN` succeeded on `nfc0`.
  - Haptics (`tools/s10-haptics/s10-haptic-check.sh`): `HAPTIC_PROFILE_CHECK_OK` (`/dev/input/event0 -> max77693-haptic`).
  - `watchdog0` & `watchdog1` present; C2 `cpuidle/state1/usage` active across all 8 CPUs; `12/12` thermal zones reporting (`29.5..56.0 °C`); `s10-cp-bringup` and `ModemManager` `active` (`mmcli -L` detects `[Samsung] SM-G973F`); `max77705-usbc` and `max77705-charger` online; `arecord -D hw:1,0 -f S16_LE -r 48000 -c 2 -d 1 /dev/null` succeeded (capture-only; no audio output).
