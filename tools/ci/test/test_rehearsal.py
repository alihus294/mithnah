"""Self-test of tools/ci/rehearsal.py and of .github/workflows/rehearsal.yml (rulings 259-264):  python3 -m unittest discover -s tools/ci/test"""
import contextlib
import datetime
import hashlib
import http.server
import io
import json
import os
import re
import sys
import tempfile
import threading
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
CI = os.path.dirname(HERE)
REPO = os.path.abspath(os.path.join(CI, "..", ".."))
sys.path.insert(0, CI)
import rehearsal as rh  # noqa: E402

try:
    import yaml
except ImportError:
    yaml = None


def rel(tag, assets=(), draft=False, pre=False):
    return {"tag_name": tag, "draft": draft, "prerelease": pre,
            "assets": [{"name": n, "browser_download_url": "https://github.com/o/r/releases/download/%s/%s" % (tag, n), "size": 1234, "digest": ""} for n in assets]}


def stamped(r, published, assets_at=None):
    r["published_at"] = published
    for a in r["assets"]:
        a["created_at"] = assets_at or published
    return r


def utc(text):
    return datetime.datetime.fromisoformat(text).replace(tzinfo=datetime.timezone.utc)


def full(tag):
    v = tag[1:]
    return rel(tag, ("Mithnah-%s-setup.exe" % v, "Mithnah-%s-full.mup" % v, "latest.json", "latest.json.sig", "SHA256SUMS"))


