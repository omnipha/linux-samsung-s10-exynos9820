# Stock lhd/gpsd userspace harness (issue #8, phase 5)

Goal: run the device-only proprietary sensor-hub/GNSS stack (`lhd`, `gpsd`
from this unit's own stock /vendor partition) against the mainline
`ssp_bcm477x` SSI transport (`/dev/ttyBCM`) to measure a live GNSS fix.

## State 2026-11-30 08:47 UTC (measured on one-shot kernel 7.2.0-rc2-gac6496b086e6)

- Binaries extracted from this unit's stock partitions to the private chroot
  `/opt/android-root` (never committed): `lhd` (8.3 MB `gpsd`, 276 KB `lhd`),
  `lhd.conf`, `lhd.sh`, full `vendor/lib64` (444 libs) and `system` ext4
  (`system/system/lib64`, 996 libs; bionic libc/libm/libdl in the
  `com.android.runtime` APEX; `linker64`).
- `lhd` **starts and runs** under the bionic linker on mainline
  (Android 30 binaries, kernel 7.2.0-rc2): linking succeeds with
  `LD_LIBRARY_PATH=<apex-lib64>:<apex-bionic>:<system-lib64>:<vendor-lib64>`
  and `linker64 /opt/android-root/vendor/lhd <conf>`.
- Blocker (measured, reproducible): with the stock config values
  (`LhePatch=/dev/bbd_patch`, `LheBbdControl=/dev/bbd_control`,
  `LheBbdSensor=/dev/bbd_sensor`) **and** with empty/`/dev/null`
  substitutions, `lhd` busy-loops (state `R`, utime climbing) **before**
  opening `/dev/ttyBCM`, asserting `gps_pwr_en`, or emitting any log line.
  It exits only via SIGKILL; no error text even with bionic logging.
- Conclusion: mainline lacks the stock BBD char devices
  `/dev/bbd_patch`, `/dev/bbd_control`, `/dev/bbd_sensor` (plus
  `/dev/bbd_reliable`) that the stock kernel BBD driver creates. `lhd`
  cannot reach the SSI transport until equivalents exist (kernel driver
  port or hand-rolled emulation) or until the missing nodes' absence is
  worked around inside `lhd`.
- Untouched follow-ups, in order of promise:
  1. Port the stock BBD multi-device char driver (or provide stub
     `/dev/bbd_*` nodes backed by a shim daemon that muxes onto
     `/dev/ttyBCM` + `gps_pwr_en`).
  2. Re-run `lhd` (patch-less first), then `gpsd` (needs
     `android.frameworks.sensorservice@1.0`, `libwrappergps.so`,
     `libcutils`, `libssl`/`libcrypto`, `libandroid_net` — all present in
     the extracted trees).
- Where the chain stops today, exactly: `lhd` pre-`/dev/ttyBCM`, in the
  bbd-subsystem setup busy loop; SIM-free modem chain stop remains
  `sim-missing` (ModemManager), BBD ROM `GetVersion` measured OK
  (asic 0x004775b0 / rom 0x0004527c / patch 0).

## Repro

```sh
R=/opt/android-root
export LD_LIBRARY_PATH=$R/system/system/apex/com.android.runtime/lib64:$R/system/system/apex/com.android.runtime/lib64/bionic:$R/system/system/lib64:$R/vendor/lib64
$R/system/system/apex/com.android.runtime/bin/linker64 $R/vendor/lhd $R/vendor/lhd.nopatch.conf
# busy-loops within <10 s, no /dev/ttyBCM open, no log output
```

## Phase 6: Mainline BBD multi-device char nodes (`ssp_bcm477x.ko`)

### Stock driver research (`LineageOS/android_kernel_samsung_exynos9820` @ `4bcfb0263b21`)

Inspecting the GPL-2.0 vendor source (`drivers/sensorhub/brcm/bbdpl/bbd.c`,
`bbd.h`, `bcm_gps_spi.c`, `bbd_rpc_lh.c`) and the SM-G973F userspace bridge
(`butztill/s10-linux` @ `d8135b24` `userspace/gnss/bbd_bridge.py`) clarifies
two key points:

1. **No ioctls on stock `/dev/bbd_*` or `/dev/ttyBCM`** [**Stock**]:
   neither `bbd.c` (`bbd_fops`) nor `bcm_gps_spi.c` (`bcm_spi_fops`) defines
   `.unlocked_ioctl`. `/dev/bbd_control` is an ASCII control-string channel
   (`write()` accepts `ESW:READY`, `ESW:NOTREADY`, `ESW:CRASHED`,
   `BBD:PassThru=1/0`, `SSI:PassThru=1/0`, `GPSD:CORE_ON/OFF`,
   `GPSD:SENSOR_ON/OFF`, `LHD:STOP`, etc.; `read()`/`poll()` deliver
   kernel→`lhd` requests such as `BBD:RESET_REQ` and `GPSD:SENSOR_ON`).
2. **Why `/dev/null` substitution still busy-looped** [**Stock**; **Reference**]:
   `/dev/null` immediately reports `POLLIN` on `poll()`/`select()` and returns
   `0` (EOF) on `read()`, causing `lhd`'s event loop to spin at 100% CPU.
   In stock `bbd.c` (`bbd_common_poll`) and Reference `bbd_bridge.py` (raw
   PTYs), `poll()` returns `POLLIN` **only** when buffered bytes are actually
   queued, and blocking `read()` sleeps until data arrives.

### Implemented in `drivers/iio/common/ssp_sensors/ssp_bcm477x.c`

- Registers four misc char devices (`MISC_DYNAMIC_MINOR`, mode `0660`,
  parent `spi17.0`) alongside `/dev/ttyBCM`:
  - `/dev/bbd_patch` (exclusive, read-only + `fixed_size_llseek`, default
    immediate EOF `0` with no embedded firmware blob; optional device-local
    `patch_firmware=<file>` module parameter via `request_firmware_direct()`).
  - `/dev/bbd_control` (shared-open, ASCII control parser + crash counter for
    `ESW:CRASHED` / `LheFailSafe` visibility, non-busy-looping `read()`/`poll()`,
    `-ENOTTY` + rate-limited dmesg log on any unexpected ioctl).
  - `/dev/bbd_sensor` (exclusive, non-busy-looping `read()`/`poll()`, writes
    safely counted/discarded, `-ENOTTY` on ioctl).
  - `/dev/bbd_reliable` (exclusive, absent from stock exynos9820 `bbd.c` and
    commented out in stock `lhd.conf` — **Assumption / `[Not measured]`**:
    discards writes while `/dev/ttyBCM` is open or `gps_pwr_en=0` so it never
    collides with `lhd`'s SeqId stream; otherwise frames payloads as
    `FLAG_RELIABLE_PACKET` BBD TL frames over SSI).
- Adds a passive BBD Transport Layer RX observer (`ssp_bcm477x_tl.h`) and
  sysfs diagnostics under `/sys/bus/spi/devices/spi17.0/{bbd_control,bbd_stats}`.

### On-device verification status: `[Not measured]`

Live re-test of stock `lhd` against the new `/dev/bbd_*` nodes on this
SM-G975F is pending the next coordinator one-shot kernel boot:

```sh
modprobe ssp_bcm477x
ls -la /dev/ttyBCM /dev/bbd_*
cat /sys/bus/spi/devices/spi17.0/bbd_control
cat /sys/bus/spi/devices/spi17.0/bbd_stats
# Re-run stock lhd with LhePatch=/dev/bbd_patch, LheBbdControl=/dev/bbd_control,
# LheBbdSensor=/dev/bbd_sensor (and LheFailSafe log path) and check dmesg +
# bbd_control/bbd_stats to verify lhd clears the pre-/dev/ttyBCM busy-loop.
```

## State 2026-11-30 12:1x UTC (measured on one-shot kernel 7.2.0-rc2-gf3be595e2a54, coordinator live run)

Chain progress on the live device (all measurements on this unit, stock
binaries stay private in `/opt/android-root`; nothing proprietary is
committed):

1. **Linking fixed**: the earlier "pre-ttyBCM busy loop with no output" was
   two stacked problems, both measured:
   - the chroot was missing the APEX runtime (`com.android.runtime`
     `linker64` + bionic) and the system `lib64` tree; `lhd` could not even
     load `libz.so` (measured `CANNOT LINK EXECUTABLE`). Fixed by copying
     this unit's stock `system` APEX + `system/lib64` into the chroot
     (device-only).
   - With a complete chroot, `lhd` ran but spun at 100% CPU in pure
     userspace: strace shows the **last syscall is `faccessat(/dev/hwbinder)`**
     and then nothing; a ptrace PC sampler (400/500 samples) landed in the
     vdso `clock_gettime` loop with LR in `libbase.so
     android::base::WaitForProperty` and stack strings
     `hwservicemanager.ready` / `Waited for hwservicemanager.ready for a
     second, waiting another...` (`HidlServiceManagement`, libhidlbase).
     Root cause: **lhd waits for the Android property service that does not
     exist on mainline.** Fix (device-only):
     `/usr/local/sbin/lhd-libpropshim.so` (source kept next to it) interposes
     the mangled `android::base::WaitForProperty{,Creation}` symbols via
     `LD_PRELOAD` and returns success immediately; `-nostdlib`, no bionic
     dependency. With the shim, `lhd` proceeds within the same second.
2. **Patch download works through mainline `/dev/bbd_patch`**: after
   `modprobe ssp_bcm477x patch_firmware=bcm_sensorhub_a1.patch` (blob
   extracted from the GPL stock kernel source `bbd.c`
   `r_os/bbd_patch_file_beyond.h` — 909 780 bytes XML patch, asic
   `0x004775B0`; served device-only from `/lib/firmware`, persisted in
   `/etc/modprobe.d/ssp-bcm477x-patch.conf`; never committed), stock `lhd`
   performs: AUTOBAUD → SYNC → `Got Version response(47752, 283260, 0)` →
   `Initialize Patch(bcm_sensorhub_a1)` → **Download 01/02 → 100 %** →
   Patch Verification → `Starting Scratch APP 0x800161` → hub reboots into
   patched app → `Got Version response(47752, 545126, 0)` →
   `Patch loaded and verified (02/02 - 100 %)`,
   `OnFirmwareDownloadDone() bOk=1`, `FD:FD_DONE`.
   `esw_ready=1` in `bbd_control` sysfs; ~2.7 MB read from
   `/dev/bbd_patch` per attempt (`patch_bytes_read`).
3. **Previous blocker resolved (ESW:CRASHED root cause & /sys/bbd support)**:
   - The reported `ESW:CRASHED` ~40 ms after `FD:FD_DONE` was **NOT** an MCU hardware crash. `ESW:CRASHED` is an ASCII control string written by userspace `lhd` to `/dev/bbd_control` inside `LheEngineIfc::LheEngineIfcCb::OnLhStop` when an internal timeout or assertion is hit.
   - In earlier runs, `strace` instrumentation slowed down SPI I/O, causing the 909 KB firmware patch download to exceed the 3.0 s / 3.5 s internal watchdog timeout.
   - When run cleanly without strace, the download takes only ~1.1–1.3 s and completes with `OnFirmwareDownloadDone() bOk=1`, `FD:FD_DONE`, `LH:MCU Transport Synchronized`, and `ILhEngineCb::OnLhReady()`.
   - Stock kernel compatibility: added `/sys/bbd/` sysfs interface (`lk_enable`, `lk_timeout`, `bbd`, `pl`) in `drivers/iio/common/ssp_sensors/ssp_bcm477x.c`, resolving the `EnableLhdKiller() /sys/bbd/lk_enable open failed` error and supporting `BBD:RESET_REQ` injection.
   - Live measurement: clean runs of 10 s, 15 s, and 25 s on `7.2.0-rc2-gf3be595e2a54` showed **zero crashes** (`esw_crashes=0`, `esw_ready=1`, `last_cmd=ESW:READY`, `synced=1`, `rx_sensor_rpcs=14`).
   - Post-init state: upon reaching `OnLhReady()`, `lhd` creates FIFOs in `/tmp/gps-nv/` (`.pipe.gpsd_to_lhd.to_server` and `.pipe.chd_to_lhd.to_server`) and blocks waiting for client connections (`gpsd` and `chd`), while the main thread waits in `select()` on `/dev/bbd_control`, `/dev/ttyBCM`, and `/dev/bbd_sensor`.
4. Follow-ups, in order of promise:
   1. Connect `gpsd` against `/tmp/gps-nv/.pipe.gpsd_to_lhd.to_server` (needs `android.frameworks.sensorservice@1.0`, `libwrappergps.so`, `libcutils`, `libssl`/`libcrypto`, `libandroid_net` — present in extracted trees).
   2. Hook up sensor client (`chd` / sensor service) or test standalone IIO bridge for motion sensors.

## State 2026-11-30 13:2x UTC (measured on kernel 7.2.0-rc2-gf3be595e2a54, issue-8 Phase 7)

- **Driver updates**:
  - `ssp_bcm477x.c`: created `/sys/bbd/` compatibility kobject with `lk_enable`, `lk_timeout`, `bbd`, and `pl` attributes matching stock Samsung `bbd.c`.
  - Added `/dev/bbd_urgent_patch` (`BCM477X_BBD_URGENT_PATCH`), returning immediate EOF (0 bytes) when no emergency SPU patch is present, matching stock `bbd_urgent_patch_read()`.
  - Implemented automatic hardware reset recovery on `ESW:CRASHED`: enqueues `"BBD:RESET_REQ"` into `/dev/bbd_control` via `bcm477x_bbd_request_reset()` so `lhd`'s state machine (`RESET_REQ` event) power-cycles the MCU via `gps_pwr_en`, matching stock `bbd_mcu_reset()` behavior and preventing unrecovered crash loops.
  - Reset transport stream parser on `ESW:NOTREADY` and `ESW:CRASHED`.
  - Dynamically reloaded `ssp_bcm477x.ko patch_firmware=bcm_sensorhub_a1.patch` on live device.
- **Sysfs validation**:
  - `/sys/bbd/lk_enable`: read `lhd killer disabled`, toggle verified.
  - `/sys/bbd/lk_timeout`: read `timeout for lhd killer : 30 sec`, update to 45 sec verified.
  - `/sys/bbd/bbd`: read `esw_ready=1 ... ctrl_cmds=6 esw_crashes=0 reset_reqs=3 last_cmd=ESW:READY`.
  - Writing `BBD:RESET_REQ` to `/sys/bbd/bbd` cleanly delivered the command to `/dev/bbd_control` read buffer.
  - Writing `ESW:CRASHED` to `/dev/bbd_control` cleanly injected `BBD:RESET_REQ` into the channel read queue (`Read reply after ESW:CRASHED: b'BBD:RESET_REQ\x00'`).
  - `/dev/bbd_urgent_patch` verified to return 0 bytes (EOF).
- **Live lhd test results**:
  - Executed `lhd` with `LD_PRELOAD=/usr/local/sbin/lhd-libpropshim.so`.
  - Downloaded 909 780 bytes XML patch in ~1.2 s (`patch_bytes_read=913876`).
  - `bbd_control`: `esw_ready=1`, `last_cmd=ESW:READY`.
  - `pl`: `rx_frames=497`, `rx_rel_ack=479`, `rx_sensor_rpcs=14`, `rx_internal=2`, `synced=1`, 0 CRC/escape/overflow errors, 0 sensor writes dropped.
  - `lhd` threads steady: main thread in `select()`, worker threads waiting on `.pipe.gpsd_to_lhd.to_server` and `.pipe.chd_to_lhd.to_server`.
- **Unit test suite**:
  - `make -C tools/s10-gnss check`: all 19 tests passed (100% OK).

Where the chain stops today, exactly: `lhd` initializes completely, flashes the BCM47752 hub (ROM 283260 → patched 545126), transitions to `OnLhReady()`, and waits on the client FIFOs (`gpsd`/`chd`) without crashing. SIM-free modem chain stop remains `sim-missing` (ModemManager).

## State 2026-11-30 13:4x UTC (measured on kernel 7.2.0-rc2-gf3be595e2a54, issue-8 Phase 8: gpsd Client Docking & Steady State)

### 1. Stock gpsd Runtime Dependencies & Configuration
- **Transitive APEX libraries**: `gpsd` (`/vendor/bin/hw/gpsd`, 8.3 MB) dynamically links `libsqlite.so`, which requires `libandroidicu.so` from APEX `com.android.i18n`. Extracted `com.android.i18n`, `com.android.vndk.current`, and `com.android.art` from this unit's stock `system/apex/` partition into `/opt/android-root/system/system/apex/` and created `/opt/android-root/apex` symlinks. Under `linker64` with `LD_LIBRARY_PATH`, all dependencies resolved cleanly (`gpsd -h` runs and displays usage).
- **Stock init & configuration discovery**:
  - Found `/mnt/stock-v2/etc/init/init.gps.rc`:
    - `service lhd /vendor/bin/hw/lhd /vendor/etc/sensor/lhd.conf`
    - `service gpsd /vendor/bin/hw/gps.sh` (executes `gpsd -c /vendor/etc/gnss/gps.xml`)
  - Found `/mnt/stock-v2/etc/gnss/gps.xml`: configures HAL with `PortName="lhd"` and `NvStorageDir="/data/vendor/gps/"`. Copied stock GNSS configs to `/opt/android-root/vendor/etc/gnss/`.
  - Discovered `lhd` logging modes from binary strings (`FILE`, `JAVA`, `LOGCAT`, `ZIP`): switched `Log=JAVA` to `Log=FILE` and set `LogDirectory=/tmp/gps-log` so `lhd` no longer attempts to connect to an Android Java log service on `127.0.0.1:300`.

### 2. IPC Named Pipe Protocol & Directory Architecture
- **Single-instance daemon lock**: On startup outside chroot, `gpsd` attempts to open `/data/vendor/gps/.gpsd.lock` (`O_WRONLY|O_CREAT, 0660`). When `/data` did not exist on the host rootfs, it errored with `"GPS Daemon Process is already running, the second instance will not be started!"`. Created `/data/vendor/gps/` with `0777` permissions.
- **Bi-directional FIFO Handshake**:
  1. `lhd` creates `.pipe.gpsd_to_lhd.to_server` in `NvStorageDir` and opens it `O_RDONLY` in a dedicated worker thread (TID 3).
  2. `gpsd` opens `.pipe.gpsd_to_lhd.to_server` (`O_WRONLY`), which unblocks `lhd`'s `openat()`.
  3. `gpsd` opens `.pipe.gpsd_to_lhd.to_client` (`O_RDONLY`), while `lhd` opens it `O_WRONLY`, establishing bidirectional IPC.
  4. `gpsd` generates and writes `/data/vendor/gps/chip.info`:
     `Broadcom,BCM4775,545215` (matching ROM version `545126`/`545215` from firmware patch).
  5. `gpsd` creates client-facing FIFOs `/data/vendor/gps/.gps.interface.pipe.to_gpsd` and `.flp.interface.pipe.to_gpsd` and waits `O_RDONLY` for commands from Android GPS HAL / JNI (`gps.default.so`).

### 3. Critical Timing Insight: Patch Transfer Window vs. Client Docking
- Measured sequencing requirement: `lhd` takes ~1.4 s to transfer the 909 780-byte firmware patch over SPI and assert `ESW:READY`.
- If `gpsd` connects *during* the firmware transfer, the SPI transfer is perturbed and `lhd`'s assertion handler invokes `LheEngineIfc::LheEngineIfcCb::OnLhStop`, writing `ESW:CRASHED` and resetting the MCU.
- When sequenced properly (`gpsd` docked after `lhd` reaches `ESW:READY`):
  - `lhd` and `gpsd` dock seamlessly and achieve stable steady-state operation.
  - Tested 10+ seconds of continuous execution without a single crash (`esw_crashes` remained completely constant).
  - Both processes remained active, responsive, and steady:
    - `bbd_control`: `esw_ready=1`, `last_cmd=ESW:READY`.
    - `bbd_stats`: `rx_frames=2439` (+492 frames during docked run), `rx_rel_ack=2364` (+470 ACKs), `rx_sensor_rpcs=55` (+18 sensor RPCs exchanged during the docked session), 0 CRC errors, 0 escape errors, 0 overflow errors, 0 dropped sensor writes.

Where the chain stops today, exactly: `lhd` and `gpsd` run together in steady state on mainline, patched BCM47752 hub responds to sensor RPCs over SPI without crashing, and `gpsd` waits on `/data/vendor/gps/.gps.interface.pipe.to_gpsd` for navigation session commands. SIM-free modem chain stop remains `sim-missing` (ModemManager).

## State 2026-11-30 19:xx UTC (measured on kernel 7.2.0-rc2-g9d36288c3cee, issue-8 Phase 9: Live GNSS Navigation Session & BCM47752 SSP Sensor Stream)

### 1. Stock `gps.default.so` Named Pipe Protocol (Reverse-Engineered from Binary)
- Inspecting `/opt/android-root/vendor/lib64/hw/gps.default.so` (full C++ symbols `GpsiClient`, `IpcOutgoingMessage`, `IpcIncomingMessage`, `IpcNamedPipe`) proved that `/data/vendor/gps/.gps.interface.pipe.to_gpsd` and `.gps.interface.pipe.to_jni` carry a **binary typed IPC protocol**, not plain-text tokens:
  - Handshake order: client opens `.gps.interface.pipe.to_gpsd` (`O_WRONLY`, unblocking `gpsd`'s `O_RDONLY` open), then opens `.gps.interface.pipe.to_jni` (`O_RDONLY`, pairing with `gpsd`'s `O_WRONLY` open).
  - Frame layout: `uint32 total_len` (LE, includes these 4 bytes; validated `4 <= total_len <= 0x400000`), followed by 4-byte-aligned fields:
    - `WriteInt(v)`: `0x5245FF02` + `int32 v`
    - `WriteBytes(b)`: `uint64 len` + raw bytes zero-padded to 4-byte boundary (no type marker)
  - Header fields: `WriteInt(category)`, `WriteInt(msg_id)`:
    - HAL → `gpsd` (`category = 0`): `0x00` `gps_init`, `0x01` `gps_start`, `0x02` `gps_stop`, `0x08` `gps_set_position_mode(mode, recurrence, min_interval_ms, preferred_accuracy_m, preferred_time_ms, low_power_mode)`.
    - `gpsd` → HAL (`category = 1`): `0x100` `gps_location_cb` (96 B), `0x101` `gps_status_cb` (16 B), `0x102` `gps_sv_status_cb` (800 B), `0x103` `gps_nmea_cb` (`int64 ts` + `int len` + ASCII NMEA), `0x104` `gps_set_capabilities_cb` (4 B), `0x108` `xtra_download_request`, `0x117` `gnss_sv_status_cb` (2064 B `GnssSvStatus`), `0x118` `set_system_info_cb` (16 B `GnssSystemInfo`).
- Implemented open-source client in `tools/s10-gnss/s10-gnss-session.py` (with unit tests in `tools/s10-gnss/test-phase9-clients.py`).

### 2. Two `gpsd` Runtime Blockers Resolved on Mainline
1. **100 % CPU spin on main thread without `lhd-libpropshim.so`**: `gpsd` links `libhidlbase.so` and `android.frameworks.sensorservice@1.0.so`. Without `LD_PRELOAD=/usr/local/sbin/lhd-libpropshim.so`, `gpsd`'s main thread spun at 100 % CPU in `WaitForProperty("hwservicemanager.ready")` and never processed HAL pipe commands. Launching `gpsd` with `LD_PRELOAD=/usr/local/sbin/lhd-libpropshim.so` dropped idle CPU to 0 % (`nanosleep`).
2. **25 s RILD startup retry + `SIGSEGV(11)` in `SENS_CTX`**: enabling `cLogEnabled="true" Log="FILE"` in a test `gps.xml` captured the full 252 KB `gpsd` log:
   - On startup, `gpsd`'s `SecRildClient` retries `Connect_RILD` 25 times (1 s/retry ≈ 25 s) before entering the active HAL IPC loop (`Start RildClient`).
   - Immediately after the first GNSS epoch, GLL invokes `SENS_CTX: Request from GLL to start sensors` → calls `android.frameworks.sensorservice@1.0::ISensorManager::getService()` over `/dev/hwbinder`, receives `nullptr` (no `hwservicemanager` on mainline), and dereferences `0x0` (`SIGSEGV(11)` → `IBrcmGpsHalGpio::Standby()` → `GPSD:CORE_OFF`).
   - Setting `<hal SensorsEnable="false" SensorsMask="0" SuplEnable="false" LbsEnable="false" HttpSyncLto="false" .../>` in the test config eliminated the `SIGSEGV` completely.

### 3. Live 30-Second GNSS Navigation Session Measurements (Indoors)
- Sequenced strictly per Phase 8 timing rule (`lhd` at `ESW:READY`, `gpsd` docked post-READY and past its 25 s RIL startup window), `s10-gnss-session.py` sent `gps_init` → `set_position_mode(STANDALONE, PERIODIC, 1000 ms)` → `gps_start` for 30 s → `gps_stop`:
  - **Control state transitions (`dmesg` / `/sys/bbd/bbd`)**: `GPSD:CORE_ON` on session start → `GPSD:CORE_OFF` on `gps_stop`; `ctrl_cmds` `7 → 9`, `esw_ready=1`, **0 ESW crashes** (`esw_crashes=0`), clean `gpsd` idle/exit (`WakeLock(Release,GPSD)`).
  - **SPI / BBD transport deltas (`/sys/bbd/pl`)**: `rx_frames` `1549 → 2663` (**+1114 frames**), `rx_rel_ack` `1223 → 1597` (**+374 ACKs**), **0 CRC errors, 0 escape errors, 0 overflow errors, 0 bad-length errors**.
  - **HAL callbacks & NMEA stream**: 29 consecutive 1-Hz epochs, **370 NMEA sentences** (`$PGLOR,0,RID,4755,108,20,22,545215*3F`, `$GPGGA`, `$GPRMC`, `$GPGSA`, `$GNGSA`, `$QZGSA`, `$BDGSA`, `$GAGSA`, `$GIGSA`, `$GLGSV`), 29 `GNSS_SV_STATUS` reports, `year_of_hw=2016`, `capabilities=0x000000c6`.
  - **Live RF satellite reception indoors**:
    - Epochs 0–11 (cold-start search): `num_svs=0`.
    - Epochs 12–28 (17 consecutive 1-Hz epochs): **acquired and continuously tracked GLONASS slot 5** (`$GLGSV,1,1,01,69,,,33*6B`, `GNSS_SV_STATUS: GLO5 cn0=32.5–33.4 dB-Hz`, `flags=0x08` carrier frequency lock).
  - **Indoor stop-point**: with 1 SV visible indoors, `$GPGGA` reports fix quality `0` and `$GPRMC` reports `V` (void) — end-to-end RF/Ext-LNA/correlator/SPI/lhd/gpsd/HAL-IPC is proven live; a 3D PVT fix requires ≥4 SVs outdoors with sky view.

### 4. Sensor-Client Architecture (`chd` Check, `/dev/bbd_sensor`, and Live Accelerometer/Gyroscope Stream)
- **Stock `chd` check (`/mnt/stock-v2` mounted read-only)**: **no stock `chd` binary exists on `beyond2lte`**. `/vendor/bin/hw/` ships `android.hardware.sensors@2.0-service.multihal` with `/vendor/etc/sensors/hals.conf` loading `sensors.sensorhub.so` (which talks to stock kernel IIO/SSP nodes `/dev/iio:device%d`, `/sys/class/sensors/ssp_sensor/*`, `/dev/ssp_sensorhub`).
- **Two sensor paths inside `lhd` (verified from disassembly)**:
  - `.pipe.chd_to_lhd.{to_server,to_client}` (`GlLhdInterface::ChreIpcCallbacks`, `LheEngine` vtable `+40`): Broadcom CHRE IPC channel — docking succeeds cleanly, but Samsung's `bcm_sensorhub_a1.patch` does not route SSP sensor commands through CHRE (0 SPI frames triggered).
  - `LheBbdSensor` (`/dev/bbd_sensor`, `BbdSensor::OnRead` → `LheEngine` vtable `+24`): stock Samsung SSP command channel matching `LineageOS/android_kernel_samsung_exynos9820` `bbd.c:381` (`bbd_send_packet()`):
    - **Host → `lhd` → MCU**: `[uint16_t len_le][ssp_payload]` read from `LheBbdSensor` is transmitted by `lhd` over `/dev/ttyBCM` as **BBD RPC `0x20` (`RPC_SENSOR_REQUEST`)**.
    - **MCU → Host**: BCM47752 replies with **BBD RPC `0x21` (`RPC_SENSOR_RESPONSE`)**, carrying `[uint16_t inner_len_le][uint16_t opts_le][uint16_t msg_len_le][data...]`. Consistent with stock `bbd.c:1211` (`.write = NULL` on `/dev/bbd_sensor`), `lhd` does **not** echo RPC `0x21` back into `LheBbdSensor`; in stock kernels `bbd_rpc_lh.c` intercepts RPC `0x21` directly on the `/dev/ttyBCM` RX stream (the exact hook `bcm477x_tl_on_rpc()` in `ssp_bcm477x.c` already uses to increment `rx_sensor_rpcs`).
- **Live BCM47752 SSP measurements (`tools/s10-gnss/s10-ssp-sensor.py`)**:
  - Using a standalone Python client with a raw PTY on `LheBbdSensor` + transparent `/dev/ttyBCM` passive BBD TL RPC `0x21` tap (strictly waiting for `ESW:READY` in `1.42 s` before sending any SSP command):
    - `MSG2SSP_AP_WHOAMI (0x0F)`: **`0x55`** (`SSP_DEVICE_ID`).
    - `MSG2SSP_AP_FIRMWARE_REV (0xF0)`: **`22072000`** (`0x0150cac0`, MCU debug: `SSP_Firmware_Version=22072000`).
    - `MSG2SSP_AP_SENSOR_SCANNING (0xF4)`: **`0x00050f773f07f6bf`** (**34 hardware/virtual sensors reported**, including Accelerometer, Gyroscope, Magnetometer, Barometer, Proximity, ALS, Step Counter/Detector, Rotation Vector, Tilt, Wake-Up Motion, Gyro Temperature).
    - `MSG2SSP_INST_BYPASS_SENSOR_ADD (0xA1)` 2-phase `AP2HUB_WRITE` handshake for **Accelerometer (type 0, 50 ms)** and **Gyroscope (type 1, 50 ms)**: MCU acknowledged both (`opts=0x0001 len=10`), reported `[SSP_MCU]Sensor_Bypass => ACC:1,50,20 Gyro:1,50,20`, and streamed over 3.0 s:
      - **118 Accelerometer samples** (`3×int16 + u64 ts_delta`): steady `raw=(-4..+5, -64..-49, -4132..-4119)` LSB ≈ `(-0.001..+0.001, -0.016..-0.012, -1.009..-1.006) g` (stationary device resting flat).
      - **102 Gyroscope samples** (`3×int32 + u64 ts_delta`): initial uncalibrated `(11000, 1000, 14000) mdps`, auto-calibrated by MCU (`SSP Gyro Send 1 1 11130 1345 13685`) to stationary noise `(-130..+870, -345..+655, -685..+315) mdps` (< 1 °/s).
    - **SPI / BBD transport deltas (`/sys/bbd/pl`)**: `rx_frames` `4613 → 4746` (**+133 frames**), `rx_sensor_rpcs` `223 → 356` (**+133 RPC `0x21` packets**), **0 CRC/escape/overflow/bad-length errors**, **0 ESW crashes** during active streaming (`esw_ready=1`, `last_cmd=ESW:READY`).
    - Note: MCU replied `wrong hub cmd 0x A3` to `MSG2SSP_INST_REMOVE_ALL`, confirming per-sensor `MSG2SSP_INST_BYPASS_SENSOR_REMOVE (0xA2)` should be used for teardown.

Where the chain stops today, exactly: live GNSS navigation sessions run crash-free over `ssp_bcm477x.ko` + `lhd` + `gpsd` + HAL IPC and track real RF satellites indoors (GLONASS slot 5 at 32.5–33.4 dB-Hz across 17 consecutive 1-Hz epochs; indoor 1-SV stop-point — outdoor sky view with ≥4 SVs needed for a 3D PVT fix); BCM47752 SSP sensorhub responds to `WHOAMI`/`FW_REV`/`SENSOR_SCANNING` (34 sensors) and streams live 20 Hz Accelerometer + Gyroscope data via RPC `0x20`/`0x21` (next kernel step: expose `/dev/bbd_shmd` or in-kernel SSP IIO bridge directly from `ssp_bcm477x.c`'s `bcm477x_tl_on_rpc()` hook so no userspace `/dev/ttyBCM` tap is needed). SIM-free modem chain stop remains `sim-missing` (ModemManager).
