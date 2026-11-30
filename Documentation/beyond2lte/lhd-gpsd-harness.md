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
3. **Current blocker (new, precise)**: ~40 ms after `FD:FD_DONE` lhd logs
   `ESW:CRASHED` (measured `esw_crashes` increments, `bbd_control` shows
   `last_cmd=ESW:NOTREADY` after the crash) and restarts the patch loop.
   The patched hub app crashes or the crash report path itself is not
   satisfied yet; candidates: `/dev/bbd_urgent_patch`
   (`/spu/sensorhub/urgent.patch` on stock) and the stock
   `UrgentPatch=`/`LheFailSafe=` config keys (absent from `lhd.mine.conf`,
   measured "Can't find" log lines), `lhd` killer `/sys/bbd/lk_enable`
   (absent), and `/dev/socket/logdw` (absent → lhd stderr logging only).
4. Untouched follow-ups, in order of promise:
   1. Diagnose the post-patch ESW crash (urgent-patch channel / crash dump
      path; capture the hub crash via SSI passthrough or `LheFailSafe=LOG`).
   2. Re-test with `LheFailSafe=LOG` + `UrgentPatch=` pointed at a valid
      urgent blob if one is extractable from this unit's stock partitions.
   3. Then `gpsd` (needs `android.frameworks.sensorservice@1.0`,
      `libwrappergps.so`, `libcutils`, `libssl`/`libcrypto`,
      `libandroid_net` — all present in the extracted trees).

Where the chain stops today, exactly: `lhd` runs under the bionic linker,
loads the BBD char nodes, downloads and verifies the BCM47752 patch
(ROM 283260 → patched 545126), and the hub crashes right after the patched
app starts (`ESW:CRASHED` ~40 ms after `FD:FD_DONE`), before any GNSS/sensor
session. SIM-free modem chain stop remains `sim-missing` (ModemManager).
