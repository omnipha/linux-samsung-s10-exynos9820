#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Generate S10S5K1 runtime register-table containers from GPL Samsung CIS headers.

Supported input files come from LineageOS/android_kernel_samsung_exynos9820
commit 4bcfb0263b21b553760a3bdce542452db3184820 (GPL-2.0, Copyright Samsung
Electronics Co., Ltd.), located under:
  drivers/media/platform/exynos/fimc-is2/sensor/module_framework/cis/

Usage:
  tools/s10-camera/gen-s5k-firmware.py --model s5k3j1 \
      --input /path/to/fimc-is-cis-3j1-setA.h \
      --output firmware/samsung/s10/s5k3j1.s5k
"""

import argparse
import hashlib
import re
import struct
import sys
from pathlib import Path

CONTAINER_MAGIC = b"S10S5K1\0"
CONTAINER_VERSION = 1

OP_DELAY = 0xFFFF
OP_BURST = 0xFFFE
MAX_DELAY_US = 65000

TABLE_GLOBAL = 0
TABLE_MASTER = 1
TABLE_MODE_BASE = 0x100

MODELS = {
    "s5k2l4": {
        "model_id": 0x20C4,
        "revision": 0xA102,
        "input_file": "fimc-is-cis-2l4-setA.h",
        "input_sha256": "858bcedcff68dcd4671a09234a959a36a82ded6b5903ca6f07fa448c95362c7b",
        "output_sha256": "b9a47b96c8068aebd0d386c942a53f63c78a17218edb08969374dad395a61239",
        "tables": [
            (TABLE_GLOBAL, ["sensor_2l4_setfile_A_Reset_TnP", "sensor_2l4_setfile_A_Global"]),
            (
                TABLE_MODE_BASE + 0,
                [
                    "sensor_2l4_setfile_A_4032x3024_30fps",
                    "sensor_2l4_setfile_A_mipi_FULL_923_mhz",
                    ("0xFCFC", "0x4000", "0x02"),
                    ("0x021E", "0x0000", "0x02"),
                ],
            ),
            (TABLE_MODE_BASE + 1, ["sensor_2l4_setfile_A_2016x1512_30fps"]),
        ],
    },
    "s5k3j1": {
        "model_id": 0x30A1,
        "revision": 0xA101,
        "input_file": "fimc-is-cis-3j1-setA.h",
        "input_sha256": "400fb51211eea00dc9d99c93657d750e72d4f9a156ba7f134a9770374badffe2",
        "output_sha256": "ef8decfa6393ee9729d725e5fb2aa366391accde0d8bc24ac309041320c85c89",
        "tables": [
            (TABLE_GLOBAL, ["sensor_3j1_setfile_A_Global"]),
            (TABLE_MODE_BASE + 0, ["sensor_3j1_setfile_A_3648x2736_30fps_nonPD"]),
            (TABLE_MODE_BASE + 1, ["sensor_3j1_setfile_A_1824x1368_30fps_nonPD"]),
            (TABLE_MASTER, [("0x0A70", "0x0001", "0x02"), ("0x0A72", "0x0100", "0x02")]),
        ],
    },
    "s5k3p9": {
        "model_id": 0x3109,
        "revision": 0xA101,
        "input_file": "fimc-is-cis-3p9-setA.h",
        "input_sha256": "59e9e8cb37226cf3b25400e3180f6a0ab8d96ceada3164a0b3fa5a89156afac5",
        "output_sha256": "f56935e8759196c668a24cefb4fae101b1bfb12ba5b4dfecd48fd32d5da2a969",
        "tables": [
            (TABLE_GLOBAL, ["sensor_3p9_setfile_A_Global"]),
            (TABLE_MODE_BASE + 0, ["sensor_3p9_setfile_A_4608x3456_30fps"]),
            (TABLE_MODE_BASE + 1, ["sensor_3p9_setfile_A_2304x1728_60fps"]),
            (TABLE_MASTER, ["sensor_3p9_setfile_A_dualsync_Master"]),
        ],
    },
    "s5k3m3": {
        "model_id": 0x30D3,
        "revision": 0xA301,
        "input_file": "fimc-is-cis-3m3-setA.h",
        "input_sha256": "f1f2c003e0dee60525a6b5bfe35a17a06969d56aa090102f5479fb0ab6130c34",
        "output_sha256": "d7241d42d337511c98c7bc51a1d2f5aa3ba9fea4c21f04242f83cb2dc9dc5134",
        "tables": [
            (TABLE_GLOBAL, ["sensor_3m3_setfile_A_Global"]),
            (TABLE_MODE_BASE + 0, ["sensor_3m3_setfile_A_4032x3024_30fps"]),
            (TABLE_MODE_BASE + 1, ["sensor_3m3_setfile_A_2016x1512_30fps"]),
        ],
    },
    "s5k4ha": {
        "model_id": 0x48AB,
        "revision": 0x0000,
        "input_file": "fimc-is-cis-4ha-setA.h",
        "input_sha256": "1251d34578f6bcbc08e79e3eb910b53e5279d9841217eee066235a31531dd797",
        "output_sha256": "6748c778328938f2221e6c2ed869be800153f02f72fa40ef99bc31c31cf66deb",
        "tables": [
            (TABLE_GLOBAL, ["sensor_4ha_setfile_A_Global"]),
            (TABLE_MODE_BASE + 0, ["sensor_4ha_setfile_A_3104x2326_24fps"]),
            (TABLE_MODE_BASE + 1, ["sensor_4ha_setfile_A_768x576_120fps"]),
        ],
    },
}


def strip_c_comments(src: str) -> str:
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.DOTALL)
    return re.sub(r"//[^\n]*", "", src)


def extract_u32_triples(header_text: str, symbol: str) -> list[tuple[str, str, str]]:
    pattern = r"const\s+u32\s+" + re.escape(symbol) + r"\[\]\s*=\s*\{(.*?)\n\};"
    match = re.search(pattern, header_text, flags=re.DOTALL)
    if not match:
        raise ValueError(f"symbol {symbol} not found in input header")
    body = strip_c_comments(match.group(1))
    tokens = [tok.strip() for tok in body.split(",") if tok.strip()]
    if len(tokens) % 3 != 0:
        raise ValueError(f"{symbol}: {len(tokens)} tokens is not divisible by 3")
    return [(tokens[i], tokens[i + 1], tokens[i + 2]) for i in range(0, len(tokens), 3)]


def encode_triples(
    triples: list[tuple[str, str, str]], bursts: list[bytearray]
) -> list[tuple[int, int, int]]:
    ops: list[tuple[int, int, int]] = []
    active_burst: bytearray | None = None

    for reg_tok, val_tok, width_tok in triples:
        val = int(val_tok, 0)
        width = int(width_tok, 0)

        if reg_tok == "I2C_MODE_DELAY":
            if width != 0 or not (0 <= val <= MAX_DELAY_US):
                raise ValueError(f"invalid delay op: val={val} width={width}")
            active_burst = None
            ops.append((OP_DELAY, val, 0))
        elif reg_tok == "I2C_MODE_BURST_ADDR":
            if width != 2 or active_burst is not None:
                raise ValueError(f"unexpected burst address: val={val:#x} width={width}")
            active_burst = bytearray([(val >> 8) & 0xFF, val & 0xFF])
            bursts.append(active_burst)
            ops.append((OP_BURST, len(bursts) - 1, 0))
        elif reg_tok == "I2C_MODE_BURST_DATA":
            if width != 2 or active_burst is None:
                raise ValueError(f"unexpected burst data: val={val:#x} width={width}")
            active_burst.extend([(val >> 8) & 0xFF, val & 0xFF])
        else:
            active_burst = None
            reg = int(reg_tok, 0)
            if width not in (1, 2) or reg >= OP_BURST or val >= (1 << (8 * width)):
                raise ValueError(f"invalid register op: reg={reg:#x} val={val:#x} width={width}")
            ops.append((reg, val, width))

    return ops


def pack_container(
    model_id: int,
    revision: int,
    tables: list[tuple[int, list[tuple[int, int, int]]]],
    bursts: list[bytearray],
) -> bytes:
    header_size = 24
    cursor = header_size + 12 * len(tables) + 8 * len(bursts)
    descriptors = bytearray()
    payload = bytearray()

    for table_id, ops in tables:
        descriptors.extend(struct.pack("<HHII", table_id, 0, cursor, len(ops)))
        table_bytes = b"".join(struct.pack("<HHB", reg, val, width) for reg, val, width in ops)
        payload.extend(table_bytes)
        cursor += len(table_bytes)

    for burst in bursts:
        descriptors.extend(struct.pack("<II", cursor, len(burst)))
        payload.extend(burst)
        cursor += len(burst)

    header = struct.pack(
        "<8s6HI",
        CONTAINER_MAGIC,
        CONTAINER_VERSION,
        model_id,
        revision,
        len(tables),
        len(bursts),
        0,
        cursor,
    )
    return bytes(header + descriptors + payload)


def build_model(model_name: str, input_path: Path) -> bytes:
    spec = MODELS[model_name]
    raw = input_path.read_bytes()
    in_digest = hashlib.sha256(raw).hexdigest()
    if in_digest != spec["input_sha256"]:
        raise ValueError(
            f"{input_path}: SHA-256 mismatch: got {in_digest}, expected {spec['input_sha256']}"
        )

    header_text = raw.decode("utf-8")
    bursts: list[bytearray] = []
    packed_tables: list[tuple[int, list[tuple[int, int, int]]]] = []

    for table_id, items in spec["tables"]:
        ops: list[tuple[int, int, int]] = []
        for item in items:
            if isinstance(item, tuple):
                triples = [item]
            else:
                triples = extract_u32_triples(header_text, item)
            ops.extend(encode_triples(triples, bursts))
        packed_tables.append((table_id, ops))

    container = pack_container(spec["model_id"], spec["revision"], packed_tables, bursts)
    out_digest = hashlib.sha256(container).hexdigest()
    if out_digest != spec["output_sha256"]:
        raise ValueError(
            f"{model_name}: output SHA-256 mismatch: got {out_digest}, expected {spec['output_sha256']}"
        )
    return container


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", required=True, choices=sorted(MODELS.keys()))
    parser.add_argument("--input", type=Path, required=True, help="Path to Samsung GPL setA header")
    parser.add_argument("--output", type=Path, required=True, help="Output .s5k container path")
    args = parser.parse_args()

    container = build_model(args.model, args.input)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(container)
    digest = hashlib.sha256(container).hexdigest()
    print(f"wrote {args.output} ({len(container)} bytes, sha256={digest})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
