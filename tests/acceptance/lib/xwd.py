"""The screen of an Xvfb started with -fbdir, as a PNG. Xvfb keeps the screen in a file in the xwd format; the Wine image has no screenshot program and
needs none."""
import struct
import zlib


def to_png(xwd, png):
    """Only what Xvfb writes at 24 bits: 32 bits a pixel, blue first. Anything else raises ValueError and writes nothing."""
    with open(xwd, "rb") as f:
        data = f.read()
    if len(data) < 100:
        raise ValueError("%s: %d bytes, not an xwd file" % (xwd, len(data)))
    head = struct.unpack(">25I", data[:100])
    size, version, kind, depth, w, h, _, big_endian = head[:8]
    bits, line, masks, colours = head[11], head[12], head[14:17], head[19]
    if (version, kind, depth, big_endian, bits, masks) != (7, 2, 24, 0, 32, (0xFF0000, 0xFF00, 0xFF)):
        raise ValueError("%s: not the screen of an Xvfb at 24 bits (%s)" % (xwd, head[:20]))
    at = size + colours * 12
    if len(data) < at + h * line:
        raise ValueError("%s: %d bytes, expected %d" % (xwd, len(data), at + h * line))
    raw = bytearray()
    for y in range(h):
        row = data[at + y * line:at + y * line + w * 4]
        rgb = bytearray(w * 3)
        rgb[0::3], rgb[1::3], rgb[2::3] = row[2::4], row[1::4], row[0::4]
        raw += b"\0" + rgb

    def chunk(name, body):
        return struct.pack(">I", len(body)) + name + body + struct.pack(">I", zlib.crc32(name + body))
    with open(png, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(bytes(raw))) + chunk(b"IEND", b""))
