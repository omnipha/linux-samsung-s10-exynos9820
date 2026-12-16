#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Offline tests for patch-init-functions-2nd.py and patched resize helpers (#486)."""

from __future__ import annotations

import importlib.util
import os
from pathlib import Path
import stat
import subprocess
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
PATCHER_PATH = HERE / "patch-init-functions-2nd.py"

SPEC = importlib.util.spec_from_file_location("patch_init_functions_2nd", PATCHER_PATH)
assert SPEC is not None and SPEC.loader is not None
PATCHER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PATCHER)

UPSTREAM_EXCERPT = """#!/bin/busybox ash
resize_root_partition() {
\tlocal partition

\tfind_root_partition partition

\t# Do not resize the installer partition
\tif [ "$(blkid --label pmOS_install)" = "$partition" ]; then
\t\techo "Resize root partition: skipped (on-device installer)"
\t\treturn
\tfi

\tlocal resize_dev="" check_dev="" partnum=2

\tif [ -n "$SUBPARTITION_LOOP" ]; then
\t\t#
\t\tresize_dev="$SUBPARTITION_LOOP"
\t\tcheck_dev="$SUBPARTITION_LOOP"
\telif [ "$force_partition_resize" = "y" ]; then
\t\tcheck_dev="$(echo "$partition" | sed -E 's/p?2$//')"
\t\tresize_dev="$check_dev"
\telif [ -n "$deviceinfo_cgpt_kpart" ]; then
\t\tcheck_dev="$(echo "$partition" | sed -E 's/p?3$//')"
\t\tresize_dev="$check_dev"
\t\tpartnum=3
\telse
\t\techo "Unable to resize root partition: failed to find qualifying partition"
\t\treturn
\tfi

\t# Resize if needed
\tif has_unallocated_space "$check_dev"; then
\t\techo "Resize root partition ($partition)"
\t\tparted -f -s "$resize_dev" resizepart "$partnum" 100%
\t\tpartprobe
\telse
\t\techo "Not resizing root partition ($partition): no free space left"
\tfi
}

# resize2fs, resize.f2fs, and xfs_growfs are too big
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
\t\t\t;;
\t\t*) echo "WARNING: Can not resize '$type' filesystem ($partition)." ;;
\tesac
}
"""


def _find_any_block_device() -> str | None:
    dev = Path("/dev")
    if not dev.is_dir():
        return None
    for cand in sorted(dev.iterdir()):
        try:
            st = cand.stat()
        except OSError:
            continue
        if stat.S_ISBLK(st.st_mode):
            return str(cand)
    return None


