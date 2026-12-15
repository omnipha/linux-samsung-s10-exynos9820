# Initramfs S3C2410 Hardware Watchdog Hook (`#229`)

Early-boot initramfs hooks for `beyond2lte` (`SM-G975F`, `mb007`) packed
automatically by [`tools/s10-camera/s10-pack-initramfs`](../../s10-camera/s10-pack-initramfs)
and `s10-install-kernel.sh` so kernel reinstalls preserve the hooks:

- `hooks/00-s10-watchdog.sh`: locates the `S3C2410 Watchdog` character device
  via `/sys/class/watchdog/watchdog*/identity` (fallback `/dev/watchdog0`), arms
  it with `watchdog -T 60 -t 10` (`60 s` timeout, `10 s` kick interval), writes
  its PID to `/run/s10-initramfs-watchdog.pid`, and logs to `/dev/kmsg`.
- `hooks-cleanup/99-s10-watchdog.sh`: sends `SIGTERM` to the initramfs
  `watchdog` daemon right before `switch_root` so BusyBox `watchdog` closes
  `/dev/watchdog0` cleanly and `systemd[1]` opens `/dev/watchdog0` with
  `RuntimeWatchdogSec=60s`.

## Test

```sh
make -C tools/s10-debian/initramfs-watchdog test
```
