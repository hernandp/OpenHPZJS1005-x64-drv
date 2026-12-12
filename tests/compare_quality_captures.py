# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSE in the repository root for license terms.
"""Compare one-page JZJZ captures offline using the Benteveo decoder."""

import argparse
from hashlib import sha256
from pathlib import Path
from struct import iter_unpack, unpack_from
import subprocess
from tempfile import TemporaryDirectory


MAX_CAPTURE_BYTES = 128 * 1024 * 1024
RECORD = ">IIIHH"
RECORD_BYTES = 16
ITEM = ">IHBBI"
ITEM_BYTES = 12
TAGS = {
    3: "paper", 8: "dpi_x", 9: "dpi_y", 10: "offset_x", 11: "offset_y",
    12: "raster_width", 13: "raster_height", 17: "video_width", 18: "video_height",
    22: "ret", 23: "economode",
}


def capture(path):
    with path.open("rb") as file:
        data = file.read(MAX_CAPTURE_BYTES + 1)
    if len(data) > MAX_CAPTURE_BYTES or not data.startswith(b"JZJZ"):
        raise ValueError(f"{path}: expected bounded big-endian JZJZ data")
    records = []
    settings = {}
    jbig = None
    pos = 4
    while pos < len(data):
        size, kind, count, reserved, signature = unpack_from(RECORD, data, pos)
        if not RECORD_BYTES <= size <= len(data) - pos or signature != 0x5A5A:
            raise ValueError(f"{path}: invalid record at {pos}")
        payload = data[pos + RECORD_BYTES:pos + size]
        records.append((kind, size, count, reserved))
        if kind in (0, 2):
            if kind in settings or len(payload) != count * ITEM_BYTES:
                raise ValueError(f"{path}: unexpected document or page parameters at {pos}")
            items = {}
            for size_bytes, tag, value_type, flags, value in iter_unpack(ITEM, payload):
                if size_bytes != ITEM_BYTES or value_type != 1 or tag in items:
                    raise ValueError(f"{path}: unsupported item {tag} at {pos}")
                items[tag] = (value, flags)
            settings[kind] = items
        elif kind == 4:
            if jbig is not None or len(payload) != 20:
                raise ValueError(f"{path}: unexpected JBIG header at {pos}")
            jbig = payload.hex()
        pos += size
    if jbig is None or set(settings) != {0, 2}:
        raise ValueError(f"{path}: expected one document and one page")
    return sha256(data).hexdigest(), records, settings, jbig


def decode(decoder, path, output):
    subprocess.run([str(decoder), "decode", str(path), str(output)], check=True, capture_output=True)
    with output.open("rb") as stream:
        if stream.readline() != b"P4\n":
            raise ValueError(f"{path}: expected binary PBM")
        width, height = map(int, stream.readline().split())
        raster = stream.read()
    if len(raster) != ((width + 7) // 8) * height:
        raise ValueError(f"{path}: expected exactly one PBM page")
    return (width, height), int.from_bytes(raster, "big")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--decoder", required=True, type=Path)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("variants", nargs="+", type=Path)
    args = parser.parse_args()
    with TemporaryDirectory() as directory:
        output = Path(directory) / "page.pbm"
        baseline_items = None
        for path in (args.baseline, *args.variants):
            digest, records, settings, jbig = capture(path)
            geometry, raster = decode(args.decoder.resolve(), path.resolve(), output)
            print(f"{path.name}: SHA-256 {digest}")
            print(f"  Records (type, bytes, items, reserved): {records}")
            print(f"  JBIG header: {jbig}")
            print(f"  Decoded size: {geometry[0]} x {geometry[1]}, black dots: {raster.bit_count()}")
            for scope, label in ((0, "document"), (2, "page")):
                before = {} if baseline_items is None else baseline_items[scope]
                after = settings[scope]
                for tag in sorted(before.keys() | after.keys()):
                    if before.get(tag) != after.get(tag):
                        name = TAGS.get(tag, tag) if scope == 2 else tag
                        print(f"  {label} {name} (value, flags): {before.get(tag)} -> {after.get(tag)}")
            if baseline_items is None:
                baseline_items, baseline_geometry, baseline_raster = settings, geometry, raster
            elif baseline_geometry == geometry:
                print(f"  Changed dots vs baseline: {(baseline_raster ^ raster).bit_count()}")
            else:
                print("  Raster dimensions differ.")


if __name__ == "__main__":
    main()
