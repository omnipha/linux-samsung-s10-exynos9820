# Initramfs Root Resize Fix (`#486`)

Patches `init_functions_2nd.sh` inside packed `beyond2lte` initramfs archives
(`tools/s10-camera/s10-pack-initramfs` -> `patch-init-functions-2nd.py`) to
eliminate two spurious per-boot errors on direct GPT `pmOS_root` (`/dev/sda32`):

1. `resize_root_partition()` skips direct block devices cleanly instead of
   logging `Unable to resize root partition: failed to find qualifying partition`.
2. `resize_root_filesystem()` checks `ext4` `FSSIZE`/`FSBLOCKSIZE` (`blkid -p`)
   against `blockdev --getsize64`, skips `resize2fs` when already at full
   usable size, and runs `e2fsck -f -p` before `resize2fs` when growth is needed.

## Test

```sh
make -C tools/s10-debian/initramfs-resize test
```
