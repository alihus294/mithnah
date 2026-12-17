"""Ruling 440 (coherence finding D1): release.yml requires BOTH update public keys, A and B.

Runs the real `run:` blocks of release.yml (parsed from the file, not copied) under each combination of repository variables:
- the key step (bash): both keys set, each 64 lowercase hex, distinct, not a test key -> both compiled in. A only -> fails unless
  MITHNAH_RELEASE_SINGLE_KEY=true (with a ::warning). Neither -> fails unless MITHNAH_RELEASE_WITHOUT_UPDATE_KEY=true (with a ::warning).
  B only, A == B, or a malformed key -> fails, whatever the overrides say.
- the generated-header step (pwsh, ruling 327): slot B must hold key B in a two-key release; empty only in the single-key or unkeyed release.

    python3 -m unittest discover -s tools/ci/test -p 'test_*.py'
"""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))

try:
    import yaml
except ImportError:
    yaml = None
UNDER_CI = bool(os.environ.get("CI"))          # GitHub Actions sets CI=true: there a missing tool fails these tests instead of skipping them


class ToolsUnderCI(unittest.TestCase):
    @unittest.skipUnless(UNDER_CI, "only under CI")
    def test_the_tools_these_tests_need_are_there(self):
        self.assertIsNotNone(yaml, "PyYAML is missing under CI: the release.yml tests of this file would not run")
        self.assertIsNotNone(shutil.which("pwsh"), "pwsh is missing under CI: the header-step tests of this file would not run")

KEY_A = "1f" * 32          # not test keys (tools/update/test-keys), not all zeros
KEY_B = "2e" * 32
HDR = "build/core/update/generated/update_trusted_keys_config.h"


def steps():
    with open(os.path.join(REPO, ".github", "workflows", "release.yml"), encoding="utf-8") as f:
        return yaml.safe_load(f)["jobs"]["release"]["steps"]


def step(needle):
    got = [s for s in steps() if needle in s.get("name", "")]
    assert len(got) == 1, (needle, [s.get("name") for s in got])
    return got[0]


def env_for(s, variables):
    """The step's env, with each `${{ vars.NAME }}` replaced by variables.get(NAME, "") (GitHub gives "" for an unset variable)."""
    out = {}
    for k, v in (s.get("env") or {}).items():
        v = str(v)
        if v.startswith("${{ vars.") and v.endswith(" }}"):
            out[k] = variables.get(v[len("${{ vars."):-3].strip(), "")
        else:
            out[k] = v
    return out


