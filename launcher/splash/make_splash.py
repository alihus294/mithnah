#!/usr/bin/env python3
"""Generates what the launcher's splash shows, compiled into launcher.exe. Pure Python, no dependencies, deterministic output.

    python3 -I launcher/splash/make_splash.py [output folder, default launcher/win]

splash_image.inc: the picture (a minaret and crescent), drawn here. 16-colour palette (index 0 = background, 15 = gold, between = anti-aliasing
blends), RLE pairs (count 1..255, index).
splash_words.inc: the two texts below it (rulings 828-832), packed from tests/visual/splash/golden/splash-strip-{wait,retry}.png. The launcher has no text
shaper (no HarfBuzz/Qt) and Arabic must never be drawn unshaped, so the app's own text engine draws launcher/splash/words.json into these PNGs in the
goldens run. Run this again after every change of them (tools/ci/test/test_make_splash.py compares). Without a PNG the strip is empty and the launcher shows
the picture alone; the golden suite fails then, so that cannot ship. Format: launcher/core/splash_words.h, StripData.
"""
import os
import struct
import sys
import zlib

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
STRIPS = os.path.join(REPO, "tests", "visual", "splash", "golden")

W, H = 480, 300
GAP = 10  # background between the picture and the words (kGap in launcher/core/splash_words.cpp)
SS = 4  # supersampling per axis for anti-aliasing
BG = (0x0E, 0x3B, 0x2E)
FG = (0xD9, 0xB4, 0x4A)
LEVELS = 16


def inside(x, y):
    """Shape test in picture coordinates (floats). True = gold."""
    cx = W / 2
    # crescent: big disc minus offset disc
    ccx, ccy, r = cx, 40.0, 18.0
    if (x - ccx) ** 2 + (y - ccy) ** 2 <= r * r and not ((x - ccx - 7.5) ** 2 + (y - ccy + 3) ** 2 <= (r - 2.5) ** 2):
        return True
    # spire
    if abs(x - cx) <= 1.6 and 60 <= y <= 92:
        return True
    # dome (half ellipse) on top of the upper gallery
    if y <= 118 and y >= 88 and ((x - cx) / 22.0) ** 2 + ((y - 118) / 28.0) ** 2 <= 1.0:
        return True
    # upper gallery and its balcony
    if 118 <= y <= 150 and abs(x - cx) <= 18:
        # gallery windows (three arched openings)
        for wx in (-10, 0, 10):
            if abs(x - cx - wx) <= 3 and 126 <= y <= 144 and not (y < 129 and (x - cx - wx) ** 2 + (y - 129) ** 2 > 9):
                return False
        return True
    if 150 <= y <= 158 and abs(x - cx) <= 30 - (y - 150) * 1.2:
        return True
    # shaft, slightly tapered
    if 158 <= y <= 262:
        half = 14 + (y - 158) * 0.06
        if abs(x - cx) <= half:
            if abs(x - cx) <= 3.5 and 180 <= y <= 205 and not (y < 184 and (x - cx) ** 2 + (y - 184) ** 2 > 12.25):
                return False
            if abs(x - cx) <= 3.5 and 220 <= y <= 245 and not (y < 224 and (x - cx) ** 2 + (y - 224) ** 2 > 12.25):
                return False
            return True
    # base
    if 262 <= y <= 272 and abs(x - cx) <= 26:
        return True
    # ground line, fading
    if 278 <= y <= 279.5 and abs(x - cx) <= 150:
        return True
    return False


def palette():
    return [tuple(round(BG[c] + (FG[c] - BG[c]) * i / (LEVELS - 1)) for c in range(3)) for i in range(LEVELS)]


