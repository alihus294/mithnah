#!/usr/bin/env python3
"""Check on the staged tree (work order P): fails when a file the app needs is missing, or when the staged content differs from the source.

  python tools/ci/check_stage.py <staged folder> [--repo .] [--pack content.pack] [--tree]
    <staged folder>   what tools/ci/stage.ps1 wrote: launcher.exe + app\\...
    --pack FILE       the content pack that was handed to stage.ps1: the staged app/content/content.pack must be byte-identical
    --tree            app/.mithnah-tree (the launcher's tree manifest, tools/ci/tree_manifest.ps1) must exist and list EVERY file under
                      app/ with the right SHA-512 and size, so the licences and the content are part of the update rollback source

What is checked (every problem is printed; exit 1 when there is one):
  1  every path of tools/ci/stage-required.txt exists, non-empty
  2  app/content/data and app/content/tz hold exactly the files of content/data and content/tz of the source tree, byte for byte
  3  every IANA zone name of content/data/cities.json ("zones") has a TZif file under app/content/tz (a city whose zone file is missing
     would leave the wall on the wrong clock)
  4  every notice of packaging/licenses/manifest.json is in app/licenses with the recorded SHA-256, plus NOTICES.txt and manifest.json
  5  the content pack is not an empty file and starts with the pack magic
Only the Python standard library. Used on the Windows runner by ci.yml and release.yml, and on Linux by the self-test.
"""
import argparse
import hashlib
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import licences  # noqa: E402

PACK_MAGIC = b"MPCK"  # core/content/pack_reader.h, tools/content/pack.py


def file_hash(path, algo="sha256"):
    h = hashlib.new(algo)
    with open(path, "rb") as f:
        for blk in iter(lambda: f.read(1 << 20), b""):
            h.update(blk)
    return h.hexdigest()


def tree(root):
    out = {}
    for d, _, names in os.walk(root):
        for n in names:
            p = os.path.join(d, n)
            out[os.path.relpath(p, root).replace(os.sep, "/")] = p
    return out


def read_required(path):
    out = []
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            s = line.strip()
            if s and not s.startswith("#"):
                out.append(s)
    return out


def compare_dirs(label, src_dir, dst_dir, problems):
    src, dst = tree(src_dir), tree(dst_dir)
    for rel in sorted(set(src) - set(dst)):
        problems.append("%s: %s is missing from the staged tree" % (label, rel))
    for rel in sorted(set(dst) - set(src)):
        problems.append("%s: %s is staged but not in the source tree" % (label, rel))
    for rel in sorted(set(src) & set(dst)):
        if file_hash(src[rel]) != file_hash(dst[rel]):
            problems.append("%s: %s differs from the source file" % (label, rel))
    return len(src)


def check_tree_manifest(app_dir, problems):
    mpath = os.path.join(app_dir, ".mithnah-tree")
    if not os.path.isfile(mpath):
        problems.append("tree manifest: app/.mithnah-tree does not exist")
        return
    with open(mpath, "r", encoding="utf-8", newline="") as f:
        lines = f.read().replace("\r", "").split("\n")
    if len(lines) < 3 or lines[0] != "mithnah-tree 1" or not lines[1].startswith("version "):
        problems.append("tree manifest: bad header")
        return
    listed = {}
    for line in lines[2:]:
        if not line:
            continue
        parts = line.split(" ", 3)
        if len(parts) != 4 or parts[0] != "file":
            problems.append("tree manifest: bad line %r" % line[:60])
            continue
        listed[parts[3]] = (parts[1], int(parts[2]))
    have = tree(app_dir)
    have.pop(".mithnah-tree", None)
    for rel in sorted(set(have) - set(listed)):
        problems.append("tree manifest: app/%s is not listed" % rel)
    for rel in sorted(set(listed) - set(have)):
        problems.append("tree manifest: app/%s is listed but not there" % rel)
    for rel in sorted(set(have) & set(listed)):
        sha, size = listed[rel]
        if os.path.getsize(have[rel]) != size or file_hash(have[rel], "sha512") != sha:
            problems.append("tree manifest: app/%s does not match its entry" % rel)


