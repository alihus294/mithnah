#!/usr/bin/env python3
"""Licence notices of the shipped tree (work order P, PHASE7-ORDERS "Licences are required, not optional").

packaging/licenses/manifest.json lists every notice that must ship in app\\licenses\\ (Qt LGPLv3 text and source offer, the bundled fonts,
GeoNames, the IANA tz notice, the GCC / MinGW runtime, every vendored library, the project's own licence). Each entry names where its text
comes from and the SHA-256 of that text:

  kind "committed"      packaging/licenses/texts/<file>: a copy of the official upstream file (the entry records the upstream URL and the
                        retrieval date) or a notice written for this project (the entry says "authored")
  kind "repo"           a licence file that already lives in the source tree (core/third_party/miniz/LICENSE, the OFL texts next to the fonts,
                        the top-level LICENSE): copied at stage time, so the shipped text can never drift from the vendored library's own file
  kind "header-comment" the notice sits in the header comment of a vendored source file (fdlibm, qrcodegen: no separate licence file upstream):
                        the first /* ... */ block that contains the entry's "contains" string, with the comment decoration removed

All hashes are of the text with LF line endings (a Windows checkout with autocrlf must give the same hashes).

  licences.py verify --repo R                 every text can be produced and matches its recorded SHA-256 (CI, Linux)
  licences.py stage  --repo R --dest D        writes D\\<file> for every entry, D\\NOTICES.txt (generated index) and D\\manifest.json
  licences.py hashes --repo R                 prints the actual SHA-256 of every entry (for the person who updates the manifest)
Exit code 0 = fine, 1 = a problem (every problem is printed), 2 = bad usage.
"""
import argparse
import hashlib
import json
import os
import re
import sys

REL_MANIFEST = "packaging/licenses/manifest.json"
REL_TEXTS = "packaging/licenses/texts"
NAME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._+-]{0,80}\.txt$")


def lf(data):
    return data.replace(b"\r\n", b"\n").replace(b"\r", b"\n")


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def load_manifest(repo):
    with open(os.path.join(repo, *REL_MANIFEST.split("/")), "r", encoding="utf-8") as f:
        m = json.load(f)
    if m.get("schema") != "mithnah-licences/1" or not isinstance(m.get("entries"), list):
        raise ValueError("manifest.json: schema must be mithnah-licences/1 with an entries list")
    return m


def header_comment(data, contains):
    text = data.decode("utf-8", "replace")
    for block in re.finditer(r"/\*(.*?)\*/", text, re.S):
        body = block.group(1)
        if contains not in body:
            continue
        lines = []
        for raw in body.split("\n"):
            s = raw.strip()
            if s.startswith("*"):
                s = s[1:]
                if s.startswith(" "):
                    s = s[1:]
            lines.append(s.rstrip())
        while lines and not lines[0].strip():
            lines.pop(0)
        while lines and not lines[-1].strip():
            lines.pop()
        return ("\n".join(lines) + "\n").encode("utf-8")
    raise ValueError("no header comment containing %r" % contains)


def render(entry, repo):
    """The bytes of one notice, LF line endings. Raises ValueError/OSError with a readable message."""
    origin = entry["origin"]
    kind = origin["kind"]
    if kind == "committed":
        path = os.path.join(repo, *(REL_TEXTS + "/" + origin["file"]).split("/"))
        with open(path, "rb") as f:
            return lf(f.read())
    if kind == "repo":
        path = os.path.join(repo, *origin["path"].split("/"))
        with open(path, "rb") as f:
            return lf(f.read())
    if kind == "header-comment":
        path = os.path.join(repo, *origin["path"].split("/"))
        with open(path, "rb") as f:
            return header_comment(lf(f.read()), origin["contains"])
    raise ValueError("unknown origin kind %r" % kind)


