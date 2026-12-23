"""Packs the four painted plates of the wall (ruling 887) small enough for the package: 1920x1080 PNG in, two grey PNGs out for each.

  <look>-y.png  1920x1080: the green channel, which carries the texture of the stone, within 1 of 255.
  <look>-c.png  960x1080: red minus green (upper half) and blue minus green (lower half), + 128, at half size, within 1.

The plain PNGs take 5.0 MB and the installed size has 1.9 MB left (tools/ci/footprint.ps1). The package has no JPEG plugin. app/wall/wall_plates.cpp puts the
colours together again. Needs Pillow; run by hand when a painting changes, never in the build:
  python3 tools/wall-plates/pack_plates.py DIR_WITH_THE_FOUR_PNGS app/wall/plates
"""
import struct
import sys
import zlib
from pathlib import Path

from PIL import Image, ImageChops

LOOKS = {"d": "day", "m": "maghrib", "n": "night", "o": "mourning"}
SIZE = (1920, 1080)


def near(image, d=1):
    """An 8-bit grey PNG whose pixels differ from the image's by at most d: the average filter's residuals, rounded to steps of 2d + 1."""
    w, h = image.size
    a = image.tobytes()
    q = 2 * d + 1
    rounded = [((e + d) // q) * q for e in range(-255, 256)]
    above = bytearray(w)
    out = bytearray()
    for y in range(h):
        row = a[y * w:(y + 1) * w]
        now = bytearray(w)
        residual = bytearray(w)
        left = 0
        for x in range(w):
            guess = (left + above[x]) >> 1
            r = rounded[row[x] - guess + 255]
            v = guess + r
            if not 0 <= v <= 255:
                r, v = row[x] - guess, row[x]
            now[x] = left = v
            residual[x] = r & 255
        out.append(3)
        out += residual
        above = now

    def deflated(strategy):
        z = zlib.compressobj(9, zlib.DEFLATED, 15, 9, strategy)
        return z.compress(bytes(out)) + z.flush()

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    body = min((deflated(s) for s in (zlib.Z_DEFAULT_STRATEGY, zlib.Z_FILTERED)), key=len)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0)) + chunk(b"IDAT", body) + chunk(b"IEND", b""))


def main(source, target):
    total = 0
    for letter, look in LOOKS.items():
        r, g, b = Image.open(Path(source) / f"{letter}.png").convert("RGB").split()
        if g.size != SIZE:
            raise SystemExit(f"{letter}.png is not 1920x1080")
        half = (SIZE[0] // 2, SIZE[1] // 2)
        colour = Image.new("L", (half[0], half[1] * 2))
        for i, channel in enumerate((r, b)):
            colour.paste(ImageChops.subtract(channel, g, 1, 128).resize(half, Image.BOX), (0, i * half[1]))
        for name, image in (("y", g), ("c", colour)):
            data = near(image)
            (Path(target) / f"{look}-{name}.png").write_bytes(data)
            total += len(data)
            print(f"{look}-{name}.png {len(data)}")
    print("total", total)


if __name__ == "__main__":
    main(*sys.argv[1:3])
