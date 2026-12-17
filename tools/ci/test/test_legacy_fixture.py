"""Ruling 422 (findings P2, C17): the rebuild's CI, tools and tests never read the Electron-era src/ or build-output/ trees.
What they need of the old app is frozen in tests/fixtures/legacy-src (README.md there). This checks, with no skip anywhere:
  * the fixture is complete and byte-identical to MANIFEST.sha256 (a missing, changed or extra file fails);
  * no rebuild code opens src/ or build-output/ (the scan below), so deleting those trees cannot break a gate.
    python3 -m unittest discover -s tools/ci/test -p 'test_legacy_fixture.py'"""
import hashlib
import os
import re
import subprocess
import unittest

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
FIX = os.path.join(REPO, "tests", "fixtures", "legacy-src")

# files a gate reads (README.md of the fixture lists the consumers)
REQUIRED = [
    "main/auto-content.js", "main/hijri/calendars.js", "main/location/cities.js", "main/location/timezone-table.js",
    "main/marja/index.js", "main/prayer-times/calculator.js", "main/prayer-times/cache.js", "main/prayer-times/config.js",
    "main/prayer-times/defaults.js", "main/prayer-times/index.js", "main/prayer-times/methods.js",
    "main/shia-content/chunker.js", "main/shia-content/duas.js", "main/shia-content/hijri-events.js", "main/shia-content/index.js",
    "main/shia-content/taqibat.js", "main/shia-content/tasbih.js", "main/shia-content/ziyarat.js",
    "renderer/components/SettingsOverlay.jsx",
]


def sha256(path):
    with open(path, "rb") as fh:
        return hashlib.sha256(fh.read()).hexdigest()


def manifest():
    rows = {}
    with open(os.path.join(FIX, "MANIFEST.sha256"), encoding="utf-8") as fh:
        for line in fh:
            line = line.rstrip("\n")
            if line:
                h, rel = line.split("  ", 1)
                rows[rel] = h
    return rows


def on_disk():
    out = set()
    for d, _, fs in os.walk(FIX):
        for f in fs:
            rel = os.path.relpath(os.path.join(d, f), FIX).replace(os.sep, "/")
            if rel not in ("MANIFEST.sha256", "README.md"):
                out.add(rel)
    return out


class LegacyFixtureIsComplete(unittest.TestCase):
    def test_required_files_are_present(self):
        for rel in REQUIRED:
            self.assertTrue(os.path.isfile(os.path.join(FIX, rel)), "missing fixture file " + rel)

    def test_542_decks_and_a_readme(self):
        decks = [f for f in on_disk() if re.fullmatch(r"main/shia-content/data/[^/]+\.json", f)]
        self.assertEqual(len(decks), 542)
        self.assertTrue(os.path.isfile(os.path.join(FIX, "README.md")))

    def test_manifest_matches_the_tree_exactly(self):
        m = manifest()
        disk = on_disk()
        self.assertEqual(sorted(set(m) - disk), [], "in the manifest, not on disk")
        self.assertEqual(sorted(disk - set(m)), [], "on disk, not in the manifest")
        bad = [rel for rel, h in m.items() if rel in disk and sha256(os.path.join(FIX, rel)) != h]
        self.assertEqual(bad, [], "changed (the fixture is frozen)")
        for rel in REQUIRED:
            self.assertIn(rel, m)

    def test_no_electron_modules_in_the_fixture(self):
        for rel in on_disk():
            self.assertNotEqual(os.path.basename(rel), "ipc.js", rel)


# ---- nothing reads the Electron-era trees ----------------------------------------------------------------------------------------
SCAN_ROOTS = ["CMakeLists.txt", "cmake", "core", "app", "launcher", "remote", "tools", "tests", "packaging",
              ".github/workflows/ci.yml", ".github/workflows/release.yml", ".github/workflows/rehearsal.yml", ".github/workflows/soak.yml"]
