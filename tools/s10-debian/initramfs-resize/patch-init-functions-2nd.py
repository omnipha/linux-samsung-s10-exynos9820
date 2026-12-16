#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Patch postmarketos-initramfs init_functions_2nd.sh for direct GPT root (#486).

Fixes two spurious per-boot errors when booting beyond2lte directly from a
pre-partitioned GPT root partition (/dev/sda32, pmOS_root):
1. resize_root_partition(): skip direct block partitions cleanly instead of
   logging "Unable to resize root partition: failed to find qualifying partition".
2. resize_root_filesystem(): skip resize2fs when ext4 FSSIZE already fills the
   usable block-aligned partition size, and run e2fsck -f -p before resize2fs
   when growth is actually needed.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import sys
import tempfile

PATCH_MARKER = "# s10-beyond2lte-initramfs-resize-v1"

OLD_PART_ELSE = """\telse
\t\techo "Unable to resize root partition: failed to find qualifying partition"
\t\treturn
\tfi"""

NEW_PART_ELSE = f"""\telif [ -b "$partition" ]; then
\t\t{PATCH_MARKER}
\t\t# Direct GPT/block partitions (e.g. /dev/sda32 on beyond2lte) without
\t\t# subpartitions or pmos.force-partition-resize do not resize the table.
\t\techo "Resize root partition: skipped (direct partition $partition)"
\t\treturn
\telse
\t\techo "Unable to resize root partition: failed to find qualifying partition"
\t\treturn
\tfi"""

OLD_FS_EXT4 = """# resize2fs, resize.f2fs, and xfs_growfs are too big
resize_root_filesystem() {
\tlocal partition

\tfind_root_partition partition
\ttouch /etc/mtab # see https://bugs.debian.org/cgi-bin/bugreport.cgi?bug=673323
\tcheck_filesystem "$partition"
\ttype="$(get_partition_type "$partition")"
\tcase "$type" in
\t\text4)
\t\t\techo "Resize 'ext4' root filesystem ($partition)"
\t\t\tmodprobe ext4
\t\t\tresize2fs "$partition"
\t\t\t;;"""

NEW_FS_EXT4 = f"""# resize2fs, resize.f2fs, and xfs_growfs are too big
{PATCH_MARKER}-ext4
ext4_needs_resize() {{
\tlocal partition="$1"
\tlocal fs_bsize="" fs_size="" part_bytes="" usable_bytes="" line=""

\tpart_bytes="$(blockdev --getsize64 "$partition" 2>/dev/null || true)"
\tcase "$part_bytes" in
\t\t""|*[!0-9]*) return 0 ;;
\tesac

\twhile IFS= read -r line; do
\t\tcase "$line" in
\t\t\tFSBLOCKSIZE=*) fs_bsize="${{line#FSBLOCKSIZE=}}" ;;
\t\t\tFSSIZE=*) fs_size="${{line#FSSIZE=}}" ;;
\t\tesac
\tdone <<EOF
$(blkid -p -o export "$partition" 2>/dev/null || true)
EOF

\tcase "$fs_bsize:$fs_size" in
\t\t*[!0-9:]*|:|*:|*:) return 0 ;;
\tesac
\tif [ "$fs_bsize" -le 0 ]; then
\t\treturn 0
\tfi

\tusable_bytes=$(( (part_bytes / fs_bsize) * fs_bsize ))
\t[ "$fs_size" -lt "$usable_bytes" ]
}}

resize_root_filesystem() {{
\tlocal partition rc=0

\tfind_root_partition partition
\ttouch /etc/mtab # see https://bugs.debian.org/cgi-bin/bugreport.cgi?bug=673323
\tcheck_filesystem "$partition"
\ttype="$(get_partition_type "$partition")"
\tcase "$type" in
\t\text4)
\t\t\tif ext4_needs_resize "$partition"; then
\t\t\t\techo "Resize 'ext4' root filesystem ($partition)"
\t\t\t\tmodprobe ext4
\t\t\t\tif e2fsck -f -p "$partition"; then
\t\t\t\t\tresize2fs "$partition"
\t\t\t\telse
\t\t\t\t\trc=$?
\t\t\t\t\tif [ "$rc" -le 3 ]; then
\t\t\t\t\t\tresize2fs "$partition"
\t\t\t\t\telse
\t\t\t\t\t\techo "ERROR: e2fsck -f failed ($rc); skipping resize2fs ($partition)"
\t\t\t\t\tfi
\t\t\t\tfi
\t\t\telse
\t\t\t\techo "Not resizing 'ext4' root filesystem ($partition): already at full size"
\t\t\tfi
\t\t\t;;"""


def patch_text(text: str) -> tuple[str, bool]:
    """Return (patched_text, changed). Raises ValueError on unexpected input."""
    has_part = PATCH_MARKER in text
    has_fs = f"{PATCH_MARKER}-ext4" in text
    if has_part and has_fs:
        return text, False

    out = text
    if not has_part:
        if OLD_PART_ELSE not in out:
            raise ValueError("unexpected resize_root_partition() layout")
        out = out.replace(OLD_PART_ELSE, NEW_PART_ELSE, 1)

    if not has_fs:
        if OLD_FS_EXT4 not in out:
            raise ValueError("unexpected resize_root_filesystem() layout")
        out = out.replace(OLD_FS_EXT4, NEW_FS_EXT4, 1)

    return out, True


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path, help="Path to init_functions_2nd.sh")
    args = parser.parse_args(argv)

    original = args.path.read_text(encoding="utf-8")
    patched, changed = patch_text(original)
    if not changed:
        return 0

    mode = args.path.stat().st_mode & 0o777
    fd, tmp_name = tempfile.mkstemp(
        prefix=".init_functions_2nd.", dir=str(args.path.parent)
    )
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            handle.write(patched)
        os.chmod(tmp_name, mode)
        os.replace(tmp_name, args.path)
    except BaseException:
        if os.path.exists(tmp_name):
            os.unlink(tmp_name)
        raise
    return 0


if __name__ == "__main__":
    sys.exit(main())
