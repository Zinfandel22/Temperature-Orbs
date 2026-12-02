import argparse
import struct
from pathlib import Path

from PIL import Image


def main():
    parser = argparse.ArgumentParser(description="Convert a logo to the Orb startup image format.")
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    image = Image.open(args.source).convert("RGBA")
    bounds = image.getbbox()
    if bounds is None:
        raise ValueError("The logo is completely transparent")
    image = image.crop(bounds)
    width, height = image.size
    if width > 2047 or height > 2047:
        raise ValueError("The logo exceeds LVGL's image size limits")

    background = Image.new("RGBA", image.size, (0, 0, 0, 255))
    image = Image.alpha_composite(background, image).convert("RGB")
    image = image.quantize(colors=16, method=Image.Quantize.MEDIANCUT,
                           dither=Image.Dither.NONE)
    palette = image.getpalette()
    palette.extend([0] * (48 - len(palette)))
    data = bytearray(struct.pack("<HH", width, height))
    for i in range(16):
        red, green, blue = palette[i * 3:i * 3 + 3]
        data.extend((blue, green, red, 255))
    pixels = image.load()
    for y in range(height):
        for x in range(0, width, 2):
            data.append((pixels[x, y] << 4) |
                        (pixels[x + 1, y] if x + 1 < width else 0))
    args.output.write_bytes(data)
    print(f"Converted {width}x{height} logo to {len(data)} bytes")


if __name__ == "__main__":
    main()