CODE_EXT = {".py", ".mjs", ".js", ".sh", ".ps1", ".yml", ".yaml", ".cmake", ".txt", ".cpp", ".h", ".c", ".in", ".bat"}
OLD_TREE = re.compile(r"""(?:(?<![A-Za-z0-9_.\-/])|(?<=["'`]/))src[/\\](?:main|renderer|public)\b|build-output|['"]src['"]""")
SELF = os.path.relpath(__file__, REPO).replace(os.sep, "/")

# A line that is only a comment is provenance, not a dependency. Everything below is a deliberate, reasoned exception: a STRING that names
# an old file as provenance (written into content/ or a golden file, so changing it would change committed bytes), never a path that is opened.
ALLOW = {
    "tools/content/migrate.py": "origin names recorded in every migrated deck (data/<id>.json, ziyarat.js, taqibat.js); the bytes are read from tests/fixtures/legacy-src",
    "tools/content/extract-legacy.mjs": "SRC map = provenance names recorded in content/data/*.json; rd() maps them to tests/fixtures/legacy-src",
    "tools/golden/gen-legacy.mjs": "the `source` text written into tests/golden/legacy-*.json",
    "tests/data/test_city_names.py": "docstring naming the old sources",
    "tests/e2e/specs/page.spec.mjs": "the HTML attribute [src] of the phone page, unrelated to the old tree",
}
COMMENT = re.compile(r"^\s*(//|#|\*|/\*|<!--|REM\b|::)")


def scan_files():
    tracked = subprocess.run(["git", "ls-files", "-co", "--exclude-standard", "--"] + SCAN_ROOTS, cwd=REPO, capture_output=True, text=True, check=True).stdout.split("\n")
    for rel in tracked:
        if not rel or rel == SELF or rel.startswith("tests/fixtures/legacy-src/") or rel.startswith("tests/golden/"):
            continue
        if re.fullmatch(r"tests/[A-Za-z.\-]+\.test\.js", rel):      # the old Node tests: Electron-era by definition (not run by any rebuild gate)
            continue
        if os.path.splitext(rel)[1].lower() in CODE_EXT or os.path.basename(rel) == "CMakeLists.txt":
            yield rel


def hits(rel):
    with open(os.path.join(REPO, rel), encoding="utf-8", errors="replace") as fh:
        for n, line in enumerate(fh, 1):
            if COMMENT.match(line):
                continue
            if OLD_TREE.search(line):
                yield n, line.rstrip()


class RebuildDoesNotReadTheElectronTrees(unittest.TestCase):
    def test_no_code_reference_outside_the_reasoned_allow_list(self):
        found = []
        for rel in scan_files():
            if rel in ALLOW:
                continue
            found += ["%s:%d: %s" % (rel, n, l.strip()[:140]) for n, l in hits(rel)]
        self.assertEqual(found, [], "code that names src/ or build-output/ (read it from tests/fixtures/legacy-src, or add a reasoned ALLOW entry)")

    def test_allow_list_entries_are_still_needed(self):
        for rel, why in ALLOW.items():
            self.assertTrue(os.path.isfile(os.path.join(REPO, rel)), rel)
            self.assertTrue(why)
            self.assertTrue(list(hits(rel)), "%s has no hit any more: drop its ALLOW entry" % rel)

    def test_negative_control_the_scan_sees_a_read_of_src(self):
        self.assertTrue(OLD_TREE.search("const old = require(path.join(REPO, 'src/main', rel));"))
        self.assertTrue(OLD_TREE.search('SRC_CONTENT = REPO / "src" / "main" / "shia-content"'))
        self.assertTrue(OLD_TREE.search('QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/src/main/prayer-times/index.js"));'))
        self.assertTrue(OLD_TREE.search("cp build-output/mobile-control.html x"))
        self.assertFalse(OLD_TREE.search("configure_file(src/version_config.h.in x)"))
        self.assertTrue(COMMENT.match("    // src/main/x.js is the old one"))


if __name__ == "__main__":
    unittest.main()
