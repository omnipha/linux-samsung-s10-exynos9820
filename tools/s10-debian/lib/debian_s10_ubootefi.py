"""Parser, serializer, and validation helpers for U-Boot EFI var files (/boot/ubootefi.var).

Format (U-Boot struct efi_var_file + struct efi_var_entry):
  Header (24 bytes):
    - uint64 reserved (0)
    - 8-byte magic: b"UbEfiVa\\x01"
    - uint32 total_length (bytes)
    - uint32 crc32 (IEEE CRC-32 over bytes[24:])
  Entries (starting at offset 24, each padded to 8-byte alignment):
    - uint32 data_len
    - uint32 attr (e.g. 0x7 = NV | BS | RT)
    - uint64 time
    - 16-byte GUID (mixed-endian uuid.UUID.bytes_le)
    - UTF-16LE NUL-terminated variable name
    - data_len bytes of variable value
    - 0..7 zero bytes to align total body offset to 8 bytes
"""

from __future__ import annotations

from dataclasses import dataclass
from datetime import datetime, timezone
import hashlib
import os
from pathlib import Path
import struct
import uuid
import zlib

MAGIC = b"UbEfiVa\x01"
HEADER_FMT = "<Q8sII"
HEADER_SIZE = struct.calcsize(HEADER_FMT)  # 24
ENTRY_HDR_FMT = "<IIQ16s"
ENTRY_HDR_SIZE = struct.calcsize(ENTRY_HDR_FMT)  # 32

SD_LOADER_GUID = uuid.UUID("4a67b082-0a4c-41cf-b6c7-440b29bb8c4f")
EFI_GLOBAL_VARIABLE_GUID = uuid.UUID("8be4df61-93ca-11d2-aa0d-00e098032b8c")
EFI_VAR_NV_BS_RT = 0x00000007

DEFAULT_VAR_PATH = Path("/boot/ubootefi.var")
DEFAULT_LOADER_CONF = Path("/boot/loader/loader.conf")
DEFAULT_ENTRIES_DIR = Path("/boot/loader/entries")

DEBIAN_ENTRY = "debian-s10.conf"
NURA_PROD_ENTRY = "pmos-s10-prod-c08cce262.conf"
SAFEMODE_ENTRY = "safemode.conf"


@dataclass(frozen=True)
class EfiVarEntry:
    """Single EFI variable record from ubootefi.var."""

    name: str
    guid: uuid.UUID
    attr: int
    time: int
    data: bytes


def encode_utf16_str(value: str) -> bytes:
    """Encode a string as NUL-terminated UTF-16LE bytes."""
    return (value + "\x00").encode("utf-16-le")


def decode_utf16_str(data: bytes) -> str:
    """Decode NUL-terminated UTF-16LE bytes into a Python string."""
    if len(data) % 2 != 0:
        raise ValueError(f"UTF-16LE payload has odd byte length ({len(data)})")
    return data.decode("utf-16-le").rstrip("\x00")


def parse_varfile(blob: bytes) -> tuple[int, list[EfiVarEntry]]:
    """Parse and validate a ubootefi.var binary blob."""
    if len(blob) < HEADER_SIZE:
        raise ValueError(f"ubootefi.var too short: {len(blob)} < {HEADER_SIZE}")
    reserved, magic, total_len, crc = struct.unpack_from(HEADER_FMT, blob, 0)
    if magic != MAGIC:
        raise ValueError(f"invalid magic: {magic!r} (expected {MAGIC!r})")
    if total_len != len(blob):
        raise ValueError(f"length mismatch: header={total_len}, actual={len(blob)}")
    calc_crc = zlib.crc32(blob[HEADER_SIZE:]) & 0xFFFFFFFF
    if crc != calc_crc:
        raise ValueError(f"CRC32 mismatch: header=0x{crc:08x}, calc=0x{calc_crc:08x}")

    entries: list[EfiVarEntry] = []
    pos = HEADER_SIZE
    while pos < len(blob):
        if pos + ENTRY_HDR_SIZE > len(blob):
            raise ValueError(f"truncated entry header at offset {pos}")
        data_len, attr, time_val, guid_bytes = struct.unpack_from(ENTRY_HDR_FMT, blob, pos)
        pos += ENTRY_HDR_SIZE

        end = pos
        while end + 1 < len(blob) and blob[end : end + 2] != b"\x00\x00":
            end += 2
        if end + 1 >= len(blob):
            raise ValueError(f"unterminated UTF-16LE variable name at offset {pos}")
        name = blob[pos:end].decode("utf-16-le")
        pos = end + 2

        if pos + data_len > len(blob):
            raise ValueError(f"truncated data for variable {name!r} at offset {pos}")
        data = blob[pos : pos + data_len]
        pos += data_len

        aligned = (pos + 7) & ~7
        if aligned > len(blob):
            raise ValueError(f"truncated 8-byte padding after {name!r}")
        pos = aligned

        entries.append(
            EfiVarEntry(
                name=name,
                guid=uuid.UUID(bytes_le=guid_bytes),
                attr=attr,
                time=time_val,
                data=data,
            )
        )

    return reserved, entries


