# `beyond2lte`: Clean `s10-sensorhub` Shutdown & `s10-abox` UCM2 (Issue #496)

Clean stop/shutdown handling for `s10-sensorhub.service` (`ESW:CRASHED` /
`exit-code` elimination) and config-only ALSA UCM2 profile for `S10` (`s10-abox`)
on Galaxy S10+ (`beyond2lte`, unit `mb007`) for
[omnipha/linux-samsung-s10-exynos9820#496](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/496).

Every statement below is either **measured** (directly observed on `mb007`) or
**in-tree** (verified in repository source).

---

## 1. Root Cause & Baseline (`measured`)

On `7.3.8-gbb4498a8b1bd` (`debian-s10.conf`, prior to `#496`):

1. **`s10-sensorhub.service` stop/shutdown failure:**
   - Sending `SIGTERM` to the device-local vendor `lhd` binary triggers its
     failsafe/crash handler (`ESW:CRASHED`, `ESW:NOTREADY`, `_exit(1)`), causing
     `s10-sensorhub.service` to fail with `Main process exited, code=exited,
     status=1/FAILURE` / `Failed with result 'exit-code'` on service stop and
     reboot (`journalctl -b -1`).
   - Meanwhile, the kernel `ssp_bcm477x` driver (`ssp_bcm477x_core.c`) already
     handles `"LHD:STOP"` written to `/dev/bbd_control` cleanly (`esw_ready =
     false`, `bcm477x_iio_on_esw_down()`, `dev_info`) and exposes `gps_pwr_en`
     under `/sys/bus/spi/devices/spi17.0/gps_pwr_en`.
2. **`alsa-restore.service` boot notice on `hw:0` (`S10` / `s10-abox`):**
   - `/usr/share/alsa/ucm2/conf.d/` shipped a UCM2 profile for `s10-mic` (`S10Mic`),
     but had no profile for `s10-abox` (`S10`), so `alsactl restore` logged
     `alsactl: snd_use_case_mgr_open error: failed to import hw:0 use case configuration -2`.

---

## 2. Implementation (`in-tree`)

1. **Clean `s10-sensorhub` stop path ([`tools/s10-gnss/s10-sensorhub.service`](../../tools/s10-gnss/s10-sensorhub.service), [`tools/s10-gnss/s10-sensorhub.sh`](../../tools/s10-gnss/s10-sensorhub.sh), [`tools/s10-gnss/test-phase9-clients.py`](../../tools/s10-gnss/test-phase9-clients.py)):**
   - Added `ExecStop` to notify `/dev/bbd_control` with `"LHD:STOP"` and terminate
     `$MAINPID` with `SIGKILL` (bypassing `lhd`'s `SIGTERM` crash path),
     `ExecStopPost` to ensure `0` is written to
     `/sys/bus/spi/devices/spi17.0/gps_pwr_en`, `KillSignal=SIGKILL`, and
     `SuccessExitStatus=SIGKILL` in `s10-sensorhub.service`.
   - Added a cold `gps_pwr_en` zeroing guard before launching `lhd` in
     `s10-sensorhub.sh`.
   - Added `TestSensorhubShutdownUnit` unit tests in `test-phase9-clients.py`.
2. **ALSA UCM2 profile for `s10-abox` ([`tools/s10-audio/alsa-ucm2/Makefile`](../../tools/s10-audio/alsa-ucm2/Makefile), [`tools/s10-audio/alsa-ucm2/Samsung/s10-abox/s10-abox.conf`](../../tools/s10-audio/alsa-ucm2/Samsung/s10-abox/s10-abox.conf), [`HiFi.conf`](../../tools/s10-audio/alsa-ucm2/Samsung/s10-abox/HiFi.conf), [`VoiceCall.conf`](../../tools/s10-audio/alsa-ucm2/Samsung/s10-abox/VoiceCall.conf)):**
   - Added `Syntax 4` UCM2 profile for `s10-abox` with `HiFi` and `Voice Call`
     verbs (`Speaker` and `Earpiece` devices) and `FixedBootSequence` matching
     `beyond2lte-audio-route` (`ASP TX1/TX2 Source Zero`, `PCM Source ASP`,
     `Analog PCM Volume 20`), installed to `/usr/share/alsa/ucm2/Samsung/s10-abox/`
     with symlink `/usr/share/alsa/ucm2/conf.d/s10-abox/s10-abox.conf`, while
     keeping WirePlumber `api.alsa.use-ucm = false` (`51-beyond2lte-audio.conf`).

---

## 3. Verification on `mb007` (`measured`)

### 3.1 Offline unit tests (`7.3.8-gbb4498a8b1bd`)

- `make -C tools/s10-gnss check`: `33/33` tests passed (`13` `test-bbd-probe` + `14`
  `test-phase9-clients` incl. `TestSensorhubShutdownUnit` + `6` `TestPtyMockProbe`)
  plus `py_compile` and `sh -n` OK.
- `make -C tools/s10-audio/alsa-ucm2 test`: `alsa-ucm2 configs OK`.

### 3.2 Reboot & fresh default boot verification (`debian-s10.conf`, `7.3.8-gbb4498a8b1bd`)

- **Previous boot shutdown (`sudo journalctl -b -1` at `15:13:46 UTC`):**
  - `s10-gnss-gpsd.service: Deactivated successfully.`
  - `s10-sensorhub.service: Deactivated successfully.`
  - `kernel: bcm477x-ssi spi17.0: bbd_control: LHD:STOP`
  - `0` `ESW:CRASHED`, `0` `ESW:NOTREADY`, and `0` `s10-sensorhub.service: Failed with result 'exit-code'` lines on shutdown.
- **Fresh default boot (`boot_id=1c1d1c07-4fdd-440c-b97a-c9890c2fc431`, booted `2026-12-16 15:14:21Z`):**
  - `uname -r == 7.3.8-gbb4498a8b1bd`; `LoaderEntryDefault=debian-s10.conf`,
    `LoaderEntrySelected=debian-s10.conf`, `LoaderEntryOneShot` absent
    (`/boot/ubootefi.var` md5 `c9e9d904eae5f593dbe5621390ccee12`); exact `3`
    entries in `/boot/loader/entries/` (`debian-s10.conf`
    `30cd1938b5cfb726baf4845fb0e17fa4`, `pmos-s10-prod-c08cce262.conf`
    `2a916458013012642660872258d48794`, untouched `safemode.conf`
    `51fb0408a791aa6c96e8a050e6105fbd`); `/boot/loader/loader.conf` md5
    `d99dcde9b70c26e0a7ae28525cf562d7`.
  - `systemd-analyze`: `16.562s (firmware) + 5.262s (loader) + 4.979s (kernel) + 4.934s (userspace) = 31.738s` (`graphical.target` reached after `4.915s` in userspace).
  - `sudo journalctl -b -u alsa-restore.service -u alsa-state.service`: `Finished alsa-restore.service - Save/Restore Sound Card State.` with `0` `snd_use_case_mgr_open` errors.
  - `sudo alsaucm -c hw:0 list _verbs` lists `0: HiFi` and `1: Voice Call`;
    `sudo alsactl -d -E HOME=/run/alsa -E XDG_RUNTIME_DIR=/run/alsa/runtime restore 0`
    reports `ucm open '-hw:0': 0`, `ucm _fboot: 0`; `sudo alsactl store 0` updated
    `/var/lib/alsa/asound.state` (`807788` bytes); `debian` `@DEFAULT_AUDIO_SINK@`
    remained `Volume: 0.59 [MUTED]`.
  - `sudo journalctl -b -p warning --no-pager`: `0` kernel warnings at boot (`6`
    boot userspace lines from `gnome-software`/`ModemManager`/`gnome-calls` +
    later session `gnome-keyring-daemon`).
  - **Crash counter-probe (`15:38:22–15:38:30 UTC`):** `kill -ABRT` on the
    running `s10-sensorhub` main PID (`9142`) confirmed `Restart=on-failure`
    still catches real crashes (`status=1/FAILURE`, `Failed with result
    'exit-code'`, `Scheduled restart job, restart counter is at 1`, `Started
    s10-sensorhub.service` with PID `9252`), automatically recovering to
    `ESW:READY` / `SSP IIO bridge ready` with all `6` SSP IIO sensors and
    `/run/gps-share.sock` active again.
  - `sudo journalctl -b -p err..emerg`, `sudo dmesg -l err,crit,alert,emerg`,
    and `/sys/fs/pstore/` are empty (`0` errors).
- **Live post-boot `s10-sensorhub` restart cycle (`15:41:10–15:41:13 UTC`):**
  - `sudo systemctl restart s10-sensorhub.service`: `s10-gnss-geoclue.service`,
    `s10-gnss-gpsd.service`, and `s10-sensorhub.service` all reported
    `Deactivated successfully.` (`0` `ESW:CRASHED`, `0` `ESW:NOTREADY`, `0`
    `exit-code` failures).
  - Kernel logged `bcm477x-ssi spi17.0: bbd_control: LHD:STOP` -> `BBD:PassThru=1`
    -> `bbd_patch: loaded 'bcm_sensorhub_a1.patch' (909780 bytes)` ->
    `BBD:PassThru=0` -> `ESW:READY` -> `SSP IIO bridge ready (whoami=0x55
    fw=22072000 scanning=0x00050f773f07f6bf)`.
  - All `6` SSP IIO sensors (`ssp-bcm477x-{accel,gyro,magn,press,prox,als}`),
    `net.hadess.SensorProxy` (`HasAccelerometer=true`, `HasAmbientLight=true`,
    `HasProximity=true`), `/run/gps-share.sock`, and live `Geoclue.Simple.new("sm.puri.Phosh", EXACT)`
    (`/org/freedesktop/GeoClue2/Client/3`, `active=True`, triggering
    `s10-gnss-geoclue` `GNSS session started` -> `Stopped GNSS session`) passed.
- **System health:** `systemctl is-system-running == running`, `0` failed units
  (`system`, `debian@1000`, `user@10000`), `debian-s10-boot-health-gate`
  `last_result=healthy` (`healthy_boots_total=137`, `consecutive_unhealthy=0`),
  `/usr/local/sbin/s10-bt-health --json` `healthy`, `mmcli -L` `SM-G975F`,
  `debian-s10-gpu-probe` `STATUS=PASS renderer="Mali-G76 (Panfrost)"` (`12.427 ms`).

---

## 4. Not Measured

- Audible audio output/playback and speaker/earpiece switching through the
  `s10-abox` `HiFi` / `Voice Call` UCM2 profiles (`@DEFAULT_AUDIO_SINK@` remained
  `Volume: 0.59 [MUTED]`, and WirePlumber keeps `api.alsa.use-ucm = false`).
