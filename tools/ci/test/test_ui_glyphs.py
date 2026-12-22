"""Every character of our own fixed strings has a glyph in the bundled UI font (the undo line's «←» drew as an empty box: core/config/diff.cpp).

The check reads each string and character literal of app/ and core/ (comments are not strings), and looks its characters up in the cmap of
app/fonts/data/NotoNaskhArabic-Regular.ttf, the family every screen but the library's reader draws with. ASCII and the invisible direction and joining
controls are left out. A character built from a number (QChar(0x2190)) is not seen: the wall's and settings' Qt tests lay their strings out with the
real engine as well.
"""
import os
import re
import struct
import unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
FONT = os.path.join(ROOT, "app", "fonts", "data", "NotoNaskhArabic-Regular.ttf")
SOURCE_DIRS = ("app", "core")
SKIP_DIRS = {"third_party"}
INVISIBLE = {0x061C, 0xFEFF, *range(0x200B, 0x2010), *range(0x202A, 0x202F), *range(0x2060, 0x2065), *range(0x2066, 0x206A)}

# read by the program, never drawn: the prime marks a pasted place in degrees, minutes and seconds may carry
PARSED_ONLY = {("core/geo/coordinate_text.cpp", 0x2032), ("core/geo/coordinate_text.cpp", 0x2033)}

# comments first, so that a quote inside one opens no string; then raw strings, strings, character literals (a digit separator 1'000 is none)
TOKEN = re.compile(r'//[^\n]*|/\*.*?\*/|R"(?P<d>[^\s()\\]*)\((?P<raw>.*?)\)(?P=d)"|"(?P<str>(?:\\.|[^"\\\n])*)"|'
                   r"(?<![0-9A-Za-z_])(?:u8|[uUL])?'(?P<chr>(?:\\.|[^'\\\n])+)'", re.S)
ESCAPE = re.compile(r"\\u([0-9A-Fa-f]{4})|\\U([0-9A-Fa-f]{8})|((?:\\x[0-9A-Fa-f]{2})+)|\\.", re.S)


def cmap(path):
    """The code points the font maps (cmap formats 4 and 12)."""
    with open(path, "rb") as f:
        data = f.read()
    count = struct.unpack_from(">H", data, 4)[0]
    tables = {data[12 + 16 * i:16 + 16 * i]: struct.unpack_from(">I", data, 20 + 16 * i)[0] for i in range(count)}
    base = tables[b"cmap"]
    out = set()
    for i in range(struct.unpack_from(">H", data, base + 2)[0]):
        sub = base + struct.unpack_from(">I", data, base + 8 + 8 * i)[0]
        fmt = struct.unpack_from(">H", data, sub)[0]
        if fmt == 4:
            segs = struct.unpack_from(">H", data, sub + 6)[0] // 2
            ends, starts = sub + 14, sub + 16 + 2 * segs
            deltas, offsets = starts + 2 * segs, starts + 4 * segs
            for s in range(segs):
                end, start = struct.unpack_from(">H", data, ends + 2 * s)[0], struct.unpack_from(">H", data, starts + 2 * s)[0]
                delta, offset = struct.unpack_from(">H", data, deltas + 2 * s)[0], struct.unpack_from(">H", data, offsets + 2 * s)[0]
                for c in range(start, min(end, 0xFFFE) + 1):
                    glyph = (c + delta) & 0xFFFF
                    if offset:
                        glyph = struct.unpack_from(">H", data, offsets + 2 * s + offset + 2 * (c - start))[0]
                        glyph = (glyph + delta) & 0xFFFF if glyph else 0
                    if glyph:
                        out.add(c)
        elif fmt == 12:
            for g in range(struct.unpack_from(">I", data, sub + 12)[0]):
                start, end, _ = struct.unpack_from(">III", data, sub + 16 + 12 * g)
                out.update(range(start, end + 1))
    return out


def decoded(body):
    def one(m):
        if m.group(1) or m.group(2):
            return chr(int(m.group(1) or m.group(2), 16))
        if m.group(3):   # UTF-8 bytes spelled as \xNN
            return bytes.fromhex(m.group(3).replace("\\x", "")).decode("utf-8", "replace")
        return ""        # \n, \" and the like: ASCII
    return ESCAPE.sub(one, body)


def literals(text):
    """(line number, decoded text) of every literal of a C++ source."""
    for m in TOKEN.finditer(text):
        body = m.group("raw") if m.group("raw") is not None else None
        if body is None:
            quoted = m.group("str") if m.group("str") is not None else m.group("chr")
            if quoted is None:
                continue
            body = decoded(quoted)
        yield text.count("\n", 0, m.start()) + 1, body


class UiGlyphs(unittest.TestCase):
    def test_the_font_reader_reads_the_font(self):
        have = cmap(FONT)
        self.assertTrue({0x0627, 0x0628, 0x0660, 0x00AB, 0x00BB} <= have)
        self.assertNotIn(0x4E00, have)

    def test_the_literal_reader_skips_comments_and_reads_escapes(self):
        src = 'a("x\\u2190"); // "←"\n/* "←" */ b(u\'←\'); c("\\xE2\\x86\\x90"); int n = 1\'000; d("")'
        self.assertEqual([t for _, t in literals(src)], ["x←", "←", "←", ""])

    def test_every_character_of_our_strings_has_a_glyph(self):
        have = cmap(FONT)
        missing = []
        seen = 0
        for top in SOURCE_DIRS:
            for folder, dirs, files in os.walk(os.path.join(ROOT, top)):
                dirs[:] = sorted(d for d in dirs if d not in SKIP_DIRS)
                for name in sorted(files):
                    if not name.endswith((".cpp", ".h")):
                        continue
                    path = os.path.join(folder, name)
                    short = os.path.relpath(path, ROOT).replace(os.sep, "/")
                    with open(path, encoding="utf-8") as f:
                        for line, text in literals(f.read()):
                            seen += any("\u0600" <= c <= "\u06FF" for c in text)
                            for c in sorted(set(text)):
                                if ord(c) > 0x7F and ord(c) not in INVISIBLE and ord(c) not in have and (short, ord(c)) not in PARSED_ONLY:
                                    missing.append("%s:%d U+%04X %s" % (short, line, ord(c), c))
        self.assertGreater(seen, 500, "the walk found the Arabic strings")
        self.assertEqual(missing, [], "no glyph in the bundled UI font (it draws as an empty box)")


if __name__ == "__main__":
    unittest.main()
