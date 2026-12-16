# `beyond2lte`: Fix Initramfs Root Resize Messages (Issue #486)

Elimination of the two spurious `[pmOS-rd]` resize errors logged on every boot
of Galaxy S10+ (`beyond2lte`, unit `mb007`, kernel `7.3.8-gf5f4122be0a6`) for
[omnipha/linux-samsung-s10-exynos9820#486](https://github.com/omnipha/linux-samsung-s10-exynos9820/issues/486).

Every statement below is either **measured** (directly observed on `mb007`) or
**in-tree** (verified in repository source or the packed `postmarketos-initramfs`
`3.12.5-r0` archive).

---

## 1. Root Cause (`measured`)

On baseline `7.3.8-gf5f4122be0a6` (`boot_id=7fede2fa-a565-4149-8398-c7fa57e2c528`),
`[pmOS-rd]` (`init_functions_2nd.sh` inside `/boot/initramfs-7.3.8-gf5f4122be0a6-fw`,
`postmarketos-initramfs` `3.12.5-r0`) logs on every boot:

```text
[    4.447782] [pmOS-rd]: Unable to resize root partition: failed to find qualifying partition
[    4.459493] [pmOS-rd]: Auto-repair and check 'ext' filesystem (/dev/sda32)
[    4.488901] [pmOS-rd]: pmOS_root: clean, 2100310/61816832 files, 27160026/247238651 blocks
[    4.509317] [pmOS-rd]: Resize 'ext4' root filesystem (/dev/sda32)
[    4.517908] [pmOS-rd]: resize2fs 1.47.4 (6-Mar-2025)
[    4.526268] [pmOS-rd]: Please run 'e2fsck -f /dev/sda32' first.
```

1. **`resize_root_partition()`**: only handles `$SUBPARTITION_LOOP`,
   `force_partition_resize=y` (`partnum=2`), and `$deviceinfo_cgpt_kpart`
   (`partnum=3`). Because `mb007` boots directly from UFS GPT partition
   `/dev/sda32` (`pmOS_root`, followed by `5243kB` GPT alignment/backup slack
   on `/dev/sda`), it falls into `else` and emits
   `Unable to resize root partition: failed to find qualifying partition`.
2. **`resize_root_filesystem()`**: calls `check_filesystem` (`e2fsck -p`) and
   then unconditionally runs `resize2fs /dev/sda32` even when `/dev/sda32`
   already occupies 100% of its usable blocks (`FSBLOCKSIZE=4096`,
   `FSLASTBLOCK=247238651`, `FSSIZE=1012689514496` == `blockdev --getsize64 /dev/sda32`).
   Because `e2fsck -p` did not force-check (`-f`), `resize2fs 1.47.4` aborts
   with `Please run 'e2fsck -f /dev/sda32' first.`.

---

## 2. Implementation (`in-tree`)

- [`tools/s10-debian/initramfs-resize/patch-init-functions-2nd.py`](../../tools/s10-debian/initramfs-resize/patch-init-functions-2nd.py):
  - Idempotently patches `init_functions_2nd.sh` during initramfs packing:
    - `resize_root_partition()` checks `elif [ -b "$partition" ]; then` and
      logs `Resize root partition: skipped (direct partition $partition)` instead
      of failing on pre-partitioned GPT devices (while preserving
      `SUBPARTITION_LOOP`, `force_partition_resize=y`, `deviceinfo_cgpt_kpart`,
      and missing-device error reporting).
    - Adds `ext4_needs_resize()` comparing `blkid -p -o export`
      (`FSBLOCKSIZE`, `FSSIZE`) against `blockdev --getsize64`: skips
      `resize2fs` when `FSSIZE >= (part_bytes / fs_bsize) * fs_bsize`, and runs
      `e2fsck -f -p` (guarding `rc <= 3`) before `resize2fs` when growth is
      actually needed.
- [`tools/s10-camera/s10-pack-initramfs`](../../tools/s10-camera/s10-pack-initramfs):
  - Invokes `patch-init-functions-2nd.py` on `$STAGE/init_functions_2nd.sh`
    on every initramfs build.
- [`tools/s10-debian/initramfs-resize/test-initramfs-resize.py`](../../tools/s10-debian/initramfs-resize/test-initramfs-resize.py):
  - `8/8` offline unit tests (`make -C tools/s10-debian/initramfs-resize test`)
    covering syntax (`sh -n`), idempotency, direct block device skip,
    subpartition path, missing device fallback, full-size ext4 skip (including
    sub-block slack), smaller-than-partition `e2fsck -f -p` + `resize2fs`, and
    fatal `e2fsck` guard.

---

## 3. Verification on `mb007` (`measured`)

### 3.1 Pre-reboot initramfs staging (`7.3.8-gf5f4122be0a6`)

- `make -C tools/s10-debian/initramfs-resize test`: `8/8` OK;
  `make -C tools/s10-debian/initramfs-watchdog test`: `2/2` OK; `sh -n` and
  initramfs `busybox ash -n` passed on patched `init_functions_2nd.sh`.
- Packed `/boot/initramfs-7.3.8-gf5f4122be0a6-test-fw` via
  `s10-pack-initramfs` (`xz --test` passed) and staged one-shot entry
  `debian-s10-test.conf` via `LoaderEntryOneShot` while keeping
  `debian-s10.conf`, `pmos-s10-prod-c08cce262.conf`, and `safemode.conf`
  untouched.

### 3.2 One-shot boot verification (`debian-s10-test.conf`, `7.3.8-gf5f4122be0a6`)

- `boot_id=61630d62-6879-4eb0-b9ea-d80f0dadd7c8`, `/proc/cmdline`
  `initrd=initramfs-7.3.8-gf5f4122be0a6-test-fw`, `LoaderEntrySelected=debian-s10-test.conf`,
  `LoaderEntryDefault=debian-s10.conf`, `LoaderEntryOneShot` consumed cleanly
  (`/boot/ubootefi.var` md5 `c9e9d904eae5f593dbe5621390ccee12`).
- `sudo dmesg | grep -E 'pmOS-rd|resize|qualifying|e2fsck'`:
  - `[    3.084896] [pmOS-rd]: S3C2410 watchdog armed from initramfs (/dev/watchdog0, timeout=60s, interval=10s, pid=3567)`
  - `[    4.386493] [pmOS-rd]: Resize root partition: skipped (direct partition /dev/sda32)`
  - `[    4.393415] [pmOS-rd]: Auto-repair and check 'ext' filesystem (/dev/sda32)`
  - `[    4.433585] [pmOS-rd]: pmOS_root: clean, 2100953/61816832 files, 27174111/247238651 blocks`
  - `[    4.474023] [pmOS-rd]: Not resizing 'ext4' root filesystem (/dev/sda32): already at full size`
  - `[    4.676454] [pmOS-rd]: S3C2410 watchdog released before switch_root (pid=3567)`
  - `0` hits for `Unable to resize root partition`, `failed to find qualifying partition`, or `Please run 'e2fsck -f /dev/sda32' first.`.
- System health: `systemctl is-system-running == running`, `0` failed units (`system`, `user@1000`, `user@10000`), `systemd-analyze` `31.564s`, `dmesg -l err,crit,alert,emerg` / `journalctl -b -p err..emerg` / `/sys/fs/pstore/` empty, `debian-s10-boot-health-gate` `healthy` (`0/5`), `card1-DSI-1` `connected`, `s10-bt-health` `healthy`, `mmcli -L` `SM-G975F`, `s10-sensorhub`/`s10-gnss-gpsd`/`s10-gnss-geoclue`/`s10modemd`/`s10-cp-bringup`/`ModemManager` `active`, `@DEFAULT_AUDIO_SINK@` `Volume: 0.59 [MUTED]`.

### 3.3 Clean default boot verification (`debian-s10.conf`, `7.3.8-gf5f4122be0a6`)

- The fixed initramfs was installed as the default entry's initrd
  (`/boot/initramfs-7.3.8-gf5f4122be0a6-fw`, XZ/CRC32, `xz -dc` rc=0).
  The patch marker `s10-beyond2lte-initramfs-resize-v1` is present in the
  unpacked image (`2` hits in `init_functions_2nd.sh`).
- `boot_id=aa4e604a-f6f3-4b18-90e2-da00500a2272`, `/proc/cmdline`
  `initrd=initramfs-7.3.8-gf5f4122be0a6-fw` (the default entry, no one-shot),
  booted `2026-12-16 05:02:37Z`.
- `sudo dmesg | grep -E 'pmOS-rd|resize|qualifying|e2fsck'`:
  - `[    3.205600] [pmOS-rd]: S3C2410 watchdog armed from initramfs (/dev/watchdog0, timeout=60s, interval=10s, pid=3550)`
  - `[    4.499835] [pmOS-rd]: Resize root partition: skipped (direct partition /dev/sda32)`
  - `[    4.523443] [pmOS-rd]: pmOS_root: clean, 2101014/61816832 files, 27174666/247238651 blocks`
  - `[    4.570293] [pmOS-rd]: Not resizing 'ext4' root filesystem (/dev/sda32): already at full size`
  - `[    4.791553] [pmOS-rd]: S3C2410 watchdog released before switch_root (pid=3550)`
  - `0` hits for `Unable to resize root partition`, `failed to find qualifying partition`, or `Please run 'e2fsck -f /dev/sda32' first.`.
- System health: `systemctl is-system-running == running`, `0` failed units,
  `dmesg -l err,crit,alert,emerg` empty, `journalctl -b -p err` empty,
  `/sys/fs/pstore/` empty.
- Boot default: `sudo strings -el /boot/ubootefi.var` shows
  `LoaderEntryDefault=debian-s10.conf` and no `LoaderEntryOneShot`
  (md5 `c9e9d904eae5f593dbe5621390ccee12`).
- `/boot/loader/entries/` contains exactly `3` files:
  `debian-s10.conf`, `pmos-s10-prod-c08cce262.conf`, `safemode.conf`.
  The temporary `debian-s10-test.conf` entry and the
  `initramfs-7.3.8-gf5f4122be0a6-test-fw` initramfs were removed after this
  boot was proven.
