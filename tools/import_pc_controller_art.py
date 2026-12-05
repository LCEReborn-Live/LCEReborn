"""Prepare PC controller prompts from local PlayStation game archives."""

import argparse
import io
import struct
from pathlib import Path

from PIL import Image

from import_common_update import read_archive
from import_tu80_ui import Movie


def read_bitmap(movie, name):
    kind, index = movie.exports()[name]
    if kind != 3:
        raise ValueError(f"{name} is not a bitmap")
    bitmap = movie.regions["bitmap"][index]
    offset, size = struct.unpack_from("<II", bitmap, 16)
    image = Image.open(io.BytesIO(movie.images[offset:offset + size])).convert("RGBA")
    return offset, size, image


def ps3_skin(archive):
    movie = Movie(archive[b"skinPS3.fui"])
    replacements = []
    for suffix in ("", "Active", "_Small", "Active_Small"):
        small = suffix.endswith("_Small")
        blue = (32, 32, 180) if small else (33, 33, 181)
        red = (245, 84, 62) if small else (245, 85, 63)
        for symbol, old, new in (("ActionBottom", red, blue), ("ActionRight", blue, red)):
            offset, size, image = read_bitmap(movie, symbol + suffix)
            pixels = list(image.getdata())
            if not any(pixel[:3] == old for pixel in pixels):
                raise ValueError(f"Unexpected PS3 palette in {symbol + suffix}")
            image.putdata([(*new, pixel[3]) if pixel[:3] == old else pixel for pixel in pixels])
            encoded = io.BytesIO()
            image.save(encoded, format="PNG")
            replacements.append((offset, size, encoded.getvalue()))

    for offset, size, replacement in sorted(replacements, reverse=True):
        movie.images = movie.images[:offset] + replacement + movie.images[offset + size:]
        for bitmap in movie.regions["bitmap"]:
            start = struct.unpack_from("<I", bitmap, 16)[0]
            if start == offset:
                struct.pack_into("<I", bitmap, 20, len(replacement))
            elif start > offset:
                struct.pack_into("<I", bitmap, 16, start + len(replacement) - size)
    return movie.encode()


def ps4_options(archive):
    _, _, image = read_bitmap(Movie(archive[b"skinHDOrbis.fui"]), "SystemStart")
    for y in range(2, min(12, image.height)):
        for x in range(image.width):
            if image.getpixel((x, y)) == (114, 114, 114, 255):
                image.putpixel((x, y), (255, 255, 255, 255))
    return image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("resource_dir", type=Path, help="PC resource directory containing ui/")
    parser.add_argument("--ps3", type=Path, metavar="MediaPS3.arc")
    parser.add_argument("--ps4", type=Path, metavar="MediaOrbis.arc")
    args = parser.parse_args()
    if not (args.ps3 or args.ps4):
        parser.error("provide --ps3, --ps4, or both")
    ui = args.resource_dir / "ui"
    ui.mkdir(parents=True, exist_ok=True)
    if args.ps3:
        (ui / "skinPS3.fui").write_bytes(ps3_skin(read_archive(args.ps3.read_bytes())))
    if args.ps4:
        ps4_options(read_archive(args.ps4.read_bytes())).save(ui / "ps4-options.png")


if __name__ == "__main__":
    main()
