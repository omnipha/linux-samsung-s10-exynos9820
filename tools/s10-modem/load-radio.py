#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
# Usage (root): load-radio.py [/dev/disk/by-partlabel/radio]
# Copies BOOT/MAIN/VSS from the Samsung radio TOC image into the modem_if shm via debugfs.
import os
import struct
import sys

DBG = '/sys/kernel/debug/s10cp/'
BASE = 0x40000000


def load_radio(radio_path='/dev/disk/by-partlabel/radio', rfs_root=None, dbg=DBG):
    """Copy BOOT/MAIN/VSS and optional NV data into s10cp shm and write sizes."""
    if rfs_root is None:
        rfs_root = os.environ.get('S10_MODEM_RFS_ROOT') or os.path.join(
            os.path.dirname(os.path.abspath(__file__)), 'rfs-root')
    with open(radio_path, 'rb') as src, open(os.path.join(dbg, 'shm'), 'r+b', buffering=0) as shm:
        hdr = src.read(0x20 + 8 * 32)
        assert hdr[:3] == b'TOC', 'no TOC'
        n = struct.unpack_from('<I', hdr, 0x1c)[0]
        sizes = {}
        for i in range(n):
            name, off, addr, size, crc, id_ = struct.unpack_from('<12sIIIII', hdr, 0x20 + 32 * i)
            name = name.rstrip(b'\0').decode()
            print(f'{name:8} file+{off:#x} addr={addr:#x} size={size:#x} id={id_}')
            if id_ not in (1, 2, 3) or not size:
                continue
            src.seek(off)
            shm.seek(addr - BASE)
            left = size
            while left:
                b = src.read(min(left, 1 << 20))
                assert b
                shm.write(b)
                left -= len(b)
            sizes[id_] = size
            print('  -> shm+%#x done' % (addr - BASE))
        # NV data (IMEI, calibration): the stock cbd copies efs/nv_data.bin to the TOC 'NV' region (CP 0x45600000, 1 MiB)
        nv = os.path.join(rfs_root, 'nv_data.bin')
        if os.path.exists(nv):
            with open(nv, 'rb') as nv_f:
                data = nv_f.read()[:0x100000]
            shm.seek(0x45600000 - BASE)
            shm.write(data)
            print('NV region loaded from', nv, len(data))
    with open(os.path.join(dbg, 'ctl'), 'w') as ctl:
        ctl.write('sizes %#x %#x\n' % (sizes[1], sizes[2]))
    return sizes


if __name__ == '__main__':
    load_radio(sys.argv[1] if len(sys.argv) > 1 else '/dev/disk/by-partlabel/radio')