class Plan(unittest.TestCase):
    def test_the_first_rebuild_release_has_no_previous_and_ends_neutral(self):
        rels = [full("v1.0.0"), rel("v0.6.0", ("Mithnah-0.6.0-x64.exe",))]
        p = rh.plan(rels, "v1.0.0")
        self.assertEqual(p["action"], "neutral")
        self.assertIn("no usable previous", p["reason"])

    def test_an_electron_latest_ends_neutral(self):
        self.assertEqual(rh.plan([rel("v0.6.0", ("a.exe",))], "v0.6.0")["action"], "neutral")

    def test_one_oh_one_over_one_oh_oh(self):
        p = rh.plan([full("v1.0.1"), full("v1.0.0"), rel("v0.6.0", ("a.exe",))], "v1.0.1")
        self.assertEqual((p["action"], p["version"], p["prev_tag"], p["prev_version"], p["installer_name"]), ("rehearse", "1.0.1", "v1.0.0", "1.0.0", "Mithnah-1.0.0-setup.exe"))
        self.assertTrue(p["installer_url"].endswith("/v1.0.0/Mithnah-1.0.0-setup.exe"))
        self.assertTrue(p["sums_url"].endswith("/SHA256SUMS"))

    def test_the_previous_is_the_highest_older_published_one_and_drafts_are_ignored(self):
        rels = [full("v1.0.3"), full("v1.0.1"), rel("v1.0.2", ("Mithnah-1.0.2-setup.exe",), draft=True), full("v1.0.0"), rel("v1.1.0", ("Mithnah-1.1.0-setup.exe",), pre=True)]
        p = rh.plan(rels, "v1.0.3")
        self.assertEqual(p["prev_tag"], "v1.0.1")

    def test_a_published_release_without_its_feed_fails(self):
        r = rel("v1.0.1", ("Mithnah-1.0.1-setup.exe", "Mithnah-1.0.1-full.mup"))
        p = rh.plan([r, full("v1.0.0")], "v1.0.1")
        self.assertEqual(p["action"], "fail")
        self.assertIn("latest.json", p["reason"])

    def test_a_rehearsed_release_is_not_repeated_and_a_failed_one_is_never_retried_by_itself(self):
        rels = [full("v1.0.1"), full("v1.0.0")]
        self.assertEqual(rh.plan(rels, "v1.0.1", done_ok=1)["action"], "neutral")
        p = rh.plan(rels, "v1.0.1", done_failed=1)
        self.assertEqual(p["action"], "neutral")
        self.assertIn("never retried", p["reason"])
        self.assertEqual(rh.plan(rels, "v1.0.1", done_failed=1, force=True)["action"], "rehearse")

    def test_the_start_time_must_reach_the_window_and_fit_the_limit(self):
        rels = [full("v1.0.1"), full("v1.0.0")]
        for m, want in ((30, "rehearse"), (23 * 60, "rehearse"), (22 * 60 + 30, "rehearse"), (2 * 60 + 15, "rehearse"), (2 * 60 + 16, "neutral"), (2 * 60 + 59, "neutral"),
                        (3 * 60, "neutral"), (10 * 60, "neutral"), (22 * 60 + 29, "neutral")):
            self.assertEqual(rh.plan(rels, "v1.0.1", local_minutes=m)["action"], want, m)

    def test_a_start_too_late_ends_neutral_as_too_late_tonight(self):
        rels = [full("v1.0.1"), full("v1.0.0")]
        for m in (2 * 60 + 16, 3 * 60, 6 * 60):
            p = rh.plan(rels, "v1.0.1", local_minutes=m)
            self.assertEqual(p["action"], "neutral")
            self.assertIn("too late tonight", p["reason"])
            self.assertFalse(p["attention"])
        # ruling 284: the wording by the event, never "too early" (the hour no longer changes anything but the words)
        self.assertIn("too late tonight", rh.plan(rels, "v1.0.1", local_minutes=15 * 60, event="schedule")["reason"])
        self.assertIn("not tonight's window", rh.plan(rels, "v1.0.1", local_minutes=15 * 60, event="workflow_dispatch")["reason"])
        self.assertIn("not tonight's window", rh.plan(rels, "v1.0.1", local_minutes=2 * 60 + 40, event="workflow_dispatch")["reason"])
        self.assertNotIn("too early", rh.plan(rels, "v1.0.1", local_minutes=15 * 60)["reason"])

    def test_the_latest_start_arms_inside_the_window_and_finishes_inside_the_wall_steps_timeout(self):
        self.assertEqual(rh.START_UNTIL_MIN, 2 * 60 + 15)
        for m in range(0, 24 * 60):
            if m >= rh.START_FROM_MIN or m <= rh.START_UNTIL_MIN:
                self.assertIsNone(rh.start_problem(m), m)
        # the worst case of the latest start, by hand: prepare 30 + staging 20 minutes after 02:15 = 03:05, before the window closes at 03:30; apply 15 more
        self.assertLess(rh.START_UNTIL_MIN + rh.PREP_BUDGET_MIN + rh.STAGE_WAIT_S // 60, rh.WINDOW_END_MIN)
        # a wall step whose timeout is shorter than the wait for the window makes the early starts "too late to finish" (the check is not a fixed list)
        with mock.patch.object(rh, "WALL_STEP_TIMEOUT_MIN", 60):
            self.assertIn("timeout", rh.start_problem(22 * 60 + 30))
            self.assertIn("timeout", rh.start_problem(0))
        with mock.patch.object(rh, "STAGE_WAIT_S", 60 * 60):
            self.assertIn("could not arm", rh.start_problem(2 * 60 + 15))

    def test_no_marker_is_rehearsed_up_to_85_days_and_needs_attention_after(self):
        # ruling 272 (amends 268): a release ready a few days ago without a marker (a pre-wall failure, a late night) is rehearsed, not "needs attention"
        now = utc("2026-12-15 21:40:00")
        for ready, want in (("2026-12-10T10:00:00Z", "rehearse"), ("2026-12-14T21:00:00Z", "rehearse"), ("2026-09-21T21:40:00Z", "rehearse"),     # exactly 85 d
                            ("2026-09-21T21:39:59Z", "neutral"), ("2026-06-01T00:00:00Z", "neutral")):
            p = rh.plan([stamped(full("v1.0.1"), ready), full("v1.0.0")], "v1.0.1", now_utc=now)
            self.assertEqual(p["action"], want, ready)
            self.assertEqual(p["attention"], want == "neutral", ready)
        old = [stamped(full("v1.0.1"), "2026-06-01T00:00:00Z"), full("v1.0.0")]
        self.assertIn("needs attention", rh.plan(old, "v1.0.1", now_utc=now)["reason"])
        self.assertEqual(rh.plan(old, "v1.0.1", force=True, now_utc=now)["action"], "rehearse")          # by hand: yes
        self.assertFalse(hasattr(rh, "previous_night_slot"))
        self.assertFalse(hasattr(rh, "SCHEDULE_UTC"))
        # a marker (ok or failed) means rehearsed: neutral, not "attention"
        for kw in ({"done_ok": 1}, {"done_failed": 1}):
            q = rh.plan(old, "v1.0.1", now_utc=now, **kw)
            self.assertEqual((q["action"], q["attention"]), ("neutral", False))

    def test_a_release_whose_feed_was_attached_late_counts_from_the_upload(self):
        late = stamped(full("v1.0.1"), "2026-12-01T10:00:00Z")
        for a in late["assets"]:
            if a["name"] in ("latest.json", "latest.json.sig"):
                a["created_at"] = "2026-12-15T08:00:00Z"                              # the owner attached the feed this morning
        self.assertEqual(rh.plan([late, full("v1.0.0")], "v1.0.1", now_utc=utc("2026-12-15 21:40:00"))["action"], "rehearse")

    def test_a_missing_feed_is_a_fail_plan_whatever_the_age(self):
        r = stamped(rel("v1.0.1", ("Mithnah-1.0.1-setup.exe", "Mithnah-1.0.1-full.mup")), "2026-11-01T10:00:00Z")
        self.assertEqual(rh.plan([r, full("v1.0.0")], "v1.0.1", now_utc=utc("2026-12-15 21:40:00"))["action"], "fail")

    def test_no_latest_at_all(self):
        self.assertEqual(rh.plan([], "")["action"], "neutral")


NOW = utc("2026-12-15 21:40:00")        # tonight's plan: 00:40 local
IN_TIME, LATE, EARLY = 40, 2 * 60 + 40, 15 * 60
OUTSIDE = (2 * 60 + 16, LATE, 6 * 60, 11 * 60 + 59, 12 * 60, 12 * 60 + 1, EARLY, 22 * 60 + 29)       # each side of noon: no cliff (ruling 284)


def rels_ready(age, now=NOW):
    return [stamped(full("v1.0.1"), (now - age).strftime("%Y-%m-%dT%H:%M:%SZ")), full("v1.0.0")]


H, D = datetime.timedelta(hours=1), datetime.timedelta(days=1)


class NightTable(unittest.TestCase):
    """One test per row of the night x state table in rehearsal.plan's docstring (the plan's part; rows 5-7 by the wall's outcome are in Nights)."""

    def go(self, age, minutes, ok=0, failed=0, force=False, event="schedule"):
        return rh.plan(rels_ready(age), "v1.0.1", ok, failed, force, minutes, now_utc=NOW, event=event)

    def test_row_1_marker_ok_is_neutral_whatever_the_age_and_time(self):
        for age in (1 * H, 10 * D, 100 * D):
            for m in (IN_TIME, LATE):
                p = self.go(age, m, ok=1)
                self.assertEqual((p["action"], p["attention"]), ("neutral", False), (age, m))
                self.assertIn("already rehearsed (ok)", p["reason"])

    def test_row_2_marker_failed_is_neutral_and_never_retried_by_itself(self):
        for age in (1 * H, 10 * D, 100 * D):
            for m in (IN_TIME, LATE):
                p = self.go(age, m, failed=1)
                self.assertEqual((p["action"], p["attention"]), ("neutral", False), (age, m))
                self.assertIn("never retried", p["reason"])

    def test_row_3_marker_and_force_in_time_rehearses(self):
        for kw in ({"ok": 1}, {"failed": 1}):
            for age in (1 * H, 100 * D):
                self.assertEqual(self.go(age, IN_TIME, force=True, **kw)["action"], "rehearse")

    def test_row_4_marker_and_force_that_cannot_start_is_neutral_and_says_nothing_ran(self):
        for kw in ({"ok": 1}, {"failed": 1}):
            for age in (1 * H, 10 * D, 100 * D):
                for m in OUTSIDE:
                    p = self.go(age, m, force=True, event="workflow_dispatch", **kw)
                    self.assertEqual(p["action"], "neutral", (kw, age, m))
                    self.assertIn("force was asked, nothing ran tonight", p["reason"])          # ruling 282
                    self.assertIn("not tonight's window", p["reason"])

    def test_rows_5_to_7_no_marker_up_to_85_days_in_time_rehearses(self):
        for age in (1 * H, 72 * H, 73 * H, 10 * D, 85 * D):
            for force in (False, True):
                self.assertEqual(self.go(age, IN_TIME, force=force)["action"], "rehearse", (age, force))

    def test_row_8_up_to_72_hours_a_run_that_cannot_start_is_neutral_at_any_hour(self):
        for age in (1 * H, 30 * H, 72 * H):                       # exactly 72 h is still "<= 72 h"
            for force in (False, True):
                for m in OUTSIDE:
                    for event, words in (("schedule", "too late tonight"), ("workflow_dispatch", "not tonight's window")):
                        p = self.go(age, m, force=force, event=event)
                        self.assertEqual((p["action"], p["attention"]), ("neutral", False), (age, force, m, event))
                        self.assertIn(words, p["reason"])

    def test_row_9_after_72_hours_a_run_that_cannot_start_is_red_at_any_hour(self):
        # ruling 284: no noon cliff. 11:59 and 12:01, the morning and the afternoon, schedule and dispatch: all red
        for age in (72 * H + datetime.timedelta(seconds=1), 4 * D, 85 * D):
            for force in (False, True):
                for m in OUTSIDE:
                    for event, words in (("schedule", "too late tonight"), ("workflow_dispatch", "not tonight's window")):
                        p = self.go(age, m, force=force, event=event)
                        self.assertEqual(p["action"], "fail", (age, force, m, event))
                        self.assertRegex(p["reason"], r"not rehearsed for \d+ nights")
                        self.assertIn(words, p["reason"])
        self.assertIn("not rehearsed for 4 nights", self.go(4 * D + 2 * H, LATE)["reason"])
        self.assertIn("not rehearsed for 3 nights", self.go(72 * H + datetime.timedelta(seconds=1), LATE)["reason"])

    def test_row_10_over_85_days_without_force_needs_attention_and_stays_green(self):
        for age in (85 * D + datetime.timedelta(seconds=1), 120 * D):
            for m in (IN_TIME, LATE, EARLY):
                p = self.go(age, m)
                self.assertEqual((p["action"], p["attention"]), ("neutral", True), (age, m))
                self.assertIn("needs attention", p["reason"])

    def test_row_11_over_85_days_with_force_in_time_rehearses(self):
        self.assertEqual(self.go(120 * D, IN_TIME, force=True)["action"], "rehearse")

    def test_row_12_over_85_days_with_force_that_cannot_start_is_red(self):
        for m in OUTSIDE:
            p = self.go(120 * D, m, force=True, event="workflow_dispatch")
            self.assertEqual(p["action"], "fail", m)
            self.assertIn("not rehearsed for 120 nights", p["reason"])

    def test_row_13_a_release_without_its_feed_fails(self):
        r = stamped(rel("v1.0.1", ("Mithnah-1.0.1-setup.exe", "Mithnah-1.0.1-full.mup", "latest.json")), "2026-12-15T10:00:00Z")
        for m in (IN_TIME, LATE):
            self.assertEqual(rh.plan([r, full("v1.0.0")], "v1.0.1", 0, 0, False, m, now_utc=NOW)["action"], "fail")

    def test_row_14_nothing_to_update_from_is_neutral(self):
        self.assertEqual(rh.plan([stamped(full("v1.0.0"), "2026-12-15T10:00:00Z")], "v1.0.0", 0, 0, False, IN_TIME, now_utc=NOW)["action"], "neutral")

    def test_the_hour_never_changes_the_colour_only_the_words(self):
        for m in OUTSIDE:
            self.assertEqual(self.go(10 * D, m)["action"], "fail", m)
            self.assertEqual(self.go(10 * H, m)["action"], "neutral", m)
            self.assertEqual(self.go(10 * D, m, ok=1)["action"], "neutral", m)
            self.assertEqual(self.go(10 * D, m, failed=1, force=True)["action"], "neutral", m)
        for m in (IN_TIME, 22 * 60 + 30, 2 * 60 + 15):
            self.assertEqual(self.go(10 * D, m)["action"], "rehearse", m)

    def test_an_unknown_age_keeps_rows_5_to_8(self):
        rels = [full("v1.0.1"), full("v1.0.0")]                           # no published_at, no created_at
        self.assertEqual(rh.plan(rels, "v1.0.1", 0, 0, False, IN_TIME, now_utc=NOW)["action"], "rehearse")
        self.assertEqual(rh.plan(rels, "v1.0.1", 0, 0, False, LATE, now_utc=NOW)["action"], "neutral")
        self.assertEqual(rh.plan(rels_ready(10 * D), "v1.0.1", 0, 0, False, LATE)["action"], "neutral")            # no now_utc


# ---------------------------------------------------------------------------------------------------------------- the marker lookup (ruling 276)

REPO_ID = 1218633185
REPO_JSON = {"id": REPO_ID, "default_branch": "main", "full_name": "o/r"}
WF_JSON = {"id": 77, "path": ".github/workflows/rehearsal.yml"}


def artifact(aid, name, run_id, head_repo=REPO_ID, branch="main", expired=False, expires="2027-03-01T00:00:00Z"):
    return {"id": aid, "name": name, "expired": expired, "expires_at": expires,
            "workflow_run": {"id": run_id, "repository_id": REPO_ID, "head_repository_id": head_repo, "head_branch": branch, "head_sha": "ab" * 20}}


def run_obj(rid, event="schedule", branch="main", path=".github/workflows/rehearsal.yml", wf=77, head_repo=REPO_ID):
    return {"id": rid, "event": event, "head_branch": branch, "path": path, "workflow_id": wf, "repository": {"id": REPO_ID}, "head_repository": {"id": head_repo}}


def pages(*lists):
    """What `gh api --paginate` prints: one JSON document per page, back to back."""
    return "".join(json.dumps({"total_count": sum(len(l) for l in lists), "artifacts": l}) for l in lists)


class MarkerFilter(unittest.TestCase):
    def count(self, arts_ok, runs, arts_failed=(), tag="v1.0.1", now=NOW):
        texts = [arts_ok if isinstance(arts_ok, str) else pages(list(arts_ok)), pages(list(arts_failed))]
        self.log = []
        return rh.count_markers(texts, {r["id"]: r for r in runs}, REPO_JSON, WF_JSON, tag, now, log=self.log.append)

    def test_a_trusted_marker_counts(self):
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10)], [run_obj(10)]), (1, 0))
        self.assertEqual(self.count([], [run_obj(11, event="workflow_dispatch")], [artifact(2, "rehearsal-v1.0.1-failed", 11)]), (0, 1))

    def test_a_fork_head_repository_is_ignored(self):
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10, head_repo=999)], [run_obj(10, head_repo=999)]), (0, 0))
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10)], [run_obj(10, head_repo=999)]), (0, 0))       # the run says fork

    def test_a_pull_request_event_is_ignored(self):
        for ev in ("pull_request", "pull_request_target", "push", "workflow_run"):
            self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10)], [run_obj(10, event=ev)]), (0, 0), ev)

    def test_another_branch_is_ignored(self):
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10, branch="feature")], [run_obj(10, branch="feature")]), (0, 0))
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10)], [run_obj(10, branch="feature")]), (0, 0))
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10, branch="MAIN")], [run_obj(10, branch="Main")]), (1, 0))   # names: case-insensitive

    def test_another_workflow_is_ignored(self):
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10)], [run_obj(10, path=".github/workflows/ci.yml", wf=5)]), (0, 0))
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10)], [run_obj(10, path=".github/workflows/ci.yml")]), (0, 0))
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10)], [run_obj(10, wf=5)]), (0, 0))                             # same path, other id
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10)], [run_obj(10, path=".github/workflows/rehearsal.yml@main")]), (1, 0))
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10)], [run_obj(10, path=".github/workflows/x/rehearsal.yml")]), (0, 0))

    def test_an_expired_artifact_is_ignored(self):
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10, expired=True)], [run_obj(10)]), (0, 0))
        self.assertEqual(self.count([artifact(1, "rehearsal-v1.0.1-ok", 10, expires="2026-12-15T21:00:00Z")], [run_obj(10)]), (0, 0))

    def test_a_match_only_on_the_second_page_counts(self):
        noise = [artifact(100 + i, "rehearsal-v1.0.1-ok", 500, head_repo=999) for i in range(100)]
        text = pages(noise, [artifact(1, "rehearsal-v1.0.1-ok", 10)])
        self.assertEqual(rh.candidate_run_ids([text, pages([])], "v1.0.1", REPO_JSON, NOW), [10])
        self.assertEqual(self.count(text, [run_obj(10)]), (1, 0))
        slurped = json.dumps([json.loads(p) for p in re.findall(r"\{\"total_count.*?(?=\{\"total_count|$)", text)])                    # gh --paginate --slurp
        self.assertEqual(len(json.loads(slurped)), 2)
        self.assertEqual(self.count(slurped, [run_obj(10)]), (1, 0))

    def test_names_are_compared_case_insensitively_and_other_names_are_ignored(self):
        self.assertEqual(self.count([artifact(1, "Rehearsal-V1.0.1-OK", 10)], [run_obj(10)]), (1, 0))
        for name in ("prewall-v1.0.1-4242", "rehearsal-v1.0.10-ok", "rehearsal-v1.0.1-ok-x", "rehearsal-v1.0.0-ok"):
            self.assertEqual(self.count([artifact(1, name, 10)], [run_obj(10)]), (0, 0), name)

    def test_only_candidates_need_a_run_and_a_missing_run_fails(self):
        arts = [artifact(1, "rehearsal-v1.0.1-ok", 10), artifact(2, "rehearsal-v1.0.1-ok", 11, head_repo=999), artifact(3, "rehearsal-v1.0.1-ok", 12, expired=True)]
        self.assertEqual(rh.candidate_run_ids([pages(arts), pages([])], "v1.0.1", REPO_JSON, NOW), [10])
        with self.assertRaises(ValueError):
            self.count(arts, [])

    def test_every_rejected_candidate_is_logged_by_its_failed_fields_with_a_warning(self):
        arts = [artifact(1, "rehearsal-v1.0.1-ok", 10), artifact(2, "rehearsal-v1.0.1-ok", 11), artifact(3, "rehearsal-v1.0.1-ok", 12, head_repo=999, branch="dev"),
                artifact(4, "rehearsal-v1.0.1-ok", 13, expired=True), artifact(5, "prewall-v1.0.1-1-1", 14)]
        runs = [run_obj(10), run_obj(11, event="pull_request", branch="feature", path=".github/workflows/ci.yml", wf=5, head_repo=999)]
        self.assertEqual(self.count(arts, runs), (1, 0))
        rejected = [l for l in self.log if "rejected" in l and not l.startswith("::")]
        self.assertEqual(len(rejected), 3, self.log)                                          # 2, 3, 4; the prewall name is no candidate at all
        r11 = next(l for l in rejected if "run 11" in l)
        for field in ("event", "branch", "path", "workflow_id", "head repository id"):
            self.assertIn(field, r11)
        r12 = next(l for l in rejected if "artifact 3" in l)
        self.assertIn("head repository id", r12)
        self.assertIn("branch", r12)
        self.assertIn("expired", next(l for l in rejected if "artifact 4" in l))
        for l in rejected:                                                                    # field names only: no value of a fork's run is echoed
            self.assertNotIn("pull_request", l)
            self.assertNotIn("feature", l)
            self.assertNotIn("ci.yml", l)
        warns = [l for l in self.log if l.startswith("::warning")]
        self.assertEqual(len(warns), 1)
        self.assertIn("3", warns[0])
        self.count([artifact(1, "rehearsal-v1.0.1-ok", 10)], [run_obj(10)])
        self.assertFalse([l for l in self.log if "rejected" in l or l.startswith("::warning")])
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):                                                 # by default to stdout (the job log)
            rh.count_markers([pages([artifact(2, "rehearsal-v1.0.1-ok", 11)]), pages([])], {11: run_obj(11, event="push")}, REPO_JSON, WF_JSON, "v1.0.1", NOW)
        self.assertIn("::warning", buf.getvalue())
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):                                                 # marker-runs' stdout carries only the ids
            rh.candidate_run_ids([pages([artifact(3, "rehearsal-v1.0.1-ok", 12, head_repo=999)]), pages([])], "v1.0.1", REPO_JSON, NOW)
        self.assertEqual(buf.getvalue(), "")

    def test_an_expired_flag_that_is_not_a_bool_fails(self):
        for bad in (None, "false", 0, 1, "true"):
            a = artifact(1, "rehearsal-v1.0.1-ok", 10)
            a["expired"] = bad
            with self.assertRaises(ValueError, msg=repr(bad)):
                self.count([a], [run_obj(10)])
        a = artifact(1, "rehearsal-v1.0.1-ok", 10)
        del a["expired"]
        with self.assertRaises(ValueError):
            self.count([a], [run_obj(10)])

    def test_a_total_count_that_differs_from_the_artifacts_read_fails(self):
        one = artifact(1, "rehearsal-v1.0.1-ok", 10)
        for text in (json.dumps({"total_count": 2, "artifacts": [one]}),                                        # a page lost
                     json.dumps({"total_count": 0, "artifacts": [one]}),
                     json.dumps({"total_count": 2, "artifacts": [one]}) + json.dumps({"total_count": 3, "artifacts": [one]})):
            with self.assertRaises(ValueError, msg=text):
                self.count(text, [run_obj(10)])
        self.assertEqual(self.count(json.dumps({"artifacts": [one]}), [run_obj(10)]), (1, 0))                    # no total_count: nothing to compare
        two = json.dumps({"total_count": 2, "artifacts": [one]}) + json.dumps({"total_count": 2, "artifacts": [artifact(2, "x", 11)]})
        self.assertEqual(self.count(two, [run_obj(10)]), (1, 0))

    def test_unreadable_api_output_fails_and_is_never_no_marker(self):
        for bad in ("", "   ", "not json", '{"total_count": 0}', '{"artifacts": {}}', '[1, 2]', '{"artifacts": []} trailing', '{"total_count": "0", "artifacts": []}'):
            with self.assertRaises(ValueError, msg=bad):
                rh.count_markers([bad, pages([])], {}, REPO_JSON, WF_JSON, "v1.0.1", NOW)
        with self.assertRaises(ValueError):
            rh.count_markers([pages([])], {}, REPO_JSON, WF_JSON, "v1.0.1", NOW)                               # both names must be looked up
        for repo in ({}, {"id": "x", "default_branch": "main"}, {"id": REPO_ID, "default_branch": ""}):
            with self.assertRaises(ValueError):
                rh.count_markers([pages([]), pages([])], {}, repo, WF_JSON, "v1.0.1", NOW)
        with self.assertRaises(ValueError):
            rh.count_markers([pages([]), pages([])], {}, REPO_JSON, {"id": 77, "path": ".github/workflows/ci.yml"}, "v1.0.1", NOW)

    def test_the_cli_writes_the_candidates_and_the_plan_decides_from_the_files(self):
        with tempfile.TemporaryDirectory() as d:
            def w(name, obj):
                p = os.path.join(d, name)
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, "w", encoding="utf-8") as f:
                    f.write(obj if isinstance(obj, str) else json.dumps(obj))
                return p
            rels = w("releases.json", [full("v1.0.1"), full("v1.0.0")])
            ok = w("a-ok.json", pages([artifact(1, "rehearsal-v1.0.1-ok", 10)]))
            failed = w("a-failed.json", pages([]))
            repo, wf = w("repo.json", REPO_JSON), w("workflow.json", WF_JSON)
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                self.assertEqual(rh.main(["marker-runs", "--repo-json", repo, "--latest", "v1.0.1", "--artifacts", ok, "--artifacts", failed]), 0)
            self.assertEqual(buf.getvalue().split(), ["10"])
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                self.assertEqual(rh.main(["marker-runs", "--repo-json", repo, "--latest", "v1.0.1", "--artifacts", failed, "--artifacts", failed]), 0)
            self.assertEqual(buf.getvalue(), "")                                           # no candidate: no line at all
            args = ["plan", "--releases", rels, "--latest", "v1.0.1", "--repo-json", repo, "--workflow-json", wf, "--runs-dir", os.path.join(d, "runs"),
                    "--artifacts", ok, "--artifacts", failed, "--out", d]
            with mock.patch.dict(os.environ, {"GITHUB_OUTPUT": "", "GITHUB_STEP_SUMMARY": ""}), contextlib.redirect_stdout(io.StringIO()):
                with self.assertRaises(SystemExit):                                                # the candidate's run was not saved
                    rh.main(args)
                w("runs/10.json", run_obj(10))
                self.assertEqual(rh.main(args), 0)
            with open(os.path.join(d, "plan.json"), encoding="utf-8") as f:
                p = json.load(f)
            self.assertEqual(p["action"], "neutral")
            self.assertIn("already rehearsed (ok)", p["reason"])
            with mock.patch.dict(os.environ, {"GITHUB_OUTPUT": "", "GITHUB_STEP_SUMMARY": ""}), contextlib.redirect_stdout(io.StringIO()), \
                    self.assertRaises(SystemExit):
                rh.main(args[:args.index("--artifacts")] + ["--out", d])                           # a vX.Y.Z latest without the lookup is refused