def read_png(path):
    """(width, height, rows), a row being its pixels as (r, g, b). Only what Qt and Windows write here: 8 bits a channel, RGB or RGBA, not interlaced."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("%s: not a PNG" % path)
    at, idat, header = 8, [], None
    while at + 8 <= len(data):
        n, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + n]
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat.append(body)
        at += n + 12
    if not header or header[2] != 8 or header[3] not in (2, 6) or header[6] != 0:
        raise ValueError("%s: not an 8-bit RGB or RGBA PNG (%s)" % (path, header))
    w, h, bpp = header[0], header[1], 3 if header[3] == 2 else 4
    raw, size = zlib.decompress(b"".join(idat)), w * bpp
    if len(raw) != h * (size + 1):
        raise ValueError("%s: %d bytes of pixels, expected %d" % (path, len(raw), h * (size + 1)))
    rows, up = [], bytearray(size)
    for y in range(h):
        kind, line = raw[y * (size + 1)], bytearray(raw[y * (size + 1) + 1:(y + 1) * (size + 1)])
        if kind > 4:
            raise ValueError("%s: filter %d" % (path, kind))
        for i in range(size) if kind else ():
            a, b, c = line[i - bpp] if i >= bpp else 0, up[i], up[i - bpp] if i >= bpp else 0
            if kind == 1:
                p = a
            elif kind == 2:
                p = b
            elif kind == 3:
                p = (a + b) // 2
            else:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                p = a if pa <= pb and pa <= pc else b if pb <= pc else c
            line[i] = (line[i] + p) & 255
        rows.append([tuple(line[i:i + 3]) for i in range(0, size, bpp)])
        up = line
    return w, h, rows


def pack(levels):
    """The code of StripData."""
    out, i = [], 0
    while i < len(levels):
        j = i
        while j < len(levels) and levels[j] == levels[i] and j - i < 256:
            j += 1
        run = j - i
        out.extend([(run - 1) << 4 | levels[i]] if run <= 15 else [0xF0 | levels[i], run - 1])
        i = j
    return out


def write_array(f, name, values):
    f.write("constexpr unsigned char %s[%d] = {\n" % (name, len(values)))
    for k in range(0, len(values), 32):
        f.write("    " + ", ".join(map(str, values[k:k + 32])) + ",\n")
    f.write("};\n")


def make_words(out_path, strips=STRIPS):
    index = {colour: i for i, colour in enumerate(palette())}
    with open(out_path, "w", newline="\n") as f:
        f.write("// Generated by launcher/splash/make_splash.py from tests/visual/splash/golden/splash-strip-*.png - do not edit.\n")
        for name in ("wait", "retry"):
            path, w, h, levels = os.path.join(strips, "splash-strip-%s.png" % name), 0, 0, []
            if os.path.exists(path):
                w, h, rows = read_png(path)
                levels = [index[pixel] for row in rows for pixel in row]   # KeyError: a colour that is not the splash's
            code = pack(levels)
            const = "kSplash" + name.capitalize()
            write_array(f, const + "Code", code or [0])
            f.write("constexpr ::mithnah::launcher::StripData %s = {%d, %d, %sCode, %d};\n" % (const, w, h, const, len(code)))
            print("%s: %s, %dx%d, %d bytes" % (out_path, name if levels else name + " (no strip yet)", w, h, len(code)))


def make_image(out_path):
    pixels = []
    for py in range(H):
        for px in range(W):
            hits = 0
            for sy in range(SS):
                for sx in range(SS):
                    if inside(px + (sx + 0.5) / SS, py + (sy + 0.5) / SS):
                        hits += 1
            pixels.append(round(hits * (LEVELS - 1) / (SS * SS)))
    colours = [c for colour in palette() for c in colour]
    rle = []
    i = 0
    while i < len(pixels):
        j = i
        while j < len(pixels) and pixels[j] == pixels[i] and j - i < 255:
            j += 1
        rle.extend((j - i, pixels[i]))
        i = j
    with open(out_path, "w", newline="\n") as f:
        f.write("// Generated by launcher/splash/make_splash.py - do not edit. %dx%d, %d-colour palette, RLE (count, index).\n" % (W, H, LEVELS))
        f.write("constexpr int kSplashWidth = %d;\nconstexpr int kSplashHeight = %d;\n" % (W, H))
        f.write("constexpr unsigned char kSplashBackground[3] = {%d, %d, %d};\n" % BG)
        f.write("constexpr unsigned char kSplashPalette[%d] = {%s};\n" % (len(colours), ", ".join(map(str, colours))))
        write_array(f, "kSplashRle", rle)
    print("wrote %s: %d RLE bytes for %d pixels" % (out_path, len(rle), len(pixels)))


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(REPO, "launcher", "win")
    make_image(os.path.join(out, "splash_image.inc"))
    make_words(os.path.join(out, "splash_words.inc"))
