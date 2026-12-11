#!/usr/bin/env python3
"""Size of the shipped city data (phase 2 ruling 9: trim only if the packed data is larger than 1 MB).

  python3 tools/content/cities_size.py [content/data/cities.json]

Reports three numbers for the file as it ships: the file itself, compact JSON (what a packer writes: no indent,
no spaces) and the packed form = compact JSON in Qt qCompress() format (4-byte big-endian length + zlib level 9),
exactly how pack.py stores a deck. The limit applies to the packed form. LIMIT is 1,000,000 bytes (decimal MB, the
stricter reading; 1 MiB = 1,048,576). Exit 1 when the packed form exceeds LIMIT.
"""
import json
import struct
import sys
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
LIMIT = 1_000_000


def measure(path):
    raw = Path(path).read_bytes()
    obj = json.loads(raw.decode("utf-8"))
    compact = json.dumps(obj, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    packed = struct.pack(">I", len(compact)) + zlib.compress(compact, 9)
    return {"file": len(raw), "compact": len(compact), "packed": len(packed), "cities": len(obj["cities"])}


def main(argv=None):
    path = (argv or sys.argv[1:] or [str(REPO / "content" / "data" / "cities.json")])[0]
    m = measure(path)
    print("%s: %d cities" % (path, m["cities"]))
    print("  file as committed (indented)   %9d bytes" % m["file"])
    print("  compact JSON                   %9d bytes" % m["compact"])
    print("  packed (qCompress, zlib 9)     %9d bytes  (limit %d: %s, margin %+d)" % (
        m["packed"], LIMIT, "OK" if m["packed"] <= LIMIT else "OVER", LIMIT - m["packed"]))
    return 0 if m["packed"] <= LIMIT else 1


if __name__ == "__main__":
    sys.exit(main())
