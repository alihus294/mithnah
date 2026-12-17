"""Ruling 422 (finding P3): release.yml releases a tag only when ci.yml has a successful run for EXACTLY the tagged SHA
(`gh run list --workflow ci.yml --commit $GITHUB_SHA --status success`). A tagged SHA is often a docs-only commit (the card
docs/card/card-ar.html and docs/RELEASE.md are release inputs), so every push to `rebuild` must start ci.yml: no `paths:` /
`paths-ignore:` filter on any ci.yml trigger. v1.0.1 (b31998e) touched docs only and could never get its run under the old filter.
    python3 -m unittest discover -s tools/ci/test -p 'test_ci_triggers.py'"""
import copy
import os
import re
import unittest

import yaml

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
CI = os.path.join(REPO, ".github", "workflows", "ci.yml")
RELEASE = os.path.join(REPO, ".github", "workflows", "release.yml")


def load(path):
    with open(path, encoding="utf-8") as fh:
        return yaml.safe_load(fh)


def triggers(wf):
    return wf.get("on", wf.get(True))     # PyYAML reads the key `on` as the boolean True


def ci_starts_for_push(wf, branch, changed_files):
    """What GitHub does: a push to `branch` starts the workflow unless the push trigger's branch or paths filter excludes it."""
    push = triggers(wf)["push"] or {}
    if branch not in (push.get("branches") or [branch]):
        return False
    paths = push.get("paths")
    if paths is not None:
        import fnmatch
        pats = [p.replace("**", "*") for p in paths]
        return any(fnmatch.fnmatch(f, p) for f in changed_files for p in pats)
    ignore = push.get("paths-ignore")
    if ignore is not None:
        import fnmatch
        pats = [p.replace("**", "*") for p in ignore]
        return not all(any(fnmatch.fnmatch(f, p) for p in pats) for f in changed_files)
    return True


# the commit that v1.0.1 points at touched exactly these files
DOCS_ONLY = ["docs/CARD-AR.md", "docs/RELEASE.md", "docs/card/card-ar.html"]


class CiTriggersCoverEveryTaggableSha(unittest.TestCase):
    def test_ci_has_no_paths_filter_on_any_trigger(self):
        for name, cfg in (triggers(load(CI)) or {}).items():
            for key in ("paths", "paths-ignore"):
                self.assertNotIn(key, cfg or {}, "ci.yml trigger %r has a %r filter: a docs-only SHA could never be released (ruling 422)" % (name, key))

    def test_push_trigger_is_the_rebuild_branch(self):
        push = triggers(load(CI))["push"]
        self.assertEqual(push.get("branches"), ["rebuild"])

    def test_a_docs_only_head_gets_a_ci_run(self):
        wf = load(CI)
        self.assertTrue(ci_starts_for_push(wf, "rebuild", DOCS_ONLY))
        self.assertTrue(ci_starts_for_push(wf, "rebuild", ["docs/RELEASE.md"]))
        self.assertTrue(ci_starts_for_push(wf, "rebuild", [".github/workflows/release.yml"]))

    def test_negative_control_the_old_filter_would_have_been_caught(self):
        # the old filter (no docs/**, no release.yml): the model above must say "no run" for a docs-only head
        old = copy.deepcopy(load(CI))
        triggers(old)["push"]["paths"] = ["core/**", "app/**", "tests/**", "tools/ci/**", ".github/workflows/ci.yml"]
        self.assertFalse(ci_starts_for_push(old, "rebuild", DOCS_ONLY))
        self.assertTrue(ci_starts_for_push(old, "rebuild", ["core/prayer/methods.cpp"]))

    def test_release_still_demands_a_green_ci_run_for_the_tagged_sha(self):
        # the design this test protects: if release.yml stops asking for ci.yml-for-this-SHA, revisit the trigger instead of silently relaxing it
        with open(RELEASE, encoding="utf-8") as fh:
            text = fh.read()
        self.assertRegex(text, r"--workflow ci\.yml\s+--commit \"\$GITHUB_SHA\"\s+--status success")
        self.assertEqual(triggers(load(RELEASE))["push"]["tags"], ["v*"])

    def test_release_does_not_wait_for_a_ci_run_it_triggers_itself(self):
        # ci.yml must not rely on tag pushes: the release run starts at the same time as such a run and would find it unfinished
        self.assertNotIn("tags", triggers(load(CI))["push"])


if __name__ == "__main__":
    unittest.main()
