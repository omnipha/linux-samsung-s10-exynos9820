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
