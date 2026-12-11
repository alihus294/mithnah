#!/usr/bin/env python3
"""Builds win32-minos-overrides.json: corrections to win32metadata's SupportedOSPlatform where Microsoft's own API docs
(MicrosoftDocs/sdk-api, the text win32metadata was generated from) say a function exists for DESKTOP apps on an
older Windows than the attribute claims. Typical case: docs say "Windows 8.1, Windows Vista [desktop apps | UWP apps]"
(8.1 = UWP minimum, Vista = desktop minimum) while the metadata keeps only 8.1, so core Winsock (WSAStartup, bind, ...)
would look "Windows 8.1 only".  Only overrides that lower a value to <= 6.1 are stored.

Usage: build_overrides.py --sdk-api <checkout of https://github.com/MicrosoftDocs/sdk-api> [--out win32-minos-overrides.json]
"""
import argparse, glob, gzip, json, os, re, subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
NT = [("windows 2000", "5.0"), ("windows xp", "5.1"), ("windows vista", "6.0"), ("windows 7", "6.1"),
      ("windows 8.1", "6.3"), ("windows 8", "6.2"), ("windows 10", "10.0"), ("windows 11", "10.0")]


def vkey(v):
    a, b = v.split(".")
    return int(a), int(b)


CLEAN = re.compile(r"^Windows [^,\[]+?(?:, Windows [^,\[]+?)*\s*\[[^\]]*\]$")


def min_client(text):
    """Lowest Windows named in a field of the strict form 'Windows A, Windows B [desktop apps | UWP apps]'.
    Free-text fields (KB hotfixes, 'Windows Installer 5.0 on ...') are not interpreted: returns None."""
    text = " ".join(text.replace("\xa0", " ").replace("\\|", "|").split())
    if not CLEAN.match(text):
        return None
    best = None
    for item in re.sub(r"\[[^\]]*\]", "", text.replace("\\|", "|")).split(","):
        t = " ".join(item.replace("\xa0", " ").split()).lower()
        for name, ver in NT:
            if t.startswith(name):
                if best is None or vkey(ver) < vkey(best):
                    best = ver
                break
    return best


def front_list(txt, key):
    m = re.search(r"^%s:[ \t]*\r?\n((?:[ \t]*- .*\r?\n?)+)" % key, txt, re.M)
    return [x.strip()[2:].strip().strip("'\"") for x in m.group(1).splitlines()] if m else []


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sdk-api", required=True)
    ap.add_argument("--minos", default=os.path.join(HERE, "win32-minos.json.gz"))
    ap.add_argument("--out", default=os.path.join(HERE, "win32-minos-overrides.json"))
    a = ap.parse_args()
    meta = json.load(gzip.open(a.minos, "rt", encoding="utf-8"))
    per_dll = meta["dlls"]
    commit = subprocess.run(["git", "-C", a.sdk_api, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    # index: (dll, symbol) -> (doc file, requirement text)
    docs = {}
    for f in glob.glob(os.path.join(a.sdk_api, "sdk-api-src", "content", "*", "*.md")):
        txt = open(f, encoding="utf-8", errors="replace").read(6000)
        c = re.search(r"^req\.target-min-winverclnt:\s*(.*)$", txt, re.M)
        if not c:
            continue
        locs = [x.lower() for x in front_list(txt, "api_location")]
        for sym in front_list(txt, "api_name"):
            for loc in locs:
                docs[(loc, sym)] = (os.path.relpath(f, os.path.join(a.sdk_api, "sdk-api-src", "content")), c.group(1).strip())
    overrides = {}
    for dll, syms in per_dll.items():
        for sym, ver in syms.items():
            if not ver or vkey(ver) <= (6, 1):
                continue
            d = docs.get((dll, sym))
            if not d:
                continue
            lo = min_client(d[1])
            if lo and vkey(lo) <= (6, 1):
                overrides.setdefault(dll, {})[sym] = {"min": lo, "metadata": ver, "doc": d[0], "client": d[1]}
    out = {"source": {"repo": "https://github.com/MicrosoftDocs/sdk-api", "commit": commit,
                      "field": "req.target-min-winverclnt (desktop minimum = lowest Windows named in the field)",
                      "metadata": meta.get("source")},
           "count": sum(len(v) for v in overrides.values()), "overrides": overrides}
    with open(a.out, "w", encoding="utf-8") as f:
        json.dump(out, f, indent=1, sort_keys=True)
    print("overrides: %d in %d DLLs -> %s" % (out["count"], len(overrides), a.out))
    for dll in ("ws2_32.dll",):
        print(dll, sorted(overrides.get(dll, {}))[:8])


main()