def serialize_varfile(reserved: int, entries: list[EfiVarEntry]) -> bytes:
    """Serialize EFI variable entries back into a ubootefi.var binary blob."""
    body = bytearray()
    for entry in entries:
        name_bytes = encode_utf16_str(entry.name)
        hdr = struct.pack(
            ENTRY_HDR_FMT,
            len(entry.data),
            entry.attr,
            entry.time,
            entry.guid.bytes_le,
        )
        body.extend(hdr)
        body.extend(name_bytes)
        body.extend(entry.data)
        pad = (-len(body)) & 7
        if pad:
            body.extend(b"\x00" * pad)

    total_len = HEADER_SIZE + len(body)
    crc = zlib.crc32(body) & 0xFFFFFFFF
    file_hdr = struct.pack(HEADER_FMT, reserved, MAGIC, total_len, crc)
    return file_hdr + bytes(body)


def get_var(
    entries: list[EfiVarEntry],
    name: str,
    guid: uuid.UUID = SD_LOADER_GUID,
) -> EfiVarEntry | None:
    """Find a variable by name and GUID."""
    for entry in entries:
        if entry.name == name and entry.guid == guid:
            return entry
    return None


def set_var(
    entries: list[EfiVarEntry],
    name: str,
    data: bytes,
    guid: uuid.UUID = SD_LOADER_GUID,
    attr: int = EFI_VAR_NV_BS_RT,
) -> list[EfiVarEntry]:
    """Return a new entry list with (name, guid) updated or appended."""
    updated: list[EfiVarEntry] = []
    replaced = False
    for entry in entries:
        if entry.name == name and entry.guid == guid:
            if not replaced:
                updated.append(
                    EfiVarEntry(name=name, guid=guid, attr=attr, time=0, data=data)
                )
                replaced = True
        else:
            updated.append(entry)
    if not replaced:
        updated.append(EfiVarEntry(name=name, guid=guid, attr=attr, time=0, data=data))
    return updated


def remove_var(
    entries: list[EfiVarEntry],
    name: str,
    guid: uuid.UUID = SD_LOADER_GUID,
) -> list[EfiVarEntry]:
    """Return a new entry list without (name, guid)."""
    return [e for e in entries if not (e.name == name and e.guid == guid)]


def md5_bytes(blob: bytes) -> str:
    """Return hexadecimal MD5 digest of bytes."""
    return hashlib.md5(blob).hexdigest()


def atomic_write_bytes(path: Path, payload: bytes) -> None:
    """Atomically write bytes to path using temp file + fsync + os.replace."""
    tmp = path.with_name(f".{path.name}.tmp.{os.getpid()}")
    with open(tmp, "wb") as fh:
        fh.write(payload)
        fh.flush()
        os.fsync(fh.fileno())
    os.replace(tmp, path)
    dir_fd = os.open(path.parent, os.O_RDONLY)
    try:
        os.fsync(dir_fd)
    finally:
        os.close(dir_fd)


def make_dated_backup(var_path: Path) -> Path:
    """Create a dated backup of var_path (without colons for vfat compatibility)."""
    raw = var_path.read_bytes()
    parse_varfile(raw)  # verify integrity before backing up
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    candidate = var_path.with_name(f"{var_path.name}.bak-{stamp}")
    suffix = 1
    while candidate.exists():
        candidate = var_path.with_name(f"{var_path.name}.bak-{stamp}.{suffix}")
        suffix += 1
    atomic_write_bytes(candidate, raw)
    return candidate


def read_loader_state(
    loader_conf: Path = DEFAULT_LOADER_CONF,
    entries_dir: Path = DEFAULT_ENTRIES_DIR,
) -> dict[str, object]:
    """Read-only inspection of loader.conf and /boot/loader/entries/*.conf."""
    default_entry = None
    timeout = None
    console_mode = None
    if loader_conf.is_file():
        for raw_line in loader_conf.read_text(encoding="utf-8", errors="replace").splitlines():
            line = raw_line.split("#", 1)[0].strip()
            if not line:
                continue
            parts = line.split(None, 1)
            key = parts[0]
            val = parts[1].strip() if len(parts) > 1 else ""
            if key == "default":
                default_entry = val
            elif key == "timeout":
                timeout = val
            elif key == "console-mode":
                console_mode = val

    entries: list[str] = []
    if entries_dir.is_dir():
        entries = sorted(p.name for p in entries_dir.glob("*.conf") if p.is_file())

    return {
        "loader_conf_default": default_entry,
        "timeout": timeout,
        "console_mode": console_mode,
        "entries": entries,
    }


def format_var_summary(entries: list[EfiVarEntry]) -> list[str]:
    """Format parsed EFI variable summaries for display."""
    lines: list[str] = []
    for entry in entries:
        if entry.guid == SD_LOADER_GUID and entry.name.startswith("Loader"):
            val_repr = repr(decode_utf16_str(entry.data))
        else:
            val_repr = f"<{len(entry.data)} bytes>"
        lines.append(
            f"  - {entry.name} (guid={entry.guid}, attr=0x{entry.attr:x}, len={len(entry.data)}): {val_repr}"
        )
    return lines


def effective_default(entries: list[EfiVarEntry], loader_state: dict[str, object]) -> str | None:
    """Compute effective systemd-boot default entry from LoaderEntryDefault or loader.conf."""
    var_default = get_var(entries, "LoaderEntryDefault", SD_LOADER_GUID)
    if var_default is not None:
        return decode_utf16_str(var_default.data)
    val = loader_state.get("loader_conf_default")
    return str(val) if val is not None else None
