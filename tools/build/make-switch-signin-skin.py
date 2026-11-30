"""Package the Nintendo Switch sign-in bitmaps into a small FUI skin.

Pass the extracted skinHDNX.fui directory containing _manifest.json and
image_*.png. The original PNG bytes are copied into the generated skin.
"""

import argparse
import json
from pathlib import Path
import struct


BITMAPS = {
    "ActionBottom": 65,        # B
    "ActionBottomActive": 72,
    "ActionRight": 67,         # A
    "ActionRightActive": 70,
    "SwitchProController": 5,
    "JoyConPair": 4,
}
HEADER = struct.Struct("<4sII64s15I4f")


def build_skin(source):
    images = {
        entry["index"]: entry
        for entry in json.loads((source / "_manifest.json").read_text(encoding="utf-8"))
    }
    symbols = bytearray()
    bitmaps = bytearray()
    image_data = bytearray()
    for index, (symbol, image_number) in enumerate(BITMAPS.items()):
        image = images[image_number]
        png = (source / image["file"]).read_bytes()
        if png[:8] != b"\x89PNG\r\n\x1a\n" or struct.unpack_from(">II", png, 16) != (
            image["width"], image["height"]
        ):
            raise ValueError(f"Invalid PNG or dimensions for {image['file']}")

        symbols += struct.pack("<64sII", symbol.encode("ascii"), 3, index)
        bitmaps += struct.pack(
            "<8I", index, 1, image["width"], image["height"], len(image_data), len(png), 0, 0
        )
        image_data += png

    data = symbols + bitmaps + image_data
    counts = [0] * 15
    counts[10:13] = [len(BITMAPS), len(BITMAPS), len(image_data)]
    header = HEADER.pack(
        b"\x01IUF", HEADER.size + len(data), len(data), b"SwitchSignin.swf", *counts, 0, 0, 0, 0
    )
    return header + data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.write_bytes(build_skin(args.source))


if __name__ == "__main__":
    main()
