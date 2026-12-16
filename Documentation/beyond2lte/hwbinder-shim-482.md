# `beyond2lte`: Eliminate `lhd`/`gpsd` `/dev/hwbinder` Boot Errors (Issue #482)

Elimination of spurious `/dev/hwbinder` context-manager `binder:` error quartets
on Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-gf5f4122be0a6`) for
[omnipha/linux-samsung-s10-exynos9820#482](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/482).

Every statement below is either **measured** (directly observed on `mb007` or
disassembled from device-local vendor binaries) or **in-tree** (verified in
repository source).

---

## 1. Root Cause (`measured`)

### 1.1 `binder:` error quartet (`8` lines per boot)

On baseline `7.3.8-gf5f4122be0a6` (`boot_id=cbf58a1c-2a81-4e9b-8f60-54c21096d97a`),
every boot logged `8` `binder:` lines from `/opt/android-root/vendor/lhd`
(`s10-sensorhub.service`, fd 4 -> `/dev/hwbinder`) and
`/opt/android-root/vendor/gpsd` (`s10-gnss-gpsd.service`, fd 19 -> `/dev/hwbinder`):

```text
[    7.701629] binder: 6033:6033 IncRefs 0 refcount change on invalid ref 0 ret -22
[    7.705671] binder: 6033:6033 Acquire 1 refcount change on invalid ref 0 ret -22
[    7.705687] binder: 6033:6033 cannot find target node
[    7.705694] binder: 6033:6033 transaction call to 0:0 failed 1/29189/-22, code 3 size 204-32 line 3253
[    9.758685] binder: 6052:6052 IncRefs 0 refcount change on invalid ref 0 ret -22
[    9.758727] binder: 6052:6052 Acquire 1 refcount change on invalid ref 0 ret -22
[    9.758760] binder: 6052:6052 cannot find target node
[    9.758784] binder: 6052:6052 transaction call to 0:0 failed 2/29189/-22, code 3 size 204-32 line 3253
```

Inspecting `DT_NEEDED`, dynamic symbols, and disassembly of `lhd`, `gpsd`,
`libhardware_legacy.so`, and `libhidlbase.so` traced the exact call chain:

1. Neither `lhd` (0 `libhidlbase`/`contexthub` undefined symbols across its `145`
   `UND` entries) nor `gpsd` (with `SensorsEnable="false"` in
   `/run/s10-sensorhub/gps.xml`) calls HIDL directly at startup, except both
   call `acquire_wake_lock()` / `release_wake_lock()` in
   `libhardware_legacy.so`.
2. On the first `acquire_wake_lock()` call (`0x3058..0x3438` in
   `libhardware_legacy.so`), `WakeLock` lazily initializes `gSuspend` via
   `android::system::suspend::V1_0::ISystemSuspend::getService("default", false)`.
3. Inside `libhidlbase.so`, `getRawServiceInternal()` calls
   `defaultServiceManager1_2Ev()` (`0x4c7d8`), which checks
   `access("/dev/hwbinder", R_OK | W_OK)` (`0x4c864..0x4c870`), passes
   `WaitForProperty("hwservicemanager.ready", "true", 1000)` (stubbed to `true`
   by `lhd-libpropshim.so`), opens `/dev/hwbinder`, wraps handle `0` in
   `BpHwServiceManager`, and sends HIDL `IServiceManager::getTransport` (`code 3`,
   `size 204-32`) to handle `0` (`0:0`).
4. Because Debian runs no Android `hwservicemanager` or `ISystemSuspend` HAL,
   the kernel finds no context-manager node and rejects the transaction with
   `-22` (`-EINVAL`), logging the 4 `binder:` lines per daemon. `acquire_wake_lock()`
   returns `-1`, which `lhd` ignores (and `/run/s10-sensorhub/lhd.conf` already
   sets `LoggerWakeLockEnable=false` and `SkipSensorWakeLock=true`).

### 1.2 Justification of `bbd_patch: unsupported ioctl 0x00005401` (`measured` + `in-tree`)

Every `lhd` startup also logs two `dev_info_ratelimited` lines:

```text
bcm477x-ssi spi17.0: bbd_patch: unsupported ioctl 0x00005401
```

- `0x00005401` is `TCGETS` (in `<asm-generic/ioctls.h>`; `FIONREAD`/`TIOCINQ` is
  `0x541B`), invoked twice by `lhd`'s common serial/stream setup helper
  (`tcgetattr@plt` at `0x1c378` and `0x1c4a8`) after opening `/dev/bbd_patch`.
- In [`drivers/iio/common/ssp_sensors/ssp_bcm477x_core.c`](../../drivers/iio/common/ssp_sensors/ssp_bcm477x_core.c#L772-L787),
  `bcm477x_bbd_ioctl()` returns `-ENOTTY` (matching stock `bbd.c`, which defines
  no `unlocked_ioctl` handlers on `/dev/bbd_*`, and standard POSIX behavior
  for `tcgetattr()` on a non-TTY char device). `lhd` proceeds immediately to
  load `bcm_sensorhub_a1.patch` (`909780` bytes) and bring up `ESW:READY`.
  No kernel change is needed.

---

## 2. Implementation (`in-tree`)

- [`tools/s10-gnss/lhd-libpropshim.c`](../../tools/s10-gnss/lhd-libpropshim.c):
  - Added `acquire_wake_lock(int lock, const char *id)` and
    `release_wake_lock(const char *id)` returning `0` (already `LD_PRELOAD`ed
    for both `lhd` and `gpsd` by
    [`s10-sensorhub.sh`](../../tools/s10-gnss/s10-sensorhub.sh) and
    [`s10-gnss-gpsd.sh`](../../tools/s10-gnss/s10-gnss-gpsd.sh)), so neither
    daemon enters `ISystemSuspend::getService()` or opens `/dev/hwbinder`.
  - Preserved `android::base::WaitForProperty{,Creation}` stubs and `-nostdlib`
    build (`0` `DT_NEEDED` glibc dependencies).
- [`tools/s10-gnss/test-phase9-clients.py`](../../tools/s10-gnss/test-phase9-clients.py):
  - Added `TestLhdLibpropShim.test_shim_exports_and_return_values` verifying
    compilation with `-nostdlib -Wall -Wextra -Werror`, zero `NEEDED` entries,
    and `acquire_wake_lock`/`release_wake_lock` (`0`) plus `WaitForProperty*`
    (`True`) return values.

---

## 3. Verification on `mb007` (`measured`)

### 3.1 Pre-reboot service restart check (`7.3.8-gf5f4122be0a6`)

- `make -C tools/s10-gnss check`: `13` `test-bbd-probe` + `12` `test-phase9-clients` + `6` `TestPtyMockProbe` + `4` `sh -n` checks passed (`OK`).
- Installed via `sudo make -C tools/s10-gnss install-sensorhub` and restarted
  `s10-sensorhub.service` (`lhd` PID `14415`) and `s10-gnss-gpsd.service`
  (`gpsd` PID `14417`):
  - `sudo dmesg | grep -c 'binder:'` stayed `8 -> 8` (`0` new `binder:` lines).
  - Neither `/proc/14415/fd` (`lhd`) nor `/proc/14417/fd` (`gpsd`) holds any
    `/dev/hwbinder` file descriptor.
  - `/sys/bus/spi/devices/spi17.0/bbd_control`: `esw_ready=1`,
    `last_cmd=ESW:READY` -> `GPSD:CORE_ON` after client test.
  - All `6` SSP IIO sensors (`iio:device9..14`: `ssp-bcm477x-{accel,gyro,magn,press,prox,als}`)
    registered and readable; `net.hadess.SensorProxy` reports
    `HasAccelerometer=true`, `HasAmbientLight=true`, `HasProximity=true`.
  - `s10-gnss-geoclue.service` active and listening on `/run/gps-share.sock`;
    test client received `8` live NMEA sentences (`$GPGGA`, `$GPGSA`, `$GNGSA`).
