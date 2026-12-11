#!/usr/bin/env python3
"""Download the upstream HarfBuzz 15.0.0 release tarball (the version bundled in the pinned uharfbuzz 0.57.0 reference), check its
SHA-256 and extract it. Prints the extracted source directory. Usage: python3 fetch.py [DEST_DIR]   (default out/arabic/hb15-src)"""
import hashlib, os, sys, tarfile, urllib.request
VERSION = '15.0.0'
URL = 'https://github.com/harfbuzz/harfbuzz/releases/download/%s/harfbuzz-%s.tar.xz' % (VERSION, VERSION)
SHA256 = '968536e9abd782f07f7954044c0c4020199fcdd39b41d221ec42d2a3be4a44df'     # recorded on first download (no upstream checksum file)
dest = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'out', 'arabic', 'hb15-src')
dest = os.path.abspath(dest)
os.makedirs(dest, exist_ok=True)
tarball = os.path.join(dest, 'hb.tar.xz')
if not os.path.exists(tarball):
    urllib.request.urlretrieve(URL, tarball)
got = hashlib.sha256(open(tarball, 'rb').read()).hexdigest()
if got != SHA256:
    sys.exit('SHA-256 mismatch for %s: %s' % (URL, got))
src = os.path.join(dest, 'harfbuzz-' + VERSION)
if not os.path.isdir(src):
    with tarfile.open(tarball, 'r:xz') as t:
        t.extractall(dest, filter='data') if sys.version_info >= (3, 12) else t.extractall(dest)
print(src)
