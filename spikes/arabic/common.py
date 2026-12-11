"""Shared stdlib-only helpers for reference.py and compare.py."""
import hashlib, struct, zlib

SCRIPT_TAG = {'Arabic': 'Arab', 'Common': 'Zyyy', 'Inherited': 'Zinh', 'Latin': 'Latn', 'Unknown': 'Zzzz',
              'Hebrew': 'Hebr', 'Syriac': 'Syrc', 'Thaana': 'Thaa'}

def sha256_file(p):
    with open(p, 'rb') as fh:
        return hashlib.sha256(fh.read()).hexdigest()

def sfnt_tables(path):
    """{tag: bytes} of a TrueType/OpenType file (stdlib only; a single font, not a collection)."""
    d = open(path, 'rb').read()
    n = struct.unpack('>H', d[4:6])[0]
    out = {}
    for i in range(n):
        tag, _cs, off, ln = struct.unpack('>4sIII', d[12 + 16 * i:28 + 16 * i])
        out[tag.decode('latin1')] = d[off:off + ln]
    return out

def tables_sha256(path):
    """Same digest arabic-render reports as engine.tables_sha256: sha256(cmap + GSUB + GPOS)."""
    t = sfnt_tables(path)
    return hashlib.sha256(t['cmap'] + t['GSUB'] + t['GPOS']).hexdigest()

def upem(path):
    return struct.unpack('>H', sfnt_tables(path)['head'][18:20])[0]

def qt_cluster_map(clusters, length):
    """Port of the cluster fix-up loop in QTextEngine::shapeTextWithHarfbuzzNG (qtbase v5.15.2), glyphs in logical order.
    Returns (log_clusters[length], cluster_start[n_glyphs])."""
    M = 0xFFFFFFFF
    lc = [0] * length
    cs = [0] * len(clusters)
    str_pos = 0
    last_cluster = M            # ~0u
    last_glyph_pos = 0
    for i, c in enumerate(clusters):
        if last_cluster != c:
            cs[i] = 1
            while True:         # while (last_cluster++ < cluster && str_pos < item_length) log_clusters[str_pos++] = last_glyph_pos;
                old = last_cluster
                last_cluster = (last_cluster + 1) & M
                if not (old < c and str_pos < length):
                    break
                lc[str_pos] = last_glyph_pos
                str_pos += 1
            last_glyph_pos = i
            last_cluster = c
    while str_pos < length:
        lc[str_pos] = last_glyph_pos
        str_pos += 1
    return lc, cs

def read_gray(path):
    """Decode arabic-render's <name>.gray.z (qCompress of a P5 PGM) -> (width, height, bytes)."""
    raw = zlib.decompress(open(path, 'rb').read()[4:])      # strip qCompress's 4-byte big-endian length
    assert raw[:3] == b'P5\n'
    hdr_end = raw.index(b'\n255\n') + 5
    w, h = map(int, raw[3:hdr_end - 5].split())
    data = raw[hdr_end:]
    assert len(data) == w * h, (path, len(data), w, h)
    return w, h, data

def read_png_gray(path):
    """Minimal 8-bit grayscale non-interlaced PNG decoder (slow; used only to spot-check that the PNG matches the .gray.z)."""
    d = open(path, 'rb').read()
    assert d[:8] == b'\x89PNG\r\n\x1a\n'
    pos, idat, w = 8, b'', None
    while pos < len(d):
        ln, typ = struct.unpack('>I4s', d[pos:pos + 8])
        body = d[pos + 8:pos + 8 + ln]
        if typ == b'IHDR':
            w, h, bd, ct, _, _, il = struct.unpack('>IIBBBBB', body)
            assert (bd, ct, il) == (8, 0, 0), 'not 8-bit gray non-interlaced'
        elif typ == b'IDAT':
            idat += body
        pos += 12 + ln
    raw = zlib.decompress(idat)
    out = bytearray()
    prev = bytearray(w)
    for y in range(h):
        ft = raw[y * (w + 1)]
        line = bytearray(raw[y * (w + 1) + 1:(y + 1) * (w + 1)])
        if ft == 1:
            for i in range(1, w): line[i] = (line[i] + line[i - 1]) & 255
        elif ft == 2:
            for i in range(w): line[i] = (line[i] + prev[i]) & 255
        elif ft == 3:
            for i in range(w): line[i] = (line[i] + (((line[i - 1] if i else 0) + prev[i]) >> 1)) & 255
        elif ft == 4:
            for i in range(w):
                a = line[i - 1] if i else 0; b = prev[i]; c = prev[i - 1] if i else 0
                p = a + b - c; pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        out += line
        prev = line
    return w, h, bytes(out)