def problems_in_manifest(m):
    out = []
    seen_ids, seen_files = set(), set()
    for i, e in enumerate(m["entries"]):
        tag = "entries[%d] (%s)" % (i, e.get("id", "?"))
        for k in ("id", "component", "licence", "file", "origin", "sha256"):
            if k not in e:
                out.append("%s: missing field %r" % (tag, k))
        if "id" in e:
            if e["id"] in seen_ids:
                out.append("%s: duplicate id" % tag)
            seen_ids.add(e["id"])
        f = e.get("file", "")
        if not NAME_RE.match(f) or f.upper() in ("NOTICES.TXT",):
            out.append("%s: file %r is not a plain *.txt name (NOTICES.txt is generated)" % (tag, f))
        if f.lower() in seen_files:
            out.append("%s: duplicate file name %r" % (tag, f))
        seen_files.add(f.lower())
        o = e.get("origin", {})
        k = o.get("kind")
        if k == "committed" and not o.get("file"):
            out.append("%s: committed origin needs 'file'" % tag)
        if k == "committed" and not (o.get("url") or o.get("authored")):
            out.append("%s: a committed text needs the upstream 'url' (or authored: true)" % tag)
        if k == "repo" and not o.get("path"):
            out.append("%s: repo origin needs 'path'" % tag)
        if k == "header-comment" and not (o.get("path") and o.get("contains")):
            out.append("%s: header-comment origin needs 'path' and 'contains'" % tag)
        if k not in ("committed", "repo", "header-comment"):
            out.append("%s: unknown origin kind %r" % (tag, k))
        if not re.fullmatch(r"[0-9a-f]{64}", e.get("sha256", "")):
            out.append("%s: sha256 is not 64 lowercase hex digits" % tag)
    return out


def render_all(m, repo):
    """-> (list of (entry, bytes), problems)"""
    rendered, problems = [], problems_in_manifest(m)
    for e in m["entries"]:
        try:
            data = render(e, repo)
        except (OSError, ValueError, KeyError) as ex:
            problems.append("%s: cannot produce the text: %s" % (e.get("id", "?"), ex))
            continue
        if not data.strip():
            problems.append("%s: the text is empty" % e["id"])
        got = sha256(data)
        if got != e.get("sha256"):
            problems.append("%s: SHA-256 is %s but the manifest says %s (the licence file changed: read it, then update the manifest)"
                            % (e["id"], got, e.get("sha256")))
        rendered.append((e, data))
    return rendered, problems


def notices_text(m):
    out = ["Mithnah - licences of the software and data it contains",
           "مئذنة - تراخيص البرامج والبيانات المضمّنة",
           "",
           "Mithnah itself: MIT License (Mithnah-MIT.txt). The components below keep their own licences; each text is in this folder.",
           "Qt and the GCC runtime are separate DLLs in the app folder: how to get their source and how to replace them is in Source-offer.txt.",
           ""]
    for n, e in enumerate(m["entries"], 1):
        out.append("[%d] %s" % (n, e["component"]))
        out.append("    licence: %s" % e["licence"])
        out.append("    text:    %s" % e["file"])
        if e.get("note"):
            out.append("    note:    %s" % e["note"])
        o = e["origin"]
        if o["kind"] == "committed" and o.get("url"):
            out.append("    from:    %s" % o["url"])
        out.append("")
    return "\n".join(out)


def cmd_verify(repo):
    m = load_manifest(repo)
    _, problems = render_all(m, repo)
    for p in problems:
        print("LICENCES FAIL: " + p)
    if problems:
        return 1
    print("licences: %d texts produced, every SHA-256 matches packaging/licenses/manifest.json" % len(m["entries"]))
    return 0


def cmd_hashes(repo):
    m = load_manifest(repo)
    bad = 0
    for e in m["entries"]:
        try:
            print("%s  %s" % (sha256(render(e, repo)), e["id"]))
        except (OSError, ValueError, KeyError) as ex:
            print("ERROR  %s: %s" % (e.get("id", "?"), ex))
            bad = 1
    return bad


def cmd_stage(repo, dest):
    m = load_manifest(repo)
    rendered, problems = render_all(m, repo)
    if problems:
        for p in problems:
            print("LICENCES FAIL: " + p)
        return 1
    os.makedirs(dest, exist_ok=True)
    for e, data in rendered:
        with open(os.path.join(dest, e["file"]), "wb") as f:
            f.write(data)
    with open(os.path.join(dest, "NOTICES.txt"), "wb") as f:
        f.write(notices_text(m).encode("utf-8"))
    with open(os.path.join(dest, "manifest.json"), "wb") as f:
        with open(os.path.join(repo, *REL_MANIFEST.split("/")), "rb") as src:
            f.write(lf(src.read()))
    print("licences: %d texts + NOTICES.txt + manifest.json -> %s" % (len(rendered), dest))
    return 0


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("command", choices=("verify", "stage", "hashes"))
    ap.add_argument("--repo", default=".")
    ap.add_argument("--dest")
    a = ap.parse_args(argv)
    repo = os.path.abspath(a.repo)
    if a.command == "verify":
        return cmd_verify(repo)
    if a.command == "hashes":
        return cmd_hashes(repo)
    if not a.dest:
        print("stage needs --dest", file=sys.stderr)
        return 2
    return cmd_stage(repo, a.dest)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
