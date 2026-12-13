#!/usr/bin/env python3
"""Generate neutral baseline DNG Camera Profile (.dcp) files for samsung,beyond2lte.

Creates minimal valid little-endian DCP profiles (TIFF magic 0x4352 'RC') with
standard illuminant A (17) and D65 (21) colorimetric baseline matrices plus an
sRGB-like ProfileToneCurve. Per-sensor ColorChecker tuning can replace the
generated matrices once measured against reference targets.
"""

import argparse
import os
from pathlib import Path
import struct

TIFF_ASCII = 2
TIFF_SHORT = 3
TIFF_FLOAT = 11
TIFF_SRATIONAL = 10

TAG_UNIQUE_CAMERA_MODEL = 50708
TAG_COLOR_MATRIX_1 = 50721
TAG_COLOR_MATRIX_2 = 50722
TAG_CALIBRATION_ILLUMINANT_1 = 50778
TAG_CALIBRATION_ILLUMINANT_2 = 50779
TAG_PROFILE_TONE_CURVE = 50940
TAG_FORWARD_MATRIX_1 = 50964
TAG_FORWARD_MATRIX_2 = 50965

ILLUMINANT_STANDARD_A = 17
ILLUMINANT_D65 = 21

# CIE XYZ D50 -> linear sRGB (Bradford adaptation from D50 to D65)
XYZD50_TO_SRGB = (
    3.1338561, -1.6168667, -0.4906146,
    -0.9787684, 1.9161415, 0.0334540,
    0.0719453, -0.2289914, 1.4052427,
)

# CIE XYZ D65 -> linear sRGB (matches Megapixels matrix.h)
XYZD65_TO_SRGB = (
    3.2406, -1.5372, -0.4986,
    -0.9689, 1.8758, 0.0415,
    0.0557, -0.2040, 1.0570,
)

# Inv(XYZD50_TO_D65 * XYZD65_TO_SRGB): maps balanced linear RGB -> XYZ D50 so
# Megapixels GLSL preview shader cancels forward_matrix * XYZD50_to_D65 * XYZD65_to_sRGB -> I.
FORWARD_MATRIX_D50 = (
    0.4410100, 0.3663340, 0.1089860,
    0.2432110, 0.7143170, 0.0314550,
    0.0149630, 0.1327900, 0.7119000,
)

TONE_CURVE = (0.0, 0.0, 0.25, 0.54, 1.0, 1.0)
CAMERAS = ("rear", "front", "wide", "tele")
RATIONAL_SCALE = 10_000_000


def pack_srational(values: tuple[float, ...]) -> bytes:
    out = bytearray()
    for v in values:
        out.extend(struct.pack("<ii", round(v * RATIONAL_SCALE), RATIONAL_SCALE))
    return bytes(out)


def build_dcp(unique_model: str) -> bytes:
    """Build a little-endian DNG Camera Profile (.dcp) binary."""
    model_bytes = unique_model.encode("ascii") + b"\x00"
    tone_bytes = struct.pack(f"<{len(TONE_CURVE)}f", *TONE_CURVE)
    cm1_bytes = pack_srational(XYZD50_TO_SRGB)
    cm2_bytes = pack_srational(XYZD65_TO_SRGB)
    fm1_bytes = pack_srational(FORWARD_MATRIX_D50)
    fm2_bytes = pack_srational(FORWARD_MATRIX_D50)

    # Sort strictly by tag ID as required by TIFF/DNG specification.
    inline_tags = {
        TAG_CALIBRATION_ILLUMINANT_1: (TIFF_SHORT, 1, ILLUMINANT_STANDARD_A),
        TAG_CALIBRATION_ILLUMINANT_2: (TIFF_SHORT, 1, ILLUMINANT_D65),
    }
    payload_tags = {
        TAG_UNIQUE_CAMERA_MODEL: (TIFF_ASCII, len(model_bytes), model_bytes),
        TAG_COLOR_MATRIX_1: (TIFF_SRATIONAL, 9, cm1_bytes),
        TAG_COLOR_MATRIX_2: (TIFF_SRATIONAL, 9, cm2_bytes),
        TAG_PROFILE_TONE_CURVE: (TIFF_FLOAT, len(TONE_CURVE), tone_bytes),
        TAG_FORWARD_MATRIX_1: (TIFF_SRATIONAL, 9, fm1_bytes),
        TAG_FORWARD_MATRIX_2: (TIFF_SRATIONAL, 9, fm2_bytes),
    }

    all_tags = sorted(list(inline_tags) + list(payload_tags))
    ifd_offset = 8
    ifd_size = 2 + len(all_tags) * 12 + 4
    data_cursor = ifd_offset + ifd_size

    ifd = bytearray(struct.pack("<H", len(all_tags)))
    payload = bytearray()

    for tag in all_tags:
        if tag in inline_tags:
            typ, cnt, val = inline_tags[tag]
            ifd.extend(struct.pack("<HHII", tag, typ, cnt, val))
        else:
            typ, cnt, blob = payload_tags[tag]
            if len(blob) <= 4:
                val = struct.unpack("<I", blob.ljust(4, b"\x00"))[0]
            else:
                val = data_cursor
                payload.extend(blob)
                if len(blob) % 2:
                    payload.append(0)
                data_cursor = ifd_offset + ifd_size + len(payload)
            ifd.extend(struct.pack("<HHII", tag, typ, cnt, val))

    ifd.extend(struct.pack("<I", 0))  # next IFD offset = 0
    header = struct.pack("<2sHI", b"II", 0x4352, ifd_offset)
    return header + bytes(ifd) + bytes(payload)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--output-dir",
        type=Path,
        default=Path("/etc/megapixels/config"),
        help="Target directory for generated .dcp files (default: /etc/megapixels/config)",
    )
    args = parser.parse_args()
    args.output_dir.mkdir(parents=True, exist_ok=True)

    for cam in CAMERAS:
        name = f"samsung,beyond2lte,{cam}"
        out_path = args.output_dir / f"{name}.dcp"
        out_path.write_bytes(build_dcp(name))
        os.chmod(out_path, 0o644)
        print(f"Wrote {out_path} ({out_path.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