def run(stage, repo, pack, want_tree, required_file):
    problems = []
    stage = os.path.abspath(stage)
    if not os.path.isdir(stage):
        return ["%s is not a folder" % stage]
    # 1
    required = read_required(required_file)
    for rel in required:
        p = os.path.join(stage, *rel.split("/"))
        if not os.path.isfile(p):
            problems.append("required file missing: %s" % rel)
        elif os.path.getsize(p) == 0:
            problems.append("required file is empty: %s" % rel)
    # 2
    n_data = n_tz = 0
    for sub in ("data", "tz"):
        src = os.path.join(repo, "content", sub)
        dst = os.path.join(stage, "app", "content", sub)
        if not os.path.isdir(src):
            problems.append("source folder content/%s not found under %s" % (sub, repo))
        elif not os.path.isdir(dst):
            problems.append("staged folder app/content/%s does not exist" % sub)
        else:
            n = compare_dirs("content/" + sub, src, dst, problems)
            if sub == "data":
                n_data = n
            else:
                n_tz = n
    # 3
    cities = os.path.join(stage, "app", "content", "data", "cities.json")
    if os.path.isfile(cities):
        try:
            with open(cities, "r", encoding="utf-8") as f:
                zones = json.load(f)["zones"]
            for z in zones:
                zp = os.path.join(stage, "app", "content", "tz", *z.split("/"))
                if not os.path.isfile(zp):
                    problems.append("zone %s (cities.json) has no file in app/content/tz" % z)
        except (OSError, ValueError, KeyError, TypeError) as ex:
            problems.append("cannot read the zone list of staged cities.json: %s" % ex)
    # 4
    lic_dir = os.path.join(stage, "app", "licenses")
    try:
        m = licences.load_manifest(repo)
    except (OSError, ValueError) as ex:
        problems.append("cannot read packaging/licenses/manifest.json: %s" % ex)
        m = {"entries": []}
    for e in m["entries"]:
        p = os.path.join(lic_dir, e["file"])
        if not os.path.isfile(p):
            problems.append("licence text missing: app/licenses/%s (%s)" % (e["file"], e["id"]))
        else:
            with open(p, "rb") as f:
                got = licences.sha256(licences.lf(f.read()))
            if got != e["sha256"]:
                problems.append("licence text differs from the manifest: app/licenses/%s" % e["file"])
    for extra in ("NOTICES.txt", "manifest.json"):
        p = os.path.join(lic_dir, extra)
        if not os.path.isfile(p) or os.path.getsize(p) == 0:
            problems.append("app/licenses/%s is missing or empty" % extra)
    # 5
    staged_pack = os.path.join(stage, "app", "content", "content.pack")
    if os.path.isfile(staged_pack):
        with open(staged_pack, "rb") as f:
            head = f.read(len(PACK_MAGIC))
        if head != PACK_MAGIC:
            problems.append("app/content/content.pack does not start with the pack magic %r" % PACK_MAGIC)
        if pack and file_hash(pack) != file_hash(staged_pack):
            problems.append("app/content/content.pack differs from %s" % pack)
    # tree manifest
    if want_tree:
        check_tree_manifest(os.path.join(stage, "app"), problems)
    if not problems:
        print("check_stage PASS: %d required files, %d data files and %d tz files identical to the source, %d licence texts"
              % (len(required), n_data, n_tz, len(m["entries"])))
    return problems


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("stage")
    ap.add_argument("--repo", default=os.path.join(HERE, "..", ".."))
    ap.add_argument("--pack", default="")
    ap.add_argument("--tree", action="store_true")
    ap.add_argument("--required", default=os.path.join(HERE, "stage-required.txt"))
    a = ap.parse_args(argv)
    problems = run(a.stage, os.path.abspath(a.repo), a.pack, a.tree, a.required)
    for p in problems:
        print("check_stage FAIL: " + p)
    if problems:
        print("check_stage: %d problem(s)" % len(problems))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
