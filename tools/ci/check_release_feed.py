#!/usr/bin/env python3
"""release.yml / owner gate for the online update feed (ruling 253). Standard library only.

  check_release_feed.py url   <feed url> <owner/repo>                 the configure-time feed URL is exactly
                                                                      https://github.com/<owner/repo>/releases/latest/download/latest.json
  check_release_feed.py exe   <mithnah.exe> <feed url>                the built exe carries that URL (ASCII or UTF-16LE: Qt keeps its literals in UTF-16)
  check_release_feed.py feed  <latest.json> <owner/repo> <tag> [--assets A,B,...] [--dir DIR]
                                                                      every package URL of the feed is https://github.com/<owner/repo>/releases/download/<tag>/<name>
                                                                      (the VERSIONED tag, never "latest": a feed fetched across a publish must not point at a package of
                                                                      another version), the feed's version is the tag's, every package file name carries the tag's version,
                                                                      a delta names its baseVersion (an older X.Y.Z) and a full package none, with --assets every named
                                                                      package is attached, and with --dir every named package is a file of DIR with the feed's size and sha512

Why: the device fetches <feed url> and <feed url>.sig (core/update, ruling 129); "latest" is the one moving name, so it is used only for those two files. The packages the feed
names are pinned by SHA-512 inside the signed feed, so a package URL that moved with "latest" would be refused after a publish. Exit 0 = ok, 1 = refused (reason on stderr)."""
import hashlib
import json
import os
import re
import sys


def feed_url_for(repo):
    return "https://github.com/%s/releases/latest/download/latest.json" % repo


def check_url(url, repo):
    """None when `url` is the one feed URL of this repository; else the reason."""
    if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", repo or ""):
        return "repository '%s' is not owner/name" % repo
    want = feed_url_for(repo)
    if url != want and url.lower() != want.lower():
        return "feed URL '%s' is not %s (ruling 253: the signature is the same URL plus .sig, the packages are named by the feed)" % (url, want)
    if not url.startswith("https://"):
        return "feed URL is not https"
    return None


def _version_tuple(text):
    m = re.fullmatch(r"([0-9]+)\.([0-9]+)\.([0-9]+)", text) if isinstance(text, str) else None
    return tuple(int(x) for x in m.groups()) if m else None


def carries_version(name, version):
    """The file name holds the version as a whole token (1.0.1 is not in Mithnah-1.0.10-full.mup nor in Mithnah-11.0.1-full.mup)."""
    return re.search(r"(?<![0-9.])%s(?![0-9]|\.[0-9])" % re.escape(version), name) is not None


def package_name(url, repo, tag):
    """The file name of a package URL that is under the versioned tag of this repository, else None."""
    prefix = "https://github.com/%s/releases/download/%s/" % (repo, tag)
    name = url[len(prefix):]
    if "latest" in url.split("/") or not url.lower().startswith(prefix.lower()) or not re.fullmatch(r"Mithnah-[0-9A-Za-z.-]+\.mup", name) or "/" in name:
        return None
    return name