class Package(unittest.TestCase):
    FEED = {"version": "1.0.1", "packages": [{"kind": "full", "url": "u1", "size": 10, "sha512": "a" * 128},
                                              {"kind": "delta", "url": "u2", "size": 4, "sha512": "b" * 128, "baseVersion": "1.0.0"}]}

    def test_the_delta_for_the_installed_version_wins_else_the_full(self):
        self.assertEqual(rh.pick_package(self.FEED, "1.0.0")[1], "1.0.1-delta.mup")
        self.assertEqual(rh.pick_package(self.FEED, "0.9.0")[1], "1.0.1-full.mup")

    def test_not_newer_is_refused(self):
        with self.assertRaises(ValueError):
            rh.pick_package(self.FEED, "1.0.1")


class Served(http.server.BaseHTTPRequestHandler):
    DATA = bytes(range(256)) * 40

    def log_message(self, *a):
        pass

    def do_GET(self):
        if self.path == "/download/pkg.mup":
            self.send_response(302)
            self.send_header("Location", "/blob/pkg.mup?token=SECRET123")
            self.end_headers()
            return
        if self.path.startswith("/blob/pkg.mup"):
            rng = self.headers.get("Range")
            self.server.last_range = rng
            if rng and not getattr(self.server, "ignore_range", False):
                m = re.match(r"bytes=(\d+)-(\d+)?$", rng)
                a = int(m.group(1))
                b = int(m.group(2)) if m.group(2) else len(self.DATA) - 1
                body = self.DATA[a:b + 1]
                self.send_response(206)
                self.send_header("Content-Range", "bytes %d-%d/%d" % (a, b, len(self.DATA)))
            else:
                body = self.DATA
                self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Accept-Ranges", "bytes")
            self.end_headers()
            self.wfile.write(body)
            return
        self.send_response(404)
        self.end_headers()


