#!/usr/bin/env python3
"""Sign (or verify) update artifacts with an Ed25519 key from keygen.py.

  sign.py --key K.key --mup PKG.mup            add/replace the signature entry inside a .mup (CI builds unsigned packages; the
                                               owner signs offline, ruling 14). A package that --verify would
                                               refuse is not signed: INVALID, exit 1, the file untouched (ruling 826)
  sign.py --key K.key FILE                     write FILE.sig (64 raw bytes), e.g. latest.json -> latest.json.sig
  sign.py --verify --pub K.pub --mup PKG.mup   check signature, package rules and every payload hash; exit 0 when valid
  sign.py --verify --pub K.pub FILE            check FILE against FILE.sig
"""

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ed25519  # noqa: E402
import mup  # noqa: E402


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--key", help="seed file (.key)")
    ap.add_argument("--pub", help="public key file (.pub), with --verify")
    ap.add_argument("--verify", action="store_true")
    ap.add_argument("--mup", help="a .mup package")
    ap.add_argument("file", nargs="?", help="a file to sign/verify with a detached .sig")
    args = ap.parse_args(argv)
    if bool(args.mup) == bool(args.file):
        mup.fail("give exactly one of --mup PKG or FILE")
    if args.verify:
        if not args.pub:
            mup.fail("--verify needs --pub")
        pub = mup.read_public(args.pub)
        if args.mup:
            why = mup.verify_package(args.mup, pub)
        else:
            with open(args.file, "rb") as f:
                data = f.read()
            with open(args.file + ".sig", "rb") as f:
                sig = f.read()
            why = None if ed25519.verify(pub, data, sig) else "bad signature"
        if why:
            print("INVALID: %s" % why)
            return 1
        print("OK")
        return 0
    if not args.key:
        mup.fail("signing needs --key")
    seed = mup.read_seed(args.key)
    if args.mup:
        try:
            mup.set_signature(args.mup, seed)
        except ValueError as e:
            print("INVALID: %s; %s was not signed" % (e, args.mup))
            return 1
        print("signed %s" % args.mup)
    else:
        with open(args.file, "rb") as f:
            data = f.read()
        mup.write_bytes(args.file + ".sig", ed25519.sign(seed, data))
        print("wrote %s.sig" % args.file)
    return 0


if __name__ == "__main__":
    sys.exit(main())
