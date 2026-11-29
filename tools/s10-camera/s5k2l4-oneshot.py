#!/usr/bin/env python3
"""One-shot boot entry helper for systemd-boot on beyond2lte.

The bootloader reads its default and one-shot entries from the U-Boot
variable dump /boot/ubootefi.var.  The dump is a container:

    offset 0   8 bytes reserved
    offset 8   8 bytes magic ("UbEfiVa")
    offset 16  4 bytes total length of the file
    offset 20  4 bytes CRC32 over bytes 24 .. total length
    offset 24  variable entries

Every entry is a UEFI variable: 4 bytes data size, 4 bytes attributes,
8 bytes time stamp, 16 bytes GUID, the UTF-16 name, the UTF-16 data and
padding to an 8 byte boundary.

This tool appends a LoaderEntryOneShot variable pointing at a loader
entry, so the next boot runs that entry exactly once.  The default entry
in /boot/loader/loader.conf is not touched, and the tool can restore the
original dump.

Usage:
    s5k2l4-oneshot.py status
    s5k2l4-oneshot.py inject ENTRY.conf
    s5k2l4-oneshot.py restore

SPDX-License-Identifier: GPL-2.0
"""

import struct
import sys
import zlib

VAR_FILE = "/boot/ubootefi.var"
BACKUP = "/boot/ubootefi.var.orig"
HEADER = 24
LOADER_GUID = bytes.fromhex("82b0674a4c0acf41b6c7440b29bb8c4f")
ATTR_NV_BS_RT = 0x7


def read(path):
    with open(path, "rb") as f:
        return f.read()


def parse(data):
    """Return (total_length, stored_crc, [(name, value), ...])."""
    _reserved, magic, total_len, crc = struct.unpack_from("<8s8sII", data, 0)
    if not magic.startswith(b"UbEfiVa"):
        raise SystemExit("not an U-Boot variable dump: bad magic")
    if zlib.crc32(data[HEADER:total_len]) != crc:
        raise SystemExit("CRC32 mismatch, refusing to touch the file")
    entries = []
    off = HEADER
    while off < total_len:
        size, _attr, _time = struct.unpack_from("<IIQ", data, off)
        pos = off + 32
        name = b""
        while pos < total_len:
            ch = data[pos:pos + 2]
            pos += 2
            if ch == b"\x00\x00":
                break
            name += ch
        value = data[pos:pos + size]
        entries.append((name.decode("utf-16le", "replace"), value))
        off = (pos + size + 7) & ~7
    return total_len, crc, entries


def build_entry(name, value_text):
    name_bytes = name.encode("utf-16le") + b"\x00\x00"
    value = value_text.encode("utf-16le") + b"\x00\x00"
    entry = struct.pack("<IIQ16s", len(value), ATTR_NV_BS_RT, 0, LOADER_GUID)
    entry += name_bytes + value
    entry += b"\x00" * (((len(entry) + 7) & ~7) - len(entry))
    return entry


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    action = sys.argv[1]

    if action == "status":
        total_len, crc, entries = parse(read(VAR_FILE))
        print("total_length=%d crc32=%#010x" % (total_len, crc))
        for name, value in entries:
            text = value.decode("utf-16le", "replace").rstrip("\x00")
            print("%s=%s" % (name, text))
        return

    if action == "inject":
        if len(sys.argv) < 3:
            raise SystemExit("inject needs a loader entry id, e.g. pmos-mb007.conf")
        entry_id = sys.argv[2]
        original = read(VAR_FILE)
        _total_len, _crc, entries = parse(original)
        if any(n == "LoaderEntryOneShot" for n, _v in entries):
            print("LoaderEntryOneShot already present, nothing to do")
            return
        with open(BACKUP, "wb") as f:
            f.write(original)
        payload = original[HEADER:] + build_entry("LoaderEntryOneShot", entry_id)
        header = struct.pack("<8s8sII", original[:8], original[8:16],
                              HEADER + len(payload),
                              zlib.crc32(payload))
        with open(VAR_FILE, "wb") as f:
            f.write(header + payload)
        print("injected LoaderEntryOneShot=%s (backup at %s)" % (entry_id, BACKUP))
        return

    if action == "restore":
        with open(BACKUP, "rb") as f:
            original = f.read()
        with open(VAR_FILE, "wb") as f:
            f.write(original)
        print("restored %s from %s" % (VAR_FILE, BACKUP))
        return

    raise SystemExit("unknown action %s" % action)


if __name__ == "__main__":
    main()
