#!/usr/bin/env python3
"""release.yml / owner gate for the online update feed (ruling 253). Standard library only.

  check_release_feed.py url   <feed url> <owner/repo>                 the configure-time feed URL is exactly
                                                                      https://github.com/<owner/repo>/releases/latest/download/latest.json
  check_release_feed.py exe   <mithnah.exe> <feed url>                the built exe carries that URL (ASCII or UTF-16LE: Qt keeps its literals in UTF-16)
  check_release_feed.py feed  <latest.json> <owner/repo> <tag> [--assets A,B,...]
                                                                      every package URL of the feed is https://github.com/<owner/repo>/releases/download/<tag>/<name>
                                                                      (the VERSIONED tag, never "latest": a feed fetched across a publish must not point at a package of
                                                                      another version), the feed's version is the tag's, and with --assets every named package is attached

Why: the device fetches <feed url> and <feed url>.sig (core/update, ruling 129); "latest" is the one moving name, so it is used only for those two files. The packages the feed
names are pinned by SHA-512 inside the signed feed, so a package URL that moved with "latest" would be refused after a publish. Exit 0 = ok, 1 = refused (reason on stderr)."""
import json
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
    for p in doc["packages"]:
        url = p.get("url", "") if isinstance(p, dict) else ""
        name = url[len(prefix):]
        if "latest" in url.split("/"):
            why.append("package URL points at 'latest': %s" % url)
        elif not url.lower().startswith(prefix.lower()) or not re.fullmatch(r"Mithnah-[0-9A-Za-z.-]+\.mup", name) or "/" in name:
            why.append("package URL is not %s<name>.mup: %s" % (prefix, url))
        else:
            seen.add(name)
        if p.get("kind") not in ("full", "delta"):
            why.append("package kind %r is neither full nor delta" % p.get("kind"))
        if not re.fullmatch(r"[0-9a-f]{128}", str(p.get("sha512", ""))) or not isinstance(p.get("size"), int) or p["size"] <= 0:
            why.append("package %s has no sha512 / size" % (url or "?"))
    if not any(p.get("kind") == "full" for p in doc["packages"] if isinstance(p, dict)):
        why.append("no full package: a device on any other version could not update")
    if assets is not None:
        for name in sorted(seen - set(assets)):
            why.append("the feed names %s but it is not attached to the release" % name)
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
        assets = None
        if len(argv) == 7 and argv[5] == "--assets":
            assets = [a for a in argv[6].split(",") if a]
        elif len(argv) != 5:
            print(__doc__, file=sys.stderr)
            return 2
        with open(argv[2], "rb") as f:
            doc = json.loads(f.read().decode("utf-8"))
        why = check_feed(doc, argv[3], argv[4], assets)
        for w in why:
            print("::error::" + w, file=sys.stderr)
        if not why:
            print("feed ok: %d package(s), all under %s" % (len(doc["packages"]), argv[4]))
        return 1 if why else 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
