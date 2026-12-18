"""Self-test of tools/ci/check_release_keys.py (the release.yml gate against test public keys):  python3 -m unittest discover -s tools/ci/test"""
import contextlib
import io
import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
CI = os.path.dirname(HERE)
REPO = os.path.abspath(os.path.join(CI, "..", ".."))
sys.path.insert(0, CI)
sys.path.insert(0, os.path.join(REPO, "tools", "update"))
import check_release_keys as crk  # noqa: E402
import ed25519  # noqa: E402

RFC_SEEDS = (  # RFC 8032 section 7.1 secret keys
    "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
    "4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
    "c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7",
    "f5e5767cf153319517630f226876b86c8160cc583bc013744c6bf255f5cc0ee5",
    "833fe62409237b9d62ec77587520911e9a759cec1d19755b7da901b96dca3d42",
)


def read(rel):
    with open(os.path.join(REPO, *rel.split("/")), "r", encoding="utf-8") as f:
        return f.read()


class ReleaseKeyGate(unittest.TestCase):
    def test_every_committed_test_public_key_is_refused(self):
        pubs = [read("tools/update/test-keys/" + n).strip() for n in sorted(os.listdir(os.path.join(REPO, "tools", "update", "test-keys"))) if n.endswith(".pub")]
        self.assertGreaterEqual(len(pubs), 2)
        for k in pubs:
            self.assertTrue(re.fullmatch(r"[0-9a-f]{64}", k))
            p = crk.check([("A", k)])
            self.assertEqual(len(p), 1, k)
            self.assertIn("TEST key", p[0])

    def test_the_key_derived_from_every_committed_test_seed_is_refused(self):
        for n in sorted(os.listdir(os.path.join(REPO, "tools", "update", "test-keys"))):
            if not n.endswith(".key"):
                continue
            seed = re.search(r"^seed ([0-9a-f]{64})$", read("tools/update/test-keys/" + n), re.M).group(1)
            pub = ed25519.public_key(bytes.fromhex(seed)).hex()
            self.assertTrue(any("TEST key" in x for x in crk.check([("A", pub)])), n)

    def test_the_rfc8032_vectors_are_listed_and_refused(self):
        for seed in RFC_SEEDS:
            pub = ed25519.public_key(bytes.fromhex(seed)).hex()
            self.assertIn(pub, crk.RFC8032_PUBLIC_KEYS)
            self.assertTrue(crk.check([("B", pub)]))

    def test_a_fresh_key_is_accepted(self):
        pub = ed25519.public_key(os.urandom(32)).hex()
        self.assertEqual(crk.check([("A", pub), ("B", ed25519.public_key(os.urandom(32)).hex())]), [])

    def test_bad_formats_are_refused(self):
        a = open(os.path.join(REPO, "tools", "update", "test-keys", "test-key-a.pub")).read().strip()
        for bad in (a.upper(), a[:-1], a + "0", "", "z" * 64, "0" * 64):
            self.assertTrue(crk.check([("A", bad)]), bad)

    def test_slot_b_is_checked_too(self):
        a = ed25519.public_key(os.urandom(32)).hex()
        b = read("tools/update/test-keys/test-key-b.pub").strip()
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.assertEqual(crk.main([a, b]), 1)
            self.assertEqual(crk.main([a, ed25519.public_key(os.urandom(32)).hex()]), 0)
            self.assertEqual(crk.main([a, ""]), 0)
        self.assertIn("MITHNAH_UPDATE_PUBKEY_B", buf.getvalue())

    def test_the_same_key_in_both_slots_is_refused(self):
        # Ruling 440: B is the separate recovery key. (Whether B may be empty is release.yml's decision: test_release_key_policy.py.)
        a = ed25519.public_key(os.urandom(32)).hex()
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.assertEqual(crk.main([a, a]), 1)
        self.assertIn("same key", buf.getvalue())


class ReleaseWorkflowUsesTheGate(unittest.TestCase):
    def test_gate_runs_before_the_key_reaches_the_build(self):
        wf = read(".github/workflows/release.yml")
        self.assertIn("tools/ci/check_release_keys.py", wf)
        self.assertLess(wf.index("tools/ci/check_release_keys.py"), wf.index("KEY_FLAGS=$flags"))
        self.assertLess(wf.index("tools/ci/check_release_keys.py"), wf.index("Configure + build"))


if __name__ == "__main__":
    unittest.main()