def check_feed(doc, repo, tag, assets=None):
    """List of reasons (empty = fine) for a parsed latest.json."""
    why = []
    if not re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", tag or ""):
        return ["tag '%s' is not vX.Y.Z" % tag]
    if not isinstance(doc, dict) or not isinstance(doc.get("packages"), list) or not doc["packages"]:
        return ["the feed has no packages"]
    if doc.get("version") != tag[1:]:
        why.append("the feed says version %r, the tag is %s" % (doc.get("version"), tag))
    prefix = "https://github.com/%s/releases/download/%s/" % (repo, tag)
    seen = set()
    for i, p in enumerate(doc["packages"], 1):
        if not isinstance(p, dict):
            why.append("package #%d is not an object (it is %s): %r" % (i, type(p).__name__, p))
            continue
        url = p.get("url", "")
        url = url if isinstance(url, str) else ""
        name = package_name(url, repo, tag)
        if "latest" in url.split("/"):
            why.append("package URL points at 'latest': %s" % url)
        elif name is None:
            why.append("package URL is not %s<name>.mup: %s" % (prefix, url))
        else:
            seen.add(name)
            if not carries_version(name, tag[1:]):
                why.append("package file name %s does not carry the tag's version %s" % (name, tag[1:]))
        kind = p.get("kind")
        if kind not in ("full", "delta"):
            why.append("package kind %r is neither full nor delta" % kind)
        elif kind == "delta":
            base = p.get("baseVersion")
            if _version_tuple(base) is None:
                why.append("delta package %s has no baseVersion X.Y.Z (got %r)" % (url or "?", base))
            elif _version_tuple(base) >= _version_tuple(tag[1:]):
                why.append("delta package %s has baseVersion %s, not older than %s" % (url or "?", base, tag[1:]))
        elif "baseVersion" in p:
            why.append("full package %s carries a baseVersion" % (url or "?"))
        if not re.fullmatch(r"[0-9a-f]{128}", str(p.get("sha512", ""))) or not isinstance(p.get("size"), int) or isinstance(p.get("size"), bool) or p["size"] <= 0:
            why.append("package %s has no sha512 / size" % (url or "?"))
    if not any(isinstance(p, dict) and p.get("kind") == "full" for p in doc["packages"]):
        why.append("no full package: a device on any other version could not update")
    if assets is not None:
        for name in sorted(seen - set(assets)):
            why.append("the feed names %s but it is not attached to the release" % name)
    return why


def check_dir(doc, repo, tag, directory):
    """List of reasons (empty = fine): every package the feed names is a file of `directory` with the feed's size and sha512. Packages that are not objects or whose URL
    is not under the versioned tag are reported by check_feed and skipped here."""
    why = []
    for p in doc.get("packages", []) if isinstance(doc, dict) else []:
        if not isinstance(p, dict) or not isinstance(p.get("url"), str):
            continue
        name = package_name(p["url"], repo, tag)
        if name is None:
            continue
        path = os.path.join(directory, name)
        if not os.path.isfile(path):
            why.append("the feed names %s but there is no such file in %s" % (name, directory))
            continue
        size = os.path.getsize(path)
        if size != p.get("size"):
            why.append("%s is %d bytes, the feed says %r" % (name, size, p.get("size")))
        h = hashlib.sha512()
        with open(path, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
        if h.hexdigest() != p.get("sha512"):
            why.append("%s has sha512 %s..., the feed says %s..." % (name, h.hexdigest()[:16], str(p.get("sha512"))[:16]))
    return why


def exe_carries(path, url):
    with open(path, "rb") as f:
        data = f.read()
    return url.encode("ascii") in data or url.encode("utf-16-le") in data


def main(argv):
    if len(argv) >= 4 and argv[1] == "url":
        why = check_url(argv[2], argv[3])
        if why:
            print("::error::" + why, file=sys.stderr)
            return 1
        print("feed URL ok: " + argv[2])
        return 0
    if len(argv) == 4 and argv[1] == "exe":
        if not exe_carries(argv[2], argv[3]):
            print("::error::%s does not carry the feed URL %s: the configure-time value did not reach the build" % (argv[2], argv[3]), file=sys.stderr)
            return 1
        print("%s carries the feed URL" % argv[2])
        return 0
    if len(argv) >= 5 and argv[1] == "feed":
        assets, directory, rest = None, None, argv[5:]
        while rest:
            if rest[0] == "--assets" and len(rest) >= 2 and assets is None:
                assets = [a for a in rest[1].split(",") if a]
            elif rest[0] == "--dir" and len(rest) >= 2 and directory is None:
                directory = rest[1]
            else:
                print(__doc__, file=sys.stderr)
                return 2
            rest = rest[2:]
        with open(argv[2], "rb") as f:
            doc = json.loads(f.read().decode("utf-8"))
        why = check_feed(doc, argv[3], argv[4], assets)
        if directory is not None:
            why += check_dir(doc, argv[3], argv[4], directory)
        for w in why:
            print("::error::" + w, file=sys.stderr)
        if not why:
            print("feed ok: %d package(s), all under %s%s" % (len(doc["packages"]), argv[4], ", files match size and sha512" if directory is not None else ""))
        return 1 if why else 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
