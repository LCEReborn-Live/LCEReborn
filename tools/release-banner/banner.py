"""Render the version on the documentation banner without touching the source PNG."""

import argparse
import json
import math
import os
from pathlib import Path
import re
import tempfile

from PIL import Image, ImageDraw, ImageFont


TOOL_DIR = Path(__file__).resolve().parent
TEMPLATE_PATH = "docs/assets/lcereborn-live-banner.png"
DEFAULT_TEMPLATE = TOOL_DIR.parents[1] / TEMPLATE_PATH


def display_version(tag):
    version = re.sub(r"^[vV](?=[0-9])", "", tag.strip())
    if not version:
        raise ValueError("A version or tag is required.")
    return re.sub(
        r"^([0-9]+(?:\.[0-9]+)+)-(alpha|beta|rc)[.-]([0-9]+)(?=$|[.+-])",
        lambda match: f"{match[1]} {match[2].upper()} {match[3]}",
        version,
        flags=re.IGNORECASE,
    )


def displayable_text(version, font):
    missing = font.getmask("\u0378", mode="1")
    missing_bitmap = bytes(missing)
    replacements = {}
    for char in set(version):
        glyph = font.getmask(char, mode="1")
        if not char.isprintable() or (glyph.size == missing.size and bytes(glyph) == missing_bitmap):
            replacements[char] = f"[U+{ord(char):04X}]"
    return "".join(replacements.get(char, char) for char in version)


def pixel_text(text, font):
    left, top, right, bottom = ImageDraw.Draw(Image.new("1", (1, 1))).multiline_textbbox(
        (0, 0), text, font=font, spacing=0, align="right"
    )
    left, top = math.floor(left), math.floor(top)
    mask = Image.new("1", (math.ceil(right) - left, math.ceil(bottom) - top))
    ImageDraw.Draw(mask).multiline_text((-left, -top), text, font=font, fill=1, spacing=0, align="right")
    return mask.crop(mask.getbbox())


def split_version(text):
    middle = len(text) // 2
    breaks = [i for i in range(len(text) // 3, 2 * len(text) // 3) if text[i - 1] in ".-+_/ "]
    split = min(breaks, key=lambda i: abs(i - middle), default=middle)
    return text[:split] + "\n" + text[split:]


def version_layer(version, size):
    """Return the rotated layer and its top-left pixel on the original-size canvas."""
    style = json.loads((TOOL_DIR / "style.json").read_text(encoding="utf-8"))
    grid = style["font_grid_px"]
    font = ImageFont.truetype(TOOL_DIR / style["font_file"], grid, layout_engine=ImageFont.Layout.BASIC)
    width, height = size
    padding = round(height * style["edge_padding_as_fraction_of_height"])
    limit = (
        min(round(width * style["max_width_fraction"]), width - 2 * padding),
        min(round(height * style["max_height_fraction"]), height - 2 * padding),
    )
    angle = style["angle_degrees"]
    sine, cosine = abs(math.sin(math.radians(angle))), abs(math.cos(math.radians(angle)))
    dx, dy = style["shadow_offset_grid_px"]

    def fit_scale(mask):
        layer_width, layer_height = mask.width + dx, mask.height + dy
        return min(
            height * style["font_size_as_fraction_of_height"] / grid,
            limit[0] / (layer_width * cosine + layer_height * sine),
            limit[1] / (layer_width * sine + layer_height * cosine),
        )

    text = displayable_text(version, font)
    mask = pixel_text(text, font)
    scale = fit_scale(mask)
    if mask.height * scale < height * style["wrap_below_ink_height_fraction"]:
        wrapped = pixel_text(split_version(text), font)
        wrapped_scale = fit_scale(wrapped)
        if wrapped_scale > scale:
            mask, scale = wrapped, wrapped_scale
    if scale <= 0:
        raise ValueError("The template is too small for the configured margins.")

    sprite = Image.new("RGBA", (mask.width + dx, mask.height + dy))
    sprite.paste(style["shadow_color"], (dx, dy, dx + mask.width, dy + mask.height), mask)
    sprite.paste(style["text_color"], (0, 0, mask.width, mask.height), mask)
    sprite = sprite.resize((max(1, round(sprite.width * scale)), max(1, round(sprite.height * scale))),
                           Image.Resampling.NEAREST)
    layer = sprite.rotate(angle, resample=Image.Resampling.NEAREST, expand=True)
    visible = layer.getbbox()
    if not visible:
        raise ValueError("The version is too long to render on this template.")
    layer = layer.crop(visible)
    layer.thumbnail(limit, Image.Resampling.NEAREST)
    x = round(width * style["center_x"] - layer.width / 2)
    y = round(height * style["center_y"] - layer.height / 2)
    x = max(padding, min(x, width - padding - layer.width))
    y = max(padding, min(y, height - padding - layer.height))
    return layer, (x, y)


def render_banner(template, tag):
    with Image.open(template) as original:
        if original.format != "PNG":
            raise ValueError("The release banner template must be a PNG.")
        canvas = original.convert("RGBA")
        layer, position = version_layer(display_version(tag), original.size)
        canvas.alpha_composite(layer, dest=position)
        return canvas.convert("RGB") if original.mode == "RGB" else canvas


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True, help="Version tag or preview text")
    parser.add_argument("--template", type=Path, default=DEFAULT_TEMPLATE)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    if args.template.resolve() == args.output.resolve():
        parser.error("The output must be a different file from the template.")

    try:
        image = render_banner(args.template, args.version)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=args.output.parent, delete=False) as output:
            temporary_path = Path(output.name)
            try:
                image.save(output, format="PNG")
                output.close()
                os.replace(temporary_path, args.output)
            finally:
                output.close()
                temporary_path.unlink(missing_ok=True)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"{display_version(args.version)}: {image.width}x{image.height} PNG saved to {args.output}")


if __name__ == "__main__":
    main()
