"""launcher/splash/make_splash.py: the committed .inc files are what it makes from the committed sources, and its PNG reader and packer are right."""
import contextlib
import io
import os
import re
import struct
import sys
import tempfile
import unittest
import zlib

REPO = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
sys.path.insert(0, os.path.join(REPO, "launcher", "splash"))
import make_splash as m  # noqa: E402


def png(rows, bpp, filters, depth=8):
    """A PNG of rows of bytes, row y written with filter filters[y % n]."""
    size, raw, up = len(rows[0]), b"", bytes(len(rows[0]))
    for y, row in enumerate(rows):
        kind, out = filters[y % len(filters)], bytearray()
        for i, v in enumerate(row):
            a, b, c = row[i - bpp] if i >= bpp else 0, up[i], up[i - bpp] if i >= bpp else 0
            p = a + b - c
            paeth = min((abs(p - a), 0, a), (abs(p - b), 1, b), (abs(p - c), 2, c))[2]
            out.append((v - (0, a, b, (a + b) // 2, paeth)[kind]) & 255)
        raw, up = raw + bytes([kind]) + bytes(out), row

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    z = zlib.compress(raw)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size // bpp, len(rows), depth, 2 if bpp == 3 else 6, 0, 0, 0)) +
            chunk(b"IDAT", z[:7]) + chunk(b"IDAT", z[7:]) + chunk(b"IEND", b""))


def unpack(code):
    out, i = [], 0
    while i < len(code):
        run, level, i = (code[i] >> 4) + 1, code[i] & 15, i + 1
        if run == 16:
            run, i = code[i] + 1, i + 1
        out += [level] * run
    return out


def write(path, data):
    with open(path, "wb") as f:
        f.write(data)


def quiet(make, *args):
    with contextlib.redirect_stdout(io.StringIO()):
        make(*args)


class MakeSplash(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = tmp.name

    def test_what_is_committed_is_what_it_makes(self):
        for make, name in ((m.make_image, "splash_image.inc"), (m.make_words, "splash_words.inc")):
            quiet(make, os.path.join(self.dir, name))
            with open(os.path.join(self.dir, name), encoding="utf-8") as f, open(os.path.join(REPO, "launcher", "win", name), encoding="utf-8") as g:
                self.assertTrue(f.read() == g.read(), name + " is stale, run: python3 -I launcher/splash/make_splash.py")

    def test_the_gap_is_the_launchers(self):
        with open(os.path.join(REPO, "launcher", "core", "splash_words.cpp"), encoding="utf-8") as f:
            self.assertEqual(re.findall(r"constexpr int kGap = (\d+);", f.read()), [str(m.GAP)], "GAP in make_splash.py (kill-hang reads the screen with it)")

    def test_reads_every_filter(self):
        path = os.path.join(self.dir, "x.png")
        for bpp in (3, 4):
            rows = [bytes((x * x * 7 + y * 31 + (x ^ y)) & 255 for x in range(9 * bpp)) for y in range(11)]
            write(path, png(rows, bpp, (0, 1, 2, 3, 4, 4, 3)))
            self.assertEqual(m.read_png(path), (9, 11, [[tuple(r[i:i + 3]) for i in range(0, len(r), bpp)] for r in rows]))
        write(path, png([bytes(6)], 3, (0,), depth=16))
        self.assertRaises(ValueError, m.read_png, path)

    def test_packs_what_the_launcher_unpacks(self):
        for run in (1, 2, 15, 16, 17, 255, 256, 257, 600):
            levels = [0] + [15] * run + [3]
            self.assertEqual(unpack(m.pack(levels)), levels, run)
        self.assertEqual(m.pack([5] * 15), [0xE5])
        self.assertEqual(m.pack([5] * 256), [0xF5, 255])

    def test_a_strip_goes_in_and_a_foreign_colour_does_not(self):
        out, colours = os.path.join(self.dir, "o.inc"), m.palette()
        for name in ("wait", "retry"):
            write(os.path.join(self.dir, "splash-strip-%s.png" % name), png([bytes(colours[0] + colours[15]), bytes(colours[7] + colours[7])], 3, (4,)))
        quiet(m.make_words, out, self.dir)
        with open(out, encoding="utf-8") as f:
            text = f.read()
        self.assertIn("kSplashRetry = {2, 2, kSplashRetryCode, 3};", text)
        self.assertIn("    0, 15, 23,\n", text)
        write(os.path.join(self.dir, "splash-strip-wait.png"), png([b"\x01\x02\x03"], 3, (0,)))
        with self.assertRaises(KeyError):
            quiet(m.make_words, out, self.dir)


if __name__ == "__main__":
    unittest.main()