class Http(unittest.TestCase):
    def setUp(self):
        self.srv = http.server.HTTPServer(("127.0.0.1", 0), Served)
        self.srv.ignore_range = False
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()
        self.addCleanup(self.srv.server_close)
        self.addCleanup(self.srv.shutdown)
        self.base = "http://127.0.0.1:%d" % self.srv.server_address[1]

    def test_the_range_request_follows_the_redirect_records_the_chain_and_hides_the_token(self):
        hops = []
        with tempfile.TemporaryDirectory() as d:
            part = os.path.join(d, "update", "downloads", "1.0.1-full.mup.part")
            n = rh.write_prefix(self.base + "/download/pkg.mup", len(Served.DATA), part, hops)
            with open(part, "rb") as f:
                self.assertEqual(f.read(), Served.DATA[:n])
        self.assertEqual(n, len(Served.DATA) // 2)
        self.assertEqual([h["status"] for h in hops], [302, 206])
        text = rh.format_hops(hops)
        self.assertIn("content-range: bytes 0-%d/%d" % (n - 1, len(Served.DATA)), text)
        self.assertNotIn("SECRET123", text)
        self.assertIn("<15 chars>", text)

    def test_the_resume_probe_sends_the_walls_open_ended_range_and_records_the_answer(self):
        hops = []
        size = len(Served.DATA)
        n = size // 2
        self.assertEqual(rh.probe_range(self.base + "/download/pkg.mup", n, size, hops), ("bytes=%d-" % n, 16))
        self.assertEqual(self.srv.last_range, "bytes=%d-" % n)                                    # core/update/wininet_http_client.cpp:48 form, open-ended
        self.assertEqual([h["status"] for h in hops], [302, 206])
        text = rh.format_hops(hops)
        self.assertIn("content-range: bytes %d-%d/%d" % (n, size - 1, size), text)
        self.assertIn("sent Range: bytes=%d-" % n, text)                                          # the header quoted as sent, on every hop
        self.assertEqual(text.count("sent Range: bytes=%d-" % n), 2)
        self.assertEqual(rh.probe_range(self.base + "/download/pkg.mup", size - 4, size, []), ("bytes=%d-" % (size - 4), 4))          # 4 bytes left
        with self.assertRaises(ValueError):
            rh.probe_range(self.base + "/download/pkg.mup", size, size, [])
        with self.assertRaises(ValueError):                                                     # the Content-Range must run to the end of the file
            rh.probe_range(self.base + "/download/pkg.mup", n, size + 10, [])
        self.srv.ignore_range = True
        with self.assertRaises(ValueError):
            rh.probe_range(self.base + "/download/pkg.mup", n, size, [])

    def test_a_server_that_ignores_range_is_refused(self):
        self.srv.ignore_range = True
        with tempfile.TemporaryDirectory() as d, self.assertRaises(ValueError):
            rh.write_prefix(self.base + "/download/pkg.mup", len(Served.DATA), os.path.join(d, "x.part"), [])

    def test_a_size_that_disagrees_with_the_feed_is_refused(self):
        with tempfile.TemporaryDirectory() as d, self.assertRaises(ValueError):
            rh.write_prefix(self.base + "/download/pkg.mup", len(Served.DATA) + 10, os.path.join(d, "x.part"), [])

    def test_a_download_writes_the_file_and_the_hash_matches(self):
        with tempfile.TemporaryDirectory() as d:
            dest = os.path.join(d, "f")
            status, _h, _b = rh.get(self.base + "/download/pkg.mup", dest=dest, hops=[])
            self.assertEqual(status, 200)
            self.assertEqual(rh.sha(dest), hashlib.sha256(Served.DATA).hexdigest())


class Streaming(http.server.BaseHTTPRequestHandler):
    """A server that would stream a 256 MiB package for an open-ended range; counts what it managed to send before the client closed."""
    SIZE = 256 << 20

    def log_message(self, *a):
        pass

    def do_GET(self):
        self.server.last_range = rng = self.headers.get("Range")
        sent = 0
        try:
            a = int(re.match(r"bytes=(\d+)-$", rng).group(1))
            self.send_response(206)
            self.send_header("Content-Range", "bytes %d-%d/%d" % (a, self.SIZE - 1, self.SIZE))
            self.send_header("Content-Length", str(self.SIZE - a))
            self.end_headers()
            chunk = b"\xab" * (64 << 10)
            while sent < self.SIZE - a:
                self.wfile.write(chunk[:self.SIZE - a - sent])
                sent += min(len(chunk), self.SIZE - a - sent)
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            pass
        finally:
            self.server.sent = sent
            self.server.done.set()


class BoundedRead(unittest.TestCase):
    def setUp(self):
        self.srv = http.server.HTTPServer(("127.0.0.1", 0), Streaming)
        self.srv.handle_error = lambda *a: None
        self.srv.done = threading.Event()
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()
        self.addCleanup(self.srv.server_close)
        self.addCleanup(self.srv.shutdown)
        self.url = "http://127.0.0.1:%d/pkg.mup" % self.srv.server_address[1]

    def test_the_probe_reads_16_bytes_and_closes_instead_of_reading_the_body(self):
        n = 1000
        self.assertEqual(rh.probe_range(self.url, n, Streaming.SIZE, []), ("bytes=%d-" % n, 16))
        self.assertTrue(self.srv.done.wait(30))
        self.assertEqual(self.srv.last_range, "bytes=%d-" % n)
        self.assertLess(self.srv.sent, Streaming.SIZE // 8, "the client read far more than 16 bytes")

    def test_get_honours_a_read_limit(self):
        status, _h, body = rh.get(self.url, {"Range": "bytes=0-"}, limit=16)
        self.assertEqual((status, body), (206, b"\xab" * 16))
        self.assertTrue(self.srv.done.wait(30))
        self.assertLess(self.srv.sent, Streaming.SIZE // 8)


class FeedVerdict(unittest.TestCase):
    def test_a_feed_signed_by_a_given_key_verifies_and_another_does_not(self):
        sys.path.insert(0, os.path.join(REPO, "tools", "update"))
        import ed25519
        seed = bytes(range(32))
        pub = ed25519.public_key(seed) if hasattr(ed25519, "public_key") else None
        if pub is None:
            self.skipTest("ed25519.public_key missing")
        data = b'{"format":1}'
        sig = ed25519.sign(seed, data)
        self.assertIn("verified", rh.verify_feed(data, sig, [pub.hex()]))
        with self.assertRaises(ValueError):
            rh.verify_feed(data, sig, [("00" * 31) + "01"])
        self.assertIn("not checked", rh.verify_feed(data, sig, []))
        self.assertIn("production key A", rh.verify_feed(data, sig, ["A=" + pub.hex()]))
        self.assertIn("production key B", rh.verify_feed(data, sig, ["B=" + pub.hex()]))                          # a lone key B is B
        self.assertIn("production key B", rh.verify_feed(data, sig, ["A=" + "00" * 31 + "01", "B=" + pub.hex()]))
        self.assertIn("production key B", rh.verify_feed(data, sig, [("A", "00" * 31 + "01"), ("B", pub.hex())]))
        self.assertIn("production key A", rh.verify_feed(data, sig, [pub.hex()]))                                  # unlabelled: by position
        self.assertIn("production key B", rh.verify_feed(data, sig, ["00" * 31 + "01", pub.hex()]))

    def test_the_key_arguments(self):
        self.assertEqual(rh.parse_pubkeys(["A=ab", "B=cd"]), [("A", "ab"), ("B", "cd")])
        self.assertEqual(rh.parse_pubkeys(["B=cd"]), [("B", "cd")])
        self.assertEqual(rh.parse_pubkeys(None), [])
        with self.assertRaises(ValueError):
            rh.parse_pubkeys(["A=zz"])


GOOD_LAUNCHER = """2026-12-20T00:36:01.100 event=launcher.start splash_painted_ms=40
2026-12-20T00:36:03.200 event=app.started trial=0
2026-12-20T02:11:04.000 event=app.apply_update
2026-12-20T02:11:05.000 event=update.staged version=1.0.1 armed=1
2026-12-20T02:11:09.000 event=app.started trial=1
2026-12-20T02:11:14.000 event=update.confirmed version=1.0.1
2026-12-20T02:11:14.100 event=trial.confirmed
"""
GOOD_APP = """2026-12-19T21:36:30.000Z WARN update event=update.check by=auto installed=1.0.0 offered=1.0.1 result=staged package=delta
2026-12-19T23:11:03.500Z WARN update armed 1.0.1 (window): exit 75
2026-12-19T23:11:20.000Z WARN update event=update.check by=auto installed=1.0.1 offered=1.0.1 result=skipped code=update.no_package
"""


class Evaluate(unittest.TestCase):
    def run_eval(self, launcher=GOOD_LAUNCHER, app=GOOD_APP, tree="1.0.1", before="h1", after="h1"):
        return rh.evaluate(launcher, app, "1.0.0", "1.0.1", tree, before, after)

    def failed(self, res):
        return [n for n, ok, _ in res if not ok]

    def test_a_good_run_passes_every_check_and_quotes_the_lines(self):
        res = self.run_eval()
        self.assertEqual(self.failed(res), [])
        quoted = "\n".join("\n".join(l) for _n, _o, l in res)
        for needle in ("result=staged package=delta", "armed 1.0.1 (window): exit 75", "local 02:11", "event=update.staged version=1.0.1 armed=1", "event=trial.confirmed"):
            self.assertIn(needle, quoted)
        with_kind = self.kind_eval("delta")                                     # ruling 368: the same lines, and the kind is in the check name
        self.assertEqual(self.failed(with_kind), [])
        self.assertIn("package=delta", with_kind[0][0])
        for needle in ("result=staged package=delta", "armed 1.0.1 (window): exit 75", "event=trial.confirmed"):
            self.assertIn(needle, "\n".join("\n".join(l) for _n, _o, l in with_kind))

    # ruling 368: the staged line carries the package kind and the evidence says which kind was staged
    FALLBACK_APP = GOOD_APP.replace(
        "2026-12-19T21:36:30.000Z WARN update event=update.check by=auto installed=1.0.0 offered=1.0.1 result=staged package=delta\n",
        "2026-12-19T21:36:20.000Z WARN update event=update.check by=auto installed=1.0.0 offered=1.0.1 result=wrong_base package=delta code=update.wrong_base\n"
        "2026-12-19T21:36:30.000Z WARN update event=update.check by=auto installed=1.0.0 offered=1.0.1 result=staged package=full\n")

    def kind_eval(self, kind, app=GOOD_APP):
        return rh.evaluate(GOOD_LAUNCHER, app, "1.0.0", "1.0.1", "1.0.1", "h1", "h1", expected_kind=kind)

    def test_delta_expected_and_delta_staged_passes_and_the_name_and_evidence_carry_the_kind(self):
        res = self.kind_eval("delta")
        self.assertEqual(self.failed(res), [])
        self.assertEqual(rh.findings_of(res), [])
        self.assertTrue(res[0][0].endswith("package=delta for 1.0.0 -> 1.0.1"), res[0][0])
        self.assertIn("result=staged package=delta", "\n".join(res[0][2]))

    def test_delta_expected_but_full_staged_without_wrong_base_fails(self):
        res = self.kind_eval("delta", GOOD_APP.replace("package=delta", "package=full"))
        self.assertEqual(len(self.failed(res)), 1)
        self.assertIn("package=delta EXPECTED", self.failed(res)[0])
        self.assertIn("package=full", self.failed(res)[0])
        self.assertEqual(rh.findings_of(res), [])
        self.assertIn("result=staged package=full", "\n".join(res[0][2]))

    def test_a_staged_line_without_a_package_field_fails_when_a_kind_is_expected(self):
        res = self.kind_eval("delta", GOOD_APP.replace(" package=delta", ""))
        self.assertEqual(len(self.failed(res)), 1)
        self.assertIn("no package field", self.failed(res)[0])

    def test_wrong_base_delta_then_full_staged_passes_with_a_finding(self):
        res = self.kind_eval("delta", self.FALLBACK_APP)
        self.assertEqual(self.failed(res), [])                                  # still a PASS
        f = rh.findings_of(res)
        self.assertEqual(len(f), 1)
        self.assertIn("delta fell back to full after wrong_base", f[0])
        self.assertIn("report to the director", f[0])
        quoted = "\n".join("\n".join(l) for _n, _o, l in res)
        self.assertIn("result=wrong_base package=delta", quoted)
        self.assertIn("result=staged package=full", quoted)
        self.assertIn("package=full", res[0][0])

    def test_wrong_base_after_the_staged_line_or_a_wrong_base_full_is_not_a_fallback(self):
        late = GOOD_APP.replace("package=delta", "package=full") + "2026-12-19T23:20:00.000Z WARN update event=update.check by=auto installed=1.0.0 offered=1.0.1 result=wrong_base package=delta\n"
        self.assertEqual(len(self.failed(self.kind_eval("delta", late))), 1)
        other = self.FALLBACK_APP.replace("result=wrong_base package=delta", "result=wrong_base package=full")
        self.assertEqual(len(self.failed(self.kind_eval("delta", other))), 1)

    def test_a_wrong_base_for_another_version_pair_does_not_license_a_full_staged_line(self):
        for pair in ("installed=0.9.0 offered=1.0.1", "installed=1.0.0 offered=1.0.2", "installed=0.9.0 offered=1.0.2"):
            other = self.FALLBACK_APP.replace("installed=1.0.0 offered=1.0.1 result=wrong_base", pair + " result=wrong_base")
            res = self.kind_eval("delta", other)
            self.assertEqual(len(self.failed(res)), 1, pair)
            self.assertIn("no wrong_base fallback", self.failed(res)[0])
            self.assertEqual(rh.findings_of(res), [], pair)

    def test_full_expected_and_full_staged_passes_and_full_expected_but_delta_staged_fails(self):
        res = self.kind_eval("full", GOOD_APP.replace("package=delta", "package=full"))
        self.assertEqual((self.failed(res), rh.findings_of(res)), ([], []))
        self.assertTrue(res[0][0].endswith("package=full for 1.0.0 -> 1.0.1"))
        self.assertEqual(len(self.failed(self.kind_eval("full", GOOD_APP))), 1)
        self.assertEqual(len(self.failed(self.kind_eval("full", self.FALLBACK_APP.replace("result=wrong_base package=delta", "result=wrong_base package=full")))), 0)   # full expected, full staged

    def test_refused_and_failed_checks_are_quoted_next_to_the_staged_line(self):
        app = GOOD_APP.replace("2026-12-19T21:36:30", "2026-12-19T21:36:25.000Z WARN update event=update.check by=auto installed=1.0.0 offered=1.0.1 result=failed code=update.io\n2026-12-19T21:36:30")
        quoted = "\n".join(self.kind_eval("delta", app)[0][2])
        self.assertIn("result=failed", quoted)
        self.assertIn("result=staged package=delta", quoted)

    def test_the_evidence_marks_a_finding_and_the_run_still_passes(self):
        res = self.kind_eval("delta", self.FALLBACK_APP)
        with tempfile.TemporaryDirectory() as d:
            rh.write_evidence(d, {"reason": "v1.0.1 over v1.0.0"}, res, "", "RESUME", [], datetime.datetime(2026, 12, 20, 0, 40), None, None)
            with open(os.path.join(d, "evidence.md"), encoding="utf-8") as f:
                text = f.read()
        self.assertIn("**FINDING (the run still PASSES): delta fell back to full after wrong_base", text)
        self.assertIn("## FINDING: " + rh.FINDING_PREFIX, text)
        self.assertNotIn("## FAIL", text)
        self.assertTrue(rh.passed(res, ""))

    def test_armed_outside_the_window_or_by_grace_fails(self):
        late = GOOD_APP.replace("T23:11:03", "T00:40:03").replace("2026-12-19T00:40", "2026-12-20T00:40")      # 03:40 local
        self.assertEqual(len(self.failed(self.run_eval(app=late))), 1)
        self.assertIn("armed inside", self.failed(self.run_eval(app=late))[0])
        self.assertTrue(self.failed(self.run_eval(app=GOOD_APP.replace("(window)", "(grace)"))))
        self.assertTrue(self.failed(self.run_eval(app=GOOD_APP.replace("23:11:03", "22:59:59"))))          # 01:59:59 local
        self.assertEqual(self.failed(self.run_eval(app=GOOD_APP.replace("23:11:03", "23:00:00"))), [])     # 02:00:00 local
        self.assertTrue(self.failed(self.run_eval(app=GOOD_APP.replace("23:11:03", "00:30:00"))))          # 03:30:00 local is outside (exclusive)

    def test_no_staged_line_no_armed_line(self):
        self.assertTrue(self.failed(self.run_eval(app="")))
        self.assertTrue(any("staged" in n for n in self.failed(self.run_eval(app=GOOD_APP.replace("result=staged", "result=failed code=update.bad_signature")))))

    def test_the_launcher_order_and_a_rollback(self):
        swapped = GOOD_LAUNCHER.replace("event=trial.confirmed\n", "") + "2026-12-20T02:11:15 event=trial.confirmed\n"
        self.assertEqual(self.failed(self.run_eval(launcher=swapped)), [])
        self.assertTrue(self.failed(self.run_eval(launcher=GOOD_LAUNCHER.replace("event=update.confirmed", "event=update.rollback version=1.0.1 reason=trial.crash\n x event=update.confirmed"))))
        self.assertTrue(self.failed(self.run_eval(launcher=GOOD_LAUNCHER.replace("event=app.started trial=1\n", ""))))
        self.assertTrue(self.failed(self.run_eval(launcher=GOOD_LAUNCHER.replace("armed=1", "armed=0 reason=missing"))))

    def test_version_and_config_hash(self):
        self.assertTrue(any("installed version" in n for n in self.failed(self.run_eval(tree="1.0.0"))))
        self.assertTrue(any("config.json" in n for n in self.failed(self.run_eval(after="h2"))))
        self.assertTrue(any("config.json" in n for n in self.failed(self.run_eval(before="", after=""))))

    def test_deadline_is_the_next_0330(self):
        import datetime
        self.assertEqual(rh.next_deadline(datetime.datetime(2026, 12, 20, 0, 40)), datetime.datetime(2026, 12, 20, 3, 30))
        self.assertEqual(rh.next_deadline(datetime.datetime(2026, 12, 19, 23, 5)), datetime.datetime(2026, 12, 20, 3, 30))
        self.assertEqual(rh.next_deadline(datetime.datetime(2026, 12, 20, 3, 30)), datetime.datetime(2026, 12, 21, 3, 30))


class PartSummary(unittest.TestCase):
    def watcher(self, samples):
        w = rh.PartWatcher("nowhere")
        w.samples = samples
        return w

    def test_consistent_with_a_resume_and_a_restart_are_told_apart(self):
        ok = self.watcher([(0.0, "a.part", 100), (0.4, "a.part", 160), (0.8, "a.part", 200), (0.9, "a.part", -1)]).summary(100)
        self.assertIn("never shrank", ok)
        bad = self.watcher([(0.0, "a.part", 100), (0.4, "a.part", 0), (0.8, "a.part", 200)]).summary(100)
        self.assertIn("SHRANK", bad)
        self.assertIn("no .part sample", self.watcher([]).summary(100))
        self.assertFalse(self.watcher([(0.0, "a.part", 100), (0.4, "a.part", 160)]).shrank(100))
        self.assertTrue(self.watcher([(0.0, "a.part", 100), (0.4, "a.part", 0)]).shrank(100))

    def evidence(self, checks=(("a check", True, ["line"]),), cmdlines=()):
        with tempfile.TemporaryDirectory() as d:
            rh.write_evidence(d, {"reason": "v1.0.1 over v1.0.0"}, list(checks), "", "RESUME TEXT", ["n"], datetime.datetime(2026, 12, 20, 0, 40), None, None, cmdlines)
            with open(os.path.join(d, "evidence.md"), encoding="utf-8") as f:
                return f.read()

    def checks(self, samples):
        good = rh.evaluate(GOOD_LAUNCHER, GOOD_APP, "1.0.0", "1.0.1", "1.0.1", "h1", "h1")
        return rh.final_checks(good, True, "pkg line", self.watcher(samples), 100)

    DELTA = "1.0.1-delta.mup.part"
    FULL = "1.0.1-full.mup.part"

    def test_the_resume_is_judged_on_the_placed_part_only(self):
        # B1: after a wrong_base the full package downloads from 0; the delta .part (the placed prefix) never shrank
        samples = [(0.0, self.DELTA, 100), (0.02, self.FULL, 0), (0.1, self.FULL, 5000), (0.2, self.DELTA, -1), (0.9, self.FULL, -1)]
        w = self.watcher(samples)
        self.assertTrue(w.shrank(100))                                  # unfiltered: the old behaviour would have failed the valid fallback
        self.assertFalse(w.shrank(100, self.DELTA))
        self.assertTrue(w.shrank(100, self.FULL))                       # and the filter really looks at the named file
        s = w.summary(100, self.DELTA)
        self.assertIn("never shrank", s)
        self.assertIn(self.FULL, s)                                     # named as seen and not judged
        name, ok, _ = rh.resume_check(w, 100, self.DELTA)
        self.assertTrue(ok)
        self.assertIn(self.DELTA, name)
        self.assertFalse(rh.resume_check(self.watcher([(0.0, self.DELTA, 100), (0.1, self.DELTA, 0)]), 100, self.DELTA)[1])      # a real restart still fails
        self.assertIn("no .part sample of " + self.DELTA, self.watcher([(0.0, self.FULL, 0)]).summary(100, self.DELTA))

    def test_a_valid_fallback_passes_the_whole_verdict_and_hashes_the_staged_full_package(self):
        # B1 + B3 through final_checks
        res = rh.evaluate(GOOD_LAUNCHER, self.FALLBACK, "1.0.0", "1.0.1", "1.0.1", "h1", "h1", expected_kind="delta")
        samples = [(0.0, self.DELTA, 100), (0.02, self.FULL, 0), (0.1, self.FULL, 5000), (0.9, self.FULL, -1)]
        checks = rh.final_checks(res, False, "1.0.1-delta.mup is not in update\\downloads any more", self.watcher(samples), 100, self.DELTA, True, "1.0.1-full.mup: sha512 abcd... == the feed's abcd...")
        self.assertTrue(rh.passed(checks, ""), [n for n, o, _ in checks if not o])
        self.assertEqual(len(rh.findings_of(checks)), 1)
        pkg = checks[1]
        self.assertIn("FULL package", pkg[0])
        text = "\n".join(pkg[2])
        self.assertIn("1.0.1-full.mup: sha512", text)                    # both are named in the evidence
        self.assertIn("1.0.1-delta.mup is not in update", text)
        bad = rh.final_checks(res, False, "delta line", self.watcher(samples), 100, self.DELTA, False, "1.0.1-full.mup: sha512 abcd... != the feed's ffff...")
        self.assertFalse(rh.passed(bad, ""))                            # a wrong full hash still fails
        self.assertFalse(rh.passed(rh.final_checks(res, False, "delta line", self.watcher(samples), 100, self.DELTA), ""))   # full not hashed: fails
        plain = rh.final_checks(rh.evaluate(GOOD_LAUNCHER, GOOD_APP, "1.0.0", "1.0.1", "1.0.1", "h1", "h1", expected_kind="delta"), True, "delta ok", self.watcher(samples), 100, self.DELTA)
        self.assertEqual(plain[1][0], "the package file in update\\downloads has the sha512 of the signed feed")          # no finding: unchanged

    FALLBACK = Evaluate.FALLBACK_APP

    def test_hash_check_names_the_file_and_compares_the_sha512(self):
        with tempfile.TemporaryDirectory() as d:
            with open(os.path.join(d, "1.0.1-full.mup"), "wb") as f:
                f.write(b"abc")
            good = hashlib.sha512(b"abc").hexdigest()
            self.assertEqual(rh.hash_check(d, "1.0.1-full.mup", {"sha512": good})[0], True)
            ok, line = rh.hash_check(d, "1.0.1-full.mup", {"sha512": "0" * 128})
            self.assertFalse(ok)
            self.assertIn("!=", line)
            ok, line = rh.hash_check(d, "1.0.1-delta.mup", {"sha512": good})
            self.assertEqual((ok, "1.0.1-delta.mup is not in update" in line), (False, True))

    def test_a_shrinking_part_is_a_failing_check_of_the_verdict(self):
        ok = self.checks([(0.0, "a.part", 100), (0.4, "a.part", 160), (0.9, "a.part", -1)])
        self.assertTrue(rh.passed(ok, ""))
        bad = self.checks([(0.0, "a.part", 100), (0.4, "a.part", 0), (0.8, "a.part", 200)])
        failed = [n for n, o, _ in bad if not o]
        self.assertEqual(len(failed), 1)
        self.assertIn("resume", failed[0])
        self.assertFalse(rh.passed(bad, ""))
        self.assertFalse(rh.passed(ok, "a failure"))
        self.assertEqual(bad[1][0], "the package file in update\\downloads has the sha512 of the signed feed")
        self.assertRegex(self.evidence(bad), r"(?m)^## FAIL: resume")
        self.assertIn("SHRANK", self.evidence(bad))

    def test_the_command_lines_of_the_shipped_exes_are_quoted_and_the_no_switch_heading_needs_them(self):
        text = self.evidence(cmdlines=[("mithnah.exe", "123", "C:\\Users\\x\\app\\mithnah.exe"), ("launcher.exe", "99", "launcher.exe")])
        self.assertIn("mithnah.exe (pid 123): C:\\Users\\x\\app\\mithnah.exe", text)
        self.assertIn("(no switch is passed)", text)
        unread = self.evidence()
        self.assertIn("(not readable)", unread)
        self.assertNotIn("no switch is passed", unread)

    def test_command_lines_are_parsed_and_a_missing_powershell_is_tolerated(self):
        done = mock.Mock(stdout="mithnah.exe|123|C:\\a\\mithnah.exe\r\nlauncher.exe|9|launcher.exe -x|y\r\n\r\n".encode())
        with mock.patch.object(rh.subprocess, "run", return_value=done):
            self.assertEqual(rh.command_lines(), [("mithnah.exe", "123", "C:\\a\\mithnah.exe"), ("launcher.exe", "9", "launcher.exe -x|y")])
        with mock.patch.object(rh.subprocess, "run", side_effect=FileNotFoundError):
            self.assertEqual(rh.command_lines(), [])


class Seed(unittest.TestCase):
    def profile(self):
        with open(os.path.join(REPO, "content", "profiles", "ahsa.json"), encoding="utf-8") as f:
            return json.load(f)

    def test_the_config_is_the_profiles_defaults_with_the_first_run_finished(self):
        p = self.profile()
        c = rh.config_from_profile(p)
        self.assertTrue(c["onboardingCompleted"])
        self.assertEqual((c["zone"], c["method"], c["calendar"]), (p["zone"], p["method"], p["calendar"]))
        self.assertEqual((c["location"]["lat"], c["location"]["lng"], c["location"]["name"]), (p["place"]["lat"], p["place"]["lng"], p["place"]["nameAr"]))
        self.assertEqual(c["clockFormat"], "12")
        self.assertTrue(c["update"]["auto"])

    def test_the_optional_features_equal_the_defaults_of_schema_h(self):
        with open(os.path.join(REPO, "core", "config", "schema.h"), encoding="utf-8") as f:
            text = f.read()
        body = re.search(r"struct Features \{(.*?)\n\};", text, re.S).group(1)
        defaults = {m.group(1): m.group(2) == "true" for m in re.finditer(r"^\s*bool (\w+) = (true|false);", body, re.M)}
        self.assertGreaterEqual(len(defaults), 8)
        self.assertEqual(rh.config_from_profile(self.profile())["features"], defaults)
        for k in ("announcementBanner", "qiblaDisplay", "autoContentToday"):
            self.assertIs(defaults[k], False)

    def test_the_seeded_keys_are_the_keys_the_app_writes(self):
        # core/config/schema.cpp toJson writes the config with j.insert(key("...")): the seed carries exactly those keys, so the app's lenient parse corrects
        # nothing and never rewrites config.json (the "config unchanged" check depends on it). locationSource is "city" (from the acceptance seed): an operator
        # who finished onboarding picked a city, which is what the profile's place stands for; locationAccuracyMeters and locationFixedAt stay null with it.
        with open(os.path.join(REPO, "core", "config", "schema.cpp"), encoding="utf-8") as f:
            src = f.read()
        written = re.findall(r'\bj\.insert\(key\("(\w+)"\)', src)
        self.assertGreaterEqual(len(written), 25)
        c = rh.config_from_profile(self.profile())
        self.assertEqual(sorted(c), sorted(written))
        loc = re.search(r'j\.insert\(key\("location"\), QJsonObject\{(.*?)\}\);', src).group(1)
        self.assertEqual(sorted(c["location"]), sorted(re.findall(r'key\("(\w+)"\)', loc)))
        upd = re.search(r'j\.insert\(key\("update"\), QJsonObject\{(.*?)\}\);', src).group(1)
        self.assertEqual(sorted(c["update"]), sorted(re.findall(r'key\("(\w+)"\)', upd)))
        with open(os.path.join(REPO, "core", "config", "schema.h"), encoding="utf-8") as f:
            self.assertEqual(c["schemaVersion"], int(re.search(r"kSchemaVersion = (\d+);", f.read()).group(1)))
        self.assertEqual(c["locationSource"], "city")

    def test_the_zone_must_be_the_runners(self):
        p = self.profile()
        with mock.patch.object(rh, "local_offset", return_value=10800):
            self.assertIsNone(rh.zone_problem(p))
        with mock.patch.object(rh, "local_offset", return_value=0):
            self.assertIn("tzutil", rh.zone_problem(p))
        with mock.patch.object(rh, "local_offset", return_value=10800):
            self.assertIn("zone", rh.zone_problem(dict(p, zone="Asia/Baghdad")))

    def test_seed_writes_only_config_and_the_firewall_record(self):
        with tempfile.TemporaryDirectory() as d:
            inst, data, out = (os.path.join(d, n) for n in ("inst", "data", "out"))
            os.makedirs(inst)
            args = mock.Mock(profile=os.path.join(REPO, "content", "profiles", "ahsa.json"), out=out)
            with mock.patch.object(rh, "default_dirs", return_value=(inst, data)), mock.patch.object(rh, "local_offset", return_value=10800), \
                    contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(rh.cmd_seed(args), 0)
            self.assertEqual(os.listdir(data), ["config.json"])
            with open(os.path.join(inst, "install-info.ini"), encoding="utf-8") as f:
                self.assertIn("firewall=ok", f.read())
            with open(os.path.join(out, "config.sha256.before")) as f:
                self.assertEqual(f.read(), rh.sha(os.path.join(data, "config.json")))


@unittest.skipIf(yaml is None, "PyYAML is not installed")
class Workflow(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(os.path.join(REPO, ".github", "workflows", "rehearsal.yml"), encoding="utf-8") as f:
            cls.text = f.read()
        cls.doc = yaml.safe_load(cls.text)
        cls.job = cls.doc["jobs"]["rehearse"]

    def step(self, needle):
        got = [s for s in self.job["steps"] if needle in s.get("name", "")]
        self.assertEqual(len(got), 1, needle)
        return got[0]

    def test_triggers_runner_and_permissions(self):
        on = self.doc.get("on", self.doc.get(True))
        self.assertEqual(on["schedule"], [{"cron": "30 21 * * *"}])      # 00:30 Riyadh
        self.assertIn("workflow_dispatch", on)
        self.assertEqual(self.job["runs-on"], "windows-2022")      # pinned, as release.yml
        with open(os.path.join(REPO, ".github", "workflows", "release.yml"), encoding="utf-8") as f:
            self.assertEqual(yaml.safe_load(f)["jobs"]["release"]["runs-on"], self.job["runs-on"])
        self.assertEqual(self.doc["permissions"], {"contents": "read", "actions": "read"})      # no write secret

    def test_every_action_is_pinned_by_commit_sha(self):
        for s in self.job["steps"]:
            if "uses" in s:
                self.assertRegex(s["uses"], r"@[0-9a-f]{40}$", s["uses"])

    def test_explicit_timeouts_fit_the_six_hour_limit(self):
        self.assertLessEqual(self.job["timeout-minutes"], 330)
        total = 0
        for s in self.job["steps"]:
            if "run" in s:
                self.assertIn("timeout-minutes", s, s["name"])
                total += s["timeout-minutes"]
        self.assertLessEqual(total, self.job["timeout-minutes"] + 60)
        self.assertLessEqual(self.step("The wall")["timeout-minutes"], 240)
        self.assertEqual(self.step("The wall")["timeout-minutes"], rh.WALL_STEP_TIMEOUT_MIN)                 # the plan's "too late tonight" arithmetic uses it
        prep = sum(self.step(n)["timeout-minutes"] for n in ("Previous published installer", "Seed what", "The real feed"))
        self.assertEqual(prep, rh.PREP_BUDGET_MIN)

    def test_the_runner_is_set_to_the_walls_zone_and_nothing_moves_the_clock(self):
        z = self.step("The runner is in the wall's zone")["run"]
        self.assertIn('tzutil /s "Arab Standard Time"', z)
        for bad in ("Set-Date", "w32tm", "time.json", "--test-", "faketime"):
            self.assertNotIn(bad, self.text)

    def test_no_test_switch_the_launcher_is_started_by_the_helper_without_arguments(self):
        with open(os.path.join(CI, "rehearsal.py"), encoding="utf-8") as f:
            src = f.read()
        self.assertNotIn("--test-", src.replace('"--test-" in', ""))
        self.assertIn('subprocess.Popen([os.path.join(inst, "launcher.exe")]', src)
        self.assertNotIn("--launcher-data-dir", src)
        self.assertNotIn("MITHNAH_DATA_DIR", src)

    def test_the_neutral_end_skips_every_step_after_the_plan(self):
        after = False
        for s in self.job["steps"]:
            if s.get("id") == "plan":
                after = True
                continue
            if after and ("run" in s or "uses" in s):
                self.assertIn("steps.plan.outputs.action", s["if"], s["name"])

    def test_the_artifact_names_the_marker_and_keeps_the_logs_on_failure(self):
        up = self.step("Logs and evidence")
        self.assertTrue(up["if"].startswith("always()"))
        self.assertEqual(up["with"]["name"], "rehearsal-${{ steps.plan.outputs.tag }}-${{ steps.finish.outputs.outcome || 'failed' }}")
        self.assertIn("rehearsal-$latest-$s", self.step("Plan")["run"])
        self.assertIn("for s in ok failed", self.step("Plan")["run"])

    def test_the_marker_is_written_only_when_the_wall_step_started(self):
        up = self.step("Logs and evidence")
        self.assertIn("steps.plan.outputs.action == 'rehearse'", up["if"])
        self.assertIn("steps.wall.outcome != 'skipped'", up["if"])
        self.assertNotIn("!= 'neutral'", up["if"])                                  # a 'fail' plan (a release without its feed) leaves no marker
        fin = self.step("Evidence (step summary)")
        self.assertIn("!= 'neutral'", fin["if"])                                    # but it still writes the step summary
        self.assertIn("steps.plan.outputs.action == 'fail'", self.step("A plan that fails the night")["if"])

    def uploads(self, ctx):
        """The upload-artifact steps that run with these step results, by the names they would upload (the YAML's own `if` and `name`, evaluated)."""
        return [gh_expr_str(s["with"]["name"], ctx) for s in self.job["steps"] if "upload-artifact" in s.get("uses", "") and gh_if(s["if"], ctx)]

    def test_the_marker_only_when_the_wall_ran_and_pre_wall_logs_under_another_name(self):
        base = {"steps.plan.outputs.action": "rehearse", "steps.plan.outputs.tag": "v1.0.1", "github.run_id": "4242", "github.run_attempt": "2"}
        for wall, outcome, want in (("success", "ok", ["rehearsal-v1.0.1-ok"]), ("failure", "failed", ["rehearsal-v1.0.1-failed"]),
                                    ("cancelled", "failed", ["rehearsal-v1.0.1-failed"]), ("cancelled", "", ["rehearsal-v1.0.1-failed"]),     # finish did not run
                                    ("skipped", "failed", ["prewall-v1.0.1-4242-2"]), ("", "failed", ["prewall-v1.0.1-4242-2"])):
            self.assertEqual(self.uploads(dict(base, **{"steps.wall.outcome": wall, "steps.finish.outputs.outcome": outcome})), want, wall)
        for action in ("neutral", "fail", ""):
            self.assertEqual(self.uploads(dict(base, **{"steps.plan.outputs.action": action, "steps.wall.outcome": "skipped"})), [], action)
        pre = self.step("Logs of a failure before the wall")
        self.assertNotIn("rehearsal-", pre["with"]["name"])
        self.assertEqual(pre["with"]["name"], "prewall-${{ steps.plan.outputs.tag }}-${{ github.run_id }}-${{ github.run_attempt }}")        # ruling 287
        for s in self.job["steps"]:                                                 # no artifact name but the marker can start with "rehearsal-"
            if "upload-artifact" in s.get("uses", "") and s is not self.step("Logs and evidence"):
                self.assertFalse(s["with"]["name"].lower().startswith("rehearsal-"), s["name"])

    def test_the_finish_step_gets_the_walls_outcome_through_env(self):
        fin = self.step("Evidence (step summary)")
        self.assertEqual(fin["env"]["WALL_OUTCOME"], "${{ steps.wall.outcome }}")
        self.assertEqual(fin["env"]["JOB_STATUS"], "${{ job.status }}")
        self.assertIn('--wall-outcome "$WALL_OUTCOME"', fin["run"])

    def test_the_plan_looks_up_markers_by_name_with_pagination_and_lets_python_decide(self):
        run = self.step("Plan")["run"]
        self.assertIn('gh api "repos/$GITHUB_REPOSITORY" > "$OUT/api/repo.json" || exit 1', run)
        self.assertIn('gh api "repos/$GITHUB_REPOSITORY/actions/workflows/rehearsal.yml" > "$OUT/api/workflow.json" || exit 1', run)
        self.assertIn('gh api --paginate "repos/$GITHUB_REPOSITORY/actions/artifacts?name=rehearsal-$latest-$s&per_page=100" > "$OUT/api/artifacts-$s.json" || exit 1', run)
        self.assertIn('gh api "repos/$GITHUB_REPOSITORY/actions/runs/$id" > "$OUT/api/runs/$id.json" || exit 1', run)
        self.assertIn("rehearsal.py marker-runs", run)
        self.assertIn('--event "$GITHUB_EVENT_NAME"', run)                          # ruling 284: for the wording only, from the env (never ${{ }})
        self.assertIn("--runs-dir", run)
        self.assertNotIn("--jq", run.replace("--jq .tag_name", ""))                 # no filtering in jq: Python decides (ruling 276)
        self.assertNotIn("workflows/rehearsal.yml/runs", run)
        self.assertLess(run.index("marker-runs"), run.index("actions/runs/$id"))
        # on the Windows runner Python prints CR LF: the CR is stripped before the ids are checked as digits (else every night fails "unusable run id")
        self.assertIn("ids=\"${ids//$'\\r'/}\"", run)
        self.assertLess(run.index("ids=\"${ids//"), run.index('case "$id" in'))
        for line in run.splitlines():
            if re.search(r"\bgh api\b", line) and "releases/latest" not in line and "api()" not in line:
                self.assertIn("|| exit 1", line, line)

    def test_a_releases_latest_error_other_than_404_fails_the_job(self):
        run = self.step("Plan")["run"]
        self.assertIn("HTTP 404", run)
        self.assertNotIn('latest=""; fi\n          api', run)
        self.assertRegex(run, r"HTTP 404.*?; then latest=\"\"; else .*?exit 1; fi")
        self.assertNotIn("2>/dev/null", run)                                        # no error is thrown away

    def test_the_summary_and_the_keys(self):
        self.assertIn('"A=$KEY_A"', self.step("The real feed")["run"])
        self.assertIn('"B=$KEY_B"', self.step("The real feed")["run"])

    def test_no_untrusted_text_is_interpolated_into_a_script(self):
        for s in self.job["steps"]:
            if "run" in s:
                self.assertNotIn("${{", s["run"], s["name"])


def _gh_py(expr, ctx):
    """A GitHub Actions expression of the subset rehearsal.yml uses (always(), ==, !=, &&, ||, parentheses, 'strings', steps.* / github.*) as Python.
    Safe to eval: the input is this repository's own rehearsal.yml, every context value is inserted by repr(), anything outside the subset raises, and
    eval runs with no builtins."""
    def tok(m):
        t = m.group(0)
        return {"always()": "True", "&&": " and ", "||": " or "}.get(t) or repr(ctx.get(t, ""))
    py = re.sub(r"always\(\)|&&|\|\||(?:steps|github)\.[\w.]+", tok, expr)
    if re.search(r"!(?!=)|\bcontains\b|\bfromJSON\b|\$\{\{", py):
        raise ValueError("unsupported expression: %s" % expr)
    return py


def gh_if(expr, ctx):
    return bool(eval(_gh_py(expr, ctx), {"__builtins__": {}}, {}))


def gh_expr_str(text, ctx):
    return re.sub(r"\$\{\{(.*?)\}\}", lambda m: str(eval(_gh_py(m.group(1), ctx), {"__builtins__": {}}, {})), text)


@unittest.skipIf(yaml is None, "PyYAML is not installed")
class Nights(unittest.TestCase):
    """Nights in a row, through the real pieces: the marker filter, plan(), finish's outcome and rehearsal.yml's own upload conditions and names."""

    @classmethod
    def setUpClass(cls):
        with open(os.path.join(REPO, ".github", "workflows", "rehearsal.yml"), encoding="utf-8") as f:
            cls.steps = yaml.safe_load(f)["jobs"]["rehearse"]["steps"]

    def setUp(self):
        self.artifacts, self.runs, self.run_id = [], {}, 5000

    def night(self, now, minutes, rels, wall="success", force=False):
        """One night. `wall`: success | failure | cancelled (the wall step ran) or skipped (a failure before the wall). Returns (plan, colour, uploads)."""
        self.run_id += 1
        texts = [pages([a for a in self.artifacts if a["name"].endswith("-ok")]), pages([a for a in self.artifacts if a["name"].endswith("-failed")])]
        ok, failed = rh.count_markers(texts, self.runs, REPO_JSON, WF_JSON, "v1.0.1", now, log=lambda _l: None)
        p = rh.plan(rels, "v1.0.1", ok, failed, force, minutes, now_utc=now, event="workflow_dispatch" if force else "schedule")
        ran = p["action"] == "rehearse"
        wall_outcome = wall if ran else "skipped"
        passed = ran and wall == "success"
        ctx = {"steps.plan.outputs.action": p["action"], "steps.plan.outputs.tag": p["tag"], "github.run_id": str(self.run_id), "github.run_attempt": "1",
               "steps.wall.outcome": wall_outcome,
               "steps.finish.outputs.outcome": rh.finish_outcome("success" if passed else "failure", p["action"], passed, wall_outcome)}
        up = [gh_expr_str(s["with"]["name"], ctx) for s in self.steps if "upload-artifact" in s.get("uses", "") and gh_if(s["if"], ctx)]
        for i, name in enumerate(up):
            self.artifacts.append(artifact(self.run_id * 10 + i, name, self.run_id))
        self.runs[self.run_id] = run_obj(self.run_id, event="workflow_dispatch" if force else "schedule")
        red = p["action"] == "fail" or (ran and wall != "success")
        return p, "red" if red else "green", up

    def test_a_late_night_then_a_rehearsal(self):
        rels = rels_ready(2 * H)
        p, colour, up = self.night(NOW, LATE, rels)
        self.assertEqual((p["action"], colour, up), ("neutral", "green", []))
        self.assertIn("too late tonight", p["reason"])
        p, colour, up = self.night(NOW + D, IN_TIME, rels)
        self.assertEqual((p["action"], colour, up), ("rehearse", "green", ["rehearsal-v1.0.1-ok"]))
        p, colour, up = self.night(NOW + 2 * D, IN_TIME, rels)                         # rehearsed: not repeated
        self.assertEqual((p["action"], colour, up), ("neutral", "green", []))

    def test_a_pre_wall_failure_then_a_rehearsal(self):
        rels = rels_ready(2 * H)
        p, colour, up = self.night(NOW, IN_TIME, rels, wall="skipped")
        self.assertEqual((p["action"], colour, up), ("rehearse", "red", ["prewall-v1.0.1-5001-1"]))
        p, colour, up = self.night(NOW + D, IN_TIME, rels)                             # the prewall artifact is no marker: tried again
        self.assertEqual((p["action"], colour, up), ("rehearse", "green", ["rehearsal-v1.0.1-ok"]))

    def test_rows_5_6_7_by_the_walls_outcome(self):
        for wall, colour, name in (("success", "green", "rehearsal-v1.0.1-ok"), ("failure", "red", "rehearsal-v1.0.1-failed"),
                                   ("cancelled", "red", "rehearsal-v1.0.1-failed"), ("skipped", "red", "prewall-v1.0.1-5001-1")):
            self.setUp()
            p, got, up = self.night(NOW, IN_TIME, rels_ready(10 * D), wall=wall)
            self.assertEqual((p["action"], got, up), ("rehearse", colour, [name]), wall)
            p, got, up = self.night(NOW + D, IN_TIME, rels_ready(11 * D))
            self.assertEqual(p["action"], "rehearse" if wall == "skipped" else "neutral", wall)        # a failed wall is never retried by itself

    def test_late_nights_turn_red_after_72_hours_and_a_rehearsal_ends_it(self):
        rels = rels_ready(2 * H)
        colours = [self.night(NOW + i * D, LATE, rels)[1] for i in range(5)]
        self.assertEqual(colours, ["green", "green", "green", "red", "red"])            # ready 2 h, 26 h, 50 h, 74 h, 98 h before the plan
        p, colour, up = self.night(NOW + 5 * D, IN_TIME, rels)
        self.assertEqual((p["action"], colour, up), ("rehearse", "green", ["rehearsal-v1.0.1-ok"]))
        self.assertEqual(self.night(NOW + 6 * D, LATE, rels)[1], "green")             # marked: a late night is neutral again


if __name__ == "__main__":
    unittest.main()