@unittest.skipIf(yaml is None and not UNDER_CI, "PyYAML is not installed (under CI this fails instead)")
class KeyStep(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.step = step("Update public key")
        cls.tmp = tempfile.mkdtemp()
        cls.bin = os.path.join(cls.tmp, "bin")
        os.makedirs(cls.bin)
        shim = os.path.join(cls.bin, "python")                 # the workflow says `python`; the runner's python3 is the same interpreter here
        with open(shim, "w") as f:
            f.write('#!/bin/sh\nexec "%s" "$@"\n' % sys.executable)
        os.chmod(shim, 0o755)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def run_step(self, **variables):
        ghenv = os.path.join(self.tmp, "github_env")
        open(ghenv, "w").close()
        env = {"PATH": self.bin + os.pathsep + os.environ.get("PATH", ""), "GITHUB_ENV": ghenv, "HOME": self.tmp}
        env.update(env_for(self.step, variables))
        r = subprocess.run(["bash", "-e", "-o", "pipefail", "-c", self.step["run"]], cwd=REPO, env=env, capture_output=True, text=True, timeout=60)
        with open(ghenv) as f:
            exported = dict(l.rstrip("\n").split("=", 1) for l in f if "=" in l)
        return r.returncode, r.stdout + r.stderr, exported

    def ok(self, out, exported, mode, flags):
        self.assertEqual(exported.get("KEY_MODE"), mode, out)
        self.assertEqual(exported.get("KEY_FLAGS"), flags, out)

    def test_both_keys_build_both_slots_without_a_warning(self):
        rc, out, exp = self.run_step(MITHNAH_UPDATE_PUBKEY_A=KEY_A, MITHNAH_UPDATE_PUBKEY_B=KEY_B)
        self.assertEqual(rc, 0, out)
        self.ok(out, exp, "two", "-DMITHNAH_UPDATE_PUBKEY_A=%s -DMITHNAH_UPDATE_PUBKEY_B=%s" % (KEY_A, KEY_B))
        self.assertNotIn("::warning", out)

    def test_both_keys_ignore_the_overrides(self):
        rc, out, exp = self.run_step(MITHNAH_UPDATE_PUBKEY_A=KEY_A, MITHNAH_UPDATE_PUBKEY_B=KEY_B,
                                     MITHNAH_RELEASE_SINGLE_KEY="true", MITHNAH_RELEASE_WITHOUT_UPDATE_KEY="true")
        self.assertEqual(rc, 0, out)
        self.ok(out, exp, "two", "-DMITHNAH_UPDATE_PUBKEY_A=%s -DMITHNAH_UPDATE_PUBKEY_B=%s" % (KEY_A, KEY_B))

    def test_a_only_fails_without_the_single_key_override(self):
        for variables in ({}, {"MITHNAH_RELEASE_SINGLE_KEY": "yes"}, {"MITHNAH_RELEASE_SINGLE_KEY": "TRUE"}, {"MITHNAH_RELEASE_WITHOUT_UPDATE_KEY": "true"}):
            rc, out, exp = self.run_step(MITHNAH_UPDATE_PUBKEY_A=KEY_A, **variables)
            self.assertNotEqual(rc, 0, (variables, out))
            self.assertIn("MITHNAH_UPDATE_PUBKEY_B", out)
            self.assertNotIn("KEY_FLAGS", exp)

    def test_a_only_with_the_single_key_override_warns_and_builds_slot_a(self):
        rc, out, exp = self.run_step(MITHNAH_UPDATE_PUBKEY_A=KEY_A, MITHNAH_RELEASE_SINGLE_KEY="true")
        self.assertEqual(rc, 0, out)
        self.ok(out, exp, "single", "-DMITHNAH_UPDATE_PUBKEY_A=%s" % KEY_A)
        self.assertIn("::warning", out)
        self.assertIn("MITHNAH_RELEASE_SINGLE_KEY", out)

    def test_no_key_fails_without_the_unkeyed_override(self):
        for variables in ({}, {"MITHNAH_RELEASE_SINGLE_KEY": "true"}, {"MITHNAH_RELEASE_WITHOUT_UPDATE_KEY": "1"}):
            rc, out, exp = self.run_step(**variables)
            self.assertNotEqual(rc, 0, (variables, out))
            self.assertNotIn("KEY_FLAGS", exp)

    def test_no_key_with_the_unkeyed_override_warns(self):
        rc, out, exp = self.run_step(MITHNAH_RELEASE_WITHOUT_UPDATE_KEY="true")
        self.assertEqual(rc, 0, out)
        self.ok(out, exp, "none", "")
        self.assertIn("::warning", out)
        self.assertIn("MITHNAH_RELEASE_WITHOUT_UPDATE_KEY", out)

    def test_b_only_always_fails(self):
        for variables in ({}, {"MITHNAH_RELEASE_SINGLE_KEY": "true"}, {"MITHNAH_RELEASE_WITHOUT_UPDATE_KEY": "true"}):
            rc, out, exp = self.run_step(MITHNAH_UPDATE_PUBKEY_B=KEY_B, **variables)
            self.assertNotEqual(rc, 0, (variables, out))
            self.assertNotIn("KEY_FLAGS", exp)

    def test_the_same_key_twice_fails(self):
        rc, out, exp = self.run_step(MITHNAH_UPDATE_PUBKEY_A=KEY_A, MITHNAH_UPDATE_PUBKEY_B=KEY_A)
        self.assertNotEqual(rc, 0, out)
        self.assertNotIn("KEY_FLAGS", exp)

    def test_a_malformed_or_test_key_fails_in_either_slot(self):
        with open(os.path.join(REPO, "tools", "update", "test-keys", "test-key-b.pub")) as f:
            test_b = f.read().strip()
        for bad in (KEY_A.upper(), KEY_A[:-1], KEY_A + "0", "z" * 64, "0" * 64, test_b):
            for variables in ({"MITHNAH_UPDATE_PUBKEY_A": bad, "MITHNAH_UPDATE_PUBKEY_B": KEY_B},
                              {"MITHNAH_UPDATE_PUBKEY_A": KEY_A, "MITHNAH_UPDATE_PUBKEY_B": bad}):
                rc, out, exp = self.run_step(**variables)
                self.assertNotEqual(rc, 0, (variables, out))
                self.assertNotIn("KEY_FLAGS", exp)


@unittest.skipIf((yaml is None or shutil.which("pwsh") is None) and not UNDER_CI, "PyYAML or pwsh is not installed (under CI this fails instead)")
class HeaderStep(unittest.TestCase):
    def run_step(self, mode, flags, a_hdr, b_hdr, **variables):
        s = step("generated key header")
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, os.path.dirname(HDR)))
            with open(os.path.join(d, HDR), "w") as f:
                f.write('#pragma once\n#define MITHNAH_UPDATE_PUBKEY_A_HEX "%s"\n#define MITHNAH_UPDATE_PUBKEY_B_HEX "%s"\n' % (a_hdr, b_hdr))
            env = {"PATH": os.environ.get("PATH", ""), "HOME": d, "KEY_MODE": mode, "KEY_FLAGS": flags}
            env.update(env_for(s, variables))
            r = subprocess.run(["pwsh", "-NoProfile", "-NonInteractive", "-Command", "$ErrorActionPreference = 'Stop'\n" + s["run"]],
                               cwd=d, env=env, capture_output=True, text=True, timeout=120)
        return r.returncode, r.stdout + r.stderr

    def test_two_keys_both_slots_must_match(self):
        two = "-DMITHNAH_UPDATE_PUBKEY_A=%s -DMITHNAH_UPDATE_PUBKEY_B=%s" % (KEY_A, KEY_B)
        vs = {"MITHNAH_UPDATE_PUBKEY_A": KEY_A, "MITHNAH_UPDATE_PUBKEY_B": KEY_B}
        rc, out = self.run_step("two", two, KEY_A, KEY_B, **vs)
        self.assertEqual(rc, 0, out)
        self.assertIn("slot B in %s: '%s'" % (HDR, KEY_B), out)
        self.assertNotEqual(self.run_step("two", two, KEY_A, "", **vs)[0], 0)             # slot B empty in a two-key release
        self.assertNotEqual(self.run_step("two", two, KEY_A, KEY_A, **vs)[0], 0)
        self.assertNotEqual(self.run_step("two", two, KEY_A, "", MITHNAH_UPDATE_PUBKEY_A=KEY_A)[0], 0)   # B lost between the steps

    def test_single_key_slot_b_must_be_empty(self):
        one = "-DMITHNAH_UPDATE_PUBKEY_A=%s" % KEY_A
        self.assertEqual(self.run_step("single", one, KEY_A, "", MITHNAH_UPDATE_PUBKEY_A=KEY_A)[0], 0)
        self.assertNotEqual(self.run_step("single", one, KEY_A, KEY_B, MITHNAH_UPDATE_PUBKEY_A=KEY_A)[0], 0)

    def test_unkeyed_both_slots_must_be_empty(self):
        self.assertEqual(self.run_step("none", "", "", "")[0], 0)
        self.assertNotEqual(self.run_step("none", "", KEY_A, "")[0], 0)

    def test_an_unknown_mode_fails(self):
        self.assertNotEqual(self.run_step("", "", "", "")[0], 0)


@unittest.skipIf(yaml is None and not UNDER_CI, "PyYAML is not installed (under CI this fails instead)")
class Wiring(unittest.TestCase):
    def test_the_overrides_are_repository_variables_of_the_key_step(self):
        env = step("Update public key")["env"]
        values = set(env.values())
        for var in ("MITHNAH_UPDATE_PUBKEY_A", "MITHNAH_UPDATE_PUBKEY_B", "MITHNAH_RELEASE_SINGLE_KEY", "MITHNAH_RELEASE_WITHOUT_UPDATE_KEY"):
            self.assertIn("${{ vars.%s }}" % var, values)

    def test_the_header_check_runs_after_the_build(self):
        names = [s.get("name", "") for s in steps()]
        key = next(i for i, n in enumerate(names) if "Update public key" in n)
        build = next(i for i, n in enumerate(names) if "Configure + build" in n)
        hdr = next(i for i, n in enumerate(names) if "generated key header" in n)
        self.assertLess(key, build)
        self.assertLess(build, hdr)


if __name__ == "__main__":
    unittest.main()
