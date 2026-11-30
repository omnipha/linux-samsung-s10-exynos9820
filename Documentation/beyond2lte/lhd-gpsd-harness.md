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