class TestInitramfsResizePatch(unittest.TestCase):
    def test_patch_syntax_and_idempotency(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            target = Path(tmp) / "init_functions_2nd.sh"
            target.write_text(UPSTREAM_EXCERPT, encoding="utf-8")
            target.chmod(0o644)

            rc1 = PATCHER.main([str(target)])
            self.assertEqual(rc1, 0)
            patched = target.read_text(encoding="utf-8")
            self.assertIn(PATCHER.PATCH_MARKER, patched)
            self.assertIn("ext4_needs_resize()", patched)
            self.assertEqual(target.stat().st_mode & 0o777, 0o644)

            syntax = subprocess.run(
                ["sh", "-n", str(target)],
                check=False,
                capture_output=True,
                text=True,
            )
            self.assertEqual(syntax.returncode, 0, syntax.stderr)

            # Second run must be an idempotent no-op.
            rc2 = PATCHER.main([str(target)])
            self.assertEqual(rc2, 0)
            self.assertEqual(target.read_text(encoding="utf-8"), patched)

    def test_unexpected_input_raises(self) -> None:
        with self.assertRaises(ValueError):
            PATCHER.patch_text("#!/bin/sh\necho nothing\n")

    def _run_shell_case(
        self,
        *,
        partition: str,
        part_bytes: str,
        blkid_export: str,
        e2fsck_f_rc: int = 0,
        subpartition_loop: str = "",
        call: str,
    ) -> tuple[subprocess.CompletedProcess[str], str]:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            patched_script = root / "init_functions_2nd.sh"
            patched_script.write_text(
                PATCHER.patch_text(UPSTREAM_EXCERPT)[0], encoding="utf-8"
            )
            bin_dir = root / "bin"
            bin_dir.mkdir()
            calls_log = root / "calls.log"
            calls_log.write_text("", encoding="utf-8")

            (bin_dir / "blkid").write_text(
                f"""#!/bin/sh
if [ "$1" = "--label" ]; then
    exit 1
fi
if [ "$1" = "-p" ] && [ "$2" = "-o" ] && [ "$3" = "export" ]; then
    cat <<'BLKID_EOF'
{blkid_export}
BLKID_EOF
    exit 0
fi
exit 0
""",
                encoding="utf-8",
            )
            (bin_dir / "blockdev").write_text(
                f"""#!/bin/sh
echo "blockdev $*" >> "{calls_log}"
echo "{part_bytes}"
""",
                encoding="utf-8",
            )
            (bin_dir / "e2fsck").write_text(
                f"""#!/bin/sh
echo "e2fsck $*" >> "{calls_log}"
if [ "$1" = "-f" ]; then
    exit {e2fsck_f_rc}
fi
exit 0
""",
                encoding="utf-8",
            )
            for cmd in ("resize2fs", "modprobe", "parted", "partprobe", "touch"):
                (bin_dir / cmd).write_text(
                    f'#!/bin/sh\necho "{cmd} $*" >> "{calls_log}"\n',
                    encoding="utf-8",
                )
            for tool in bin_dir.iterdir():
                tool.chmod(0o755)

            harness = root / "run.sh"
            harness.write_text(
                f"""#!/bin/sh
set -u
SUBPARTITION_LOOP="{subpartition_loop}"
force_partition_resize=""
deviceinfo_cgpt_kpart=""
find_root_partition() {{
    eval "$1='{partition}'"
}}
check_filesystem() {{
    echo "check_filesystem $1" >> "{calls_log}"
}}
get_partition_type() {{
    echo "ext4"
}}
has_unallocated_space() {{
    return 0
}}
. "{patched_script}"
{call}
""",
                encoding="utf-8",
            )

            env = os.environ.copy()
            env["PATH"] = f"{bin_dir}:{env.get('PATH', '/usr/bin:/bin')}"
            proc = subprocess.run(
                ["sh", str(harness)],
                env=env,
                check=False,
                capture_output=True,
                text=True,
            )
            return proc, calls_log.read_text(encoding="utf-8")

    def test_resize_root_partition_skips_direct_block_dev(self) -> None:
        blk_dev = _find_any_block_device()
        if blk_dev is None:
            self.skipTest("no block device node visible in /dev")

        proc, calls = self._run_shell_case(
            partition=blk_dev,
            part_bytes="1012689514496",
            blkid_export="",
            call="resize_root_partition",
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn(f"Resize root partition: skipped (direct partition {blk_dev})", proc.stdout)
        self.assertNotIn("Unable to resize root partition", proc.stdout)
        self.assertNotIn("parted", calls)

    def test_resize_root_partition_missing_dev_still_reports(self) -> None:
        proc, calls = self._run_shell_case(
            partition="/nonexistent/dev/sda99",
            part_bytes="0",
            blkid_export="",
            call="resize_root_partition",
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("Unable to resize root partition: failed to find qualifying partition", proc.stdout)
        self.assertNotIn("parted", calls)

    def test_resize_root_partition_subpartition_unchanged(self) -> None:
        proc, calls = self._run_shell_case(
            partition="/dev/loop0p2",
            part_bytes="0",
            blkid_export="",
            subpartition_loop="/dev/loop0",
            call="resize_root_partition",
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("parted -f -s /dev/loop0 resizepart 2 100%", calls)

    def test_ext4_full_size_skips_resize2fs(self) -> None:
        proc, calls = self._run_shell_case(
            partition="/dev/sda32",
            part_bytes="1012689516544",  # +2048 B unaligned slack (< 4096 B)
            blkid_export="FSBLOCKSIZE=4096\nFSSIZE=1012689514496\n",
            call="resize_root_filesystem",
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("check_filesystem /dev/sda32", calls)
        self.assertNotIn("resize2fs", calls)
        self.assertIn("Not resizing 'ext4' root filesystem (/dev/sda32): already at full size", proc.stdout)

    def test_ext4_smaller_runs_e2fsck_f_then_resize2fs(self) -> None:
        proc, calls = self._run_shell_case(
            partition="/dev/sda32",
            part_bytes="1012689514496",
            blkid_export="FSBLOCKSIZE=4096\nFSSIZE=536870912000\n",
            call="resize_root_filesystem",
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("e2fsck -f -p /dev/sda32", calls)
        self.assertIn("resize2fs /dev/sda32", calls)

    def test_ext4_e2fsck_fatal_skips_resize2fs(self) -> None:
        proc, calls = self._run_shell_case(
            partition="/dev/sda32",
            part_bytes="1012689514496",
            blkid_export="FSBLOCKSIZE=4096\nFSSIZE=536870912000\n",
            e2fsck_f_rc=4,
            call="resize_root_filesystem",
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("e2fsck -f -p /dev/sda32", calls)
        self.assertNotIn("resize2fs", calls)
        self.assertIn("ERROR: e2fsck -f failed (4)", proc.stdout)


if __name__ == "__main__":
    unittest.main()
