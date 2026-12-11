"""Zero-difference check: the bundled TZif files (content/tz/) reproduce tests/golden/tz-offsets.json.

Run:  python3 -m unittest discover -s tests/data -p 'test_*.py' -v
Env:  MITHNAH_TZ_DIR=<dir>   test another TZif tree (e.g. a scratch 2026f build) instead of content/tz

What is compared, for each of the 76 golden zones
  * every sample (utc -> offsetSeconds, offset "+HH:MM", local wall time),
  * every transition sample (t-1h, t-1s, t, t+1h), offsetBefore/offsetAfter,
  * the transition list itself, rebuilt with the generator's algorithm (scan every 2 h, bisect to the second) from the
    reader, and independently straight from the TZif table (offset-changing entries only).
A second pass forces the reader onto the POSIX footer for every instant from 2026-03-10 (after America/Vancouver's last table transition), which proves the footer
parser; zones whose rules cannot be written as a footer are listed in FOOTER_CANNOT_REPRESENT and must be the only ones to differ.
"""
import json
import os
import sys
import unittest
from datetime import datetime, timedelta, timezone
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(HERE))
from tzif import Tzif  # noqa: E402

TZ_DIR = Path(os.environ.get("MITHNAH_TZ_DIR", REPO / "content" / "tz"))
GOLDEN = json.loads((REPO / "tests/golden/tz-offsets.json").read_text())
EPOCH = datetime(1970, 1, 1, tzinfo=timezone.utc)
START = int(datetime(2026, 1, 1, tzinfo=timezone.utc).timestamp())
END = int(datetime(2031, 1, 1, tzinfo=timezone.utc).timestamp())
# Morocco has an explicit year-by-year table in tzdata (DST suspended during Ramadan): a POSIX footer cannot express it, so the footer-only pass is expected to differ for them (this is why content/tz is 'fat').
FOOTER_CANNOT_REPRESENT = {"Africa/Casablanca"}


def to_unix(iso):
    return int(datetime.strptime(iso, "%Y-%m-%dT%H:%M:%S.%fZ").replace(tzinfo=timezone.utc).timestamp())


def fmt_local(t, off):
    return (EPOCH + timedelta(seconds=t + off)).strftime("%Y-%m-%dT%H:%M:%S")


def fmt_off(off):
    s = "+" if off >= 0 else "-"
    a = abs(off)
    return f"{s}{a // 3600:02d}:{a % 3600 // 60:02d}" + (f":{a % 60:02d}" if a % 60 else "")


def load(zone):
    return Tzif((TZ_DIR / zone).read_bytes(), zone)


def scan_transitions(tz, force_footer_from=None):
    """generator's algorithm (tools/golden/gen-tz.mjs): scan every 2 h, bisect to the first second with the new offset."""
    f = lambda t: tz.offset_at(t, force_footer_from)
    out, prev_t, prev = [], START, f(START)
    t = START + 7200
    while t <= END:
        cur = f(t)
        if cur != prev:
            lo, hi = prev_t, t  # f(lo) == prev, f(hi) == cur
            while hi - lo > 1:
                mid = (lo + hi) // 2
                if f(mid) == prev:
                    lo = mid
                else:
                    hi = mid
            if hi < END:
                out.append((hi, prev, cur))
            prev = cur
        prev_t, t = t, t + 7200
    return out


class GoldenTz(unittest.TestCase):
    def test_zone_set(self):
        self.assertEqual(GOLDEN["zoneCount"], len(GOLDEN["zones"]))
        self.assertEqual(len(GOLDEN["zones"]), 76)

    def compare_zone(self, z, force_footer_from=None):
        zone = z["zone"]
        tz = load(zone)
        f = lambda t: tz.offset_at(t, force_footer_from)
        diffs = []
        samples = list(z["samples"]) + [s for tr in z["transitions"] for s in tr["samples"]]
        for s in samples:
            t = to_unix(s["utc"])
            off = f(t)
            if off != s["offsetSeconds"] or fmt_off(off) != s["offset"] or fmt_local(t, off) != s["local"]:
                diffs.append(f"{zone} {s['utc']} {s.get('label')}: reader {off} {fmt_local(t, off)}, golden {s['offsetSeconds']} {s['local']}")
        got = scan_transitions(tz, force_footer_from)
        want = [(to_unix(tr["utc"]), tr["offsetBeforeSeconds"], tr["offsetAfterSeconds"]) for tr in z["transitions"]]
        if got != want:
            diffs.append(f"{zone}: transition list differs: reader {len(got)} vs golden {len(want)}; first mismatch "
                         f"{next(((a, b) for a, b in zip(got, want) if a != b), (got[len(want):][:1], want[len(got):][:1]))}")
        if len(want) != z["transitionCount"]:
            diffs.append(f"{zone}: golden transitionCount inconsistent")
        if force_footer_from is None:
            direct = tz.offset_changes(START, END)
            if direct != want:
                diffs.append(f"{zone}: table transitions differ from golden: {direct[:2]} vs {want[:2]}")
        return diffs

    def test_all_zones_match_golden(self):
        diffs = []
        for z in GOLDEN["zones"]:
            diffs += self.compare_zone(z)
        self.assertEqual(diffs, [], "\n".join(diffs[:20]))

    def test_footer_alone_matches_golden(self):
        force = int(datetime(2026, 3, 10, tzinfo=timezone.utc).timestamp())
        differing = set()
        for z in GOLDEN["zones"]:
            if self.compare_zone(z, force):
                differing.add(z["zone"])
        # the exceptions must really differ (otherwise the list is stale)
        self.assertEqual(differing, FOOTER_CANNOT_REPRESENT)

    def test_reader_fails_loudly(self):
        tz = load("Europe/London")
        tz.footer = None
        with self.assertRaises(Exception):
            tz.offset_at(4_000_000_000)  # past the last (2037) transition, no footer

    def test_every_manifest_file_present_and_hashed(self):
        import hashlib
        man = json.loads((TZ_DIR / "manifest.json").read_text())
        self.assertEqual(man["zoneCount"], len(man["zones"]))
        for z, info in man["zones"].items():
            b = (TZ_DIR / z).read_bytes()
            self.assertEqual(hashlib.sha256(b).hexdigest(), info["sha256"], z)
            self.assertEqual(len(b), info["bytes"], z)
            self.assertFalse((TZ_DIR / z).is_symlink(), z)
        self.assertTrue({z["zone"] for z in GOLDEN["zones"]} <= set(man["zones"]))


if __name__ == "__main__":
    unittest.main()
