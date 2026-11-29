# Initramfs note for the on-boot camera capture

The `-ENOENT` probe failure in issue #66 is the missing runtime table in the
initramfs: `s5k-cis` reads `samsung/s10/s5k2l4.s5k` with
`request_firmware_direct()` while the boot still runs from the initramfs, and
the packed initramfs did not contain `usr/lib/firmware/samsung/s10/s5k2l4.s5k`
(verified by listing the archive: only `brcm/` and `regulatory.db` are
present). After `switch_root`, the same table is available from the rootfs at
`/lib/firmware`, which is why a manual `modprobe -r s5k-cis && modprobe
s5k-cis` probes cleanly.

Remedy when packing an initramfs for a camera-capable kernel: include the
GPL-licensed table from the repository at
`usr/lib/firmware/samsung/s10/s5k2l4.s5k` (sha256
`b9a47b96c8068aebd0d386c942a53f63c78a17218edb08969374dad395a61239`), keep
`xz --check=crc32` (the in-kernel XZ decoder rejects CRC64), and keep the
sensor reload in `s5k2l4-capture-onboot` as the safety net.
