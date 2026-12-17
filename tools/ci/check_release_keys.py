#!/usr/bin/env python3
"""release.yml gate: refuse the update public keys whose private half is in the repository (or in a published RFC) as production keys.

  python tools/ci/check_release_keys.py <KEY_A hex> [<KEY_B hex>]

Why: core/update trusts exactly the keys compiled in as -DMITHNAH_UPDATE_PUBKEY_A/_B. tools/update/test-keys/*.key are committed on purpose
for the unit tests, so a release built with one of their public keys would accept updates signed by ANYONE who has read this repository, and
the same holds for the Ed25519 test vectors of RFC 8032 section 7.1 that the unit tests use. The known test keys are:
  * every tools/update/test-keys/*.pub
  * the public key derived from every tools/update/test-keys/*.key seed (so a renamed .pub cannot hide one)
  * the RFC 8032 section 7.1 test vector public keys (listed below)
Exit 0 = every given key is a plausible production key; 1 = a test key, or not 64 lowercase hex characters.
"""
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
UPDATE = os.path.join(HERE, "..", "update")

# RFC 8032 section 7.1: TEST 1, 2, 3, 1023 and SHA(abc) public keys (the first three are used by tests/unit/update); test_check_release_keys.py
# re-derives every one of them from the published seed, so a typo here fails the self-test
RFC8032_PUBLIC_KEYS = {
    "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a": "RFC 8032 test vector 1",
    "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c": "RFC 8032 test vector 2",
    "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025": "RFC 8032 test vector 3",
    "278117fc144c72340f67d0f2316e8386ceffbf2b2428c9c51fef7c597f1d426e": "RFC 8032 test vector 4 (1023 bytes)",
    "ec172b93ad5e563bf4932c70e1245034c35467ef2efd4d64ebf819683467e2bf": "RFC 8032 test vector SHA(abc)",
}


def known_test_keys(update_dir=UPDATE):
    keys = dict(RFC8032_PUBLIC_KEYS)
    for pub in glob.glob(os.path.join(update_dir, "test-keys", "*.pub")):
        with open(pub, "r", encoding="utf-8") as f:
            keys[f.read().strip().lower()] = "tools/update/test-keys/" + os.path.basename(pub)
    sys.path.insert(0, update_dir)
    try:
        import ed25519  # noqa: E402
        for kf in glob.glob(os.path.join(update_dir, "test-keys", "*.key")):
            with open(kf, "r", encoding="utf-8") as f:
                m = re.search(r"^seed ([0-9a-fA-F]{64})\s*$", f.read(), re.M)
            if m:
                keys[ed25519.public_key(bytes.fromhex(m.group(1))).hex()] = "derived from tools/update/test-keys/" + os.path.basename(kf)
    except ImportError:
        pass
    finally:
        sys.path.remove(update_dir)
    return keys


def check(keys_given, update_dir=UPDATE):
    problems = []
    known = known_test_keys(update_dir)
    for name, k in keys_given:
        if not re.fullmatch(r"[0-9a-f]{64}", k):
            problems.append("%s is not 64 lowercase hex characters" % name)
            continue
        if k in known:
            problems.append("%s is a TEST key (%s): its private key is public, so anyone could sign an update this release would accept" % (name, known[k]))
        if k == "0" * 64:
            problems.append("%s is all zeros" % name)
    if len(keys_given) == 2 and keys_given[0][1] and keys_given[0][1] == keys_given[1][1]:
        problems.append("%s and %s are the same key: B must be the separate recovery key (ruling 440)" % (keys_given[0][0], keys_given[1][0]))
    return problems


def main(argv):
    if not argv or len(argv) > 2:
        print("usage: check_release_keys.py <KEY_A> [<KEY_B>]", file=sys.stderr)
        return 2
    given = [("MITHNAH_UPDATE_PUBKEY_A", argv[0])]
    if len(argv) == 2 and argv[1]:
        given.append(("MITHNAH_UPDATE_PUBKEY_B", argv[1]))
    problems = check(given)
    for p in problems:
        print("::error title=update public key::" + p)
    if problems:
        return 1
    print("update public key(s) are not known test keys (%d known test keys checked)" % len(known_test_keys()))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
