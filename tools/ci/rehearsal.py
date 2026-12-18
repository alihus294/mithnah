#!/usr/bin/env python3
"""Rehearsal of the online update on the REAL feed (rulings 256-264, 271-277; two walls: Plan 5, rulings 395 and 415): the helper of
.github/workflows/rehearsal.yml. Standard library only.

Two jobs (JOB = previous | two-back), each on its own runner with its own wall: `previous` installs the release before the latest and expects the delta,
`two-back` installs the second-newest older release and expects the full package. Every marker and artifact name carries the base the wall started from.

  rehearsal.py zone-check <profile.json>                       the runner's zone is the wall's zone (Windows "Arab Standard Time" = Asia/Riyadh, +03:00, no DST)
  rehearsal.py marker-names --releases F --latest TAG --base JOB
                                                               the marker names this job must look up, one per line (none when the job has no base)
  rehearsal.py marker-runs --repo-json F --releases F --base JOB --latest TAG --artifacts F...
                                                               the run ids whose actions/runs/<id> must be saved for the marker decision (ruling 276)
  rehearsal.py plan --repo R --releases releases.json --base JOB --latest TAG --artifacts F... --repo-json F --workflow-json F --runs-dir D [--force] [--event E] --out DIR
                                                               what tonight's run does: rehearse | neutral | fail (outputs to $GITHUB_OUTPUT, plan.json); every neutral end
                                                               writes $GITHUB_STEP_SUMMARY; the trusted markers are counted here, from the saved API answers
  rehearsal.py install --plan DIR/plan.json --out DIR          download the job's BASE published installer from its real URL, check its hash, install it silently
  rehearsal.py seed --profile P --out DIR                      config.json (onboarding completed + the build's profile defaults) and install-info firewall=ok. Nothing else
  rehearsal.py prepare --plan P --feed-url U [--pubkey [LABEL=]HEX]... --out DIR
                                                               fetch + verify the real feed, one range request to the real asset URL (status, headers, redirect
                                                               chain), put a true prefix of the package where the wall resumes it, and one probe in the
                                                               wall's form (Range: bytes=<prefix>-) that reads 16 bytes and closes
  rehearsal.py run --plan P --out DIR                          start the installed launcher (NO flags), wait for staged / armed (02:00-03:30) / apply / healthy,
                                                               then judge the logs; exit 1 on any failed check
  rehearsal.py finish --plan P --out DIR --job-status S [--wall-outcome O]
                                                               evidence.md to the step summary, outcome ok|failed for the artifact name; a failure before the wall
                                                               step is "failed before the wall, not a rehearsal" (ruling 271)

Never a test switch: the wall is started by the installed launcher.exe with no arguments, in the data folder the shipped exe chooses by itself (%APPDATA%\\Mithnah).
The only things written before the start are config.json (what an operator who finished the first run would have) and install-info.ini firewall=ok (what the
other runners write, ruling 136). Exit codes: 0 ok, 1 a check failed, 2 usage."""
import argparse
import datetime
import hashlib
import json
import os
import re
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tests", "acceptance", "lib"))
sys.path.insert(0, os.path.join(REPO, "tools", "update"))

WINDOW_START_MIN = 2 * 60           # core/update/quiet_time.h kWindowStartMinute
WINDOW_END_MIN = 3 * 60 + 30        # kWindowEndMinute (exclusive)
RIYADH_OFFSET_S = 3 * 3600
START_FROM_MIN = 22 * 60 + 30       # a run that starts between 22:30 and 02:15 local can reach the window and finish (start_problem)
START_UNTIL_MIN = 2 * 60 + 15       # 02:15 + prepare (30) + staging (20) = 03:05: still armed inside the window, with 25 minutes to spare
STAGE_WAIT_S = 20 * 60              # launch -> "result=staged"
APPLY_WAIT_S = 15 * 60              # "armed" -> trial confirmed
PREP_BUDGET_MIN = 30                # the timeouts of the steps between the plan and the wall: install 15 + seed 5 + prepare 10
WALL_STEP_TIMEOUT_MIN = 240         # timeout-minutes of the wall step in rehearsal.yml (tested)
RERUN_UNTIL = datetime.timedelta(days=85)       # no marker and ready longer ago: "needs attention", not rerun (ruling 272; a marker lives 90 days)
LATE_RED_AFTER = datetime.timedelta(hours=72)   # "too late tonight" for a release without a marker ready longer ago: red (ruling 274)
WORKFLOW_PATH = ".github/workflows/rehearsal.yml"
TRUSTED_EVENTS = ("schedule", "workflow_dispatch")
WALL_RAN = ("success", "failure", "cancelled")  # steps.wall.outcome when the wall step started (a timeout is "failure")
SEMVER = re.compile(r"^v(\d+)\.(\d+)\.(\d+)$")
BASES = ("previous", "two-back")                # the matrix of rehearsal.yml: one wall per base (Plan 5)
EXPECT = {"previous": "delta", "two-back": "full"}
# Q5c (director ruling 415): the one-job workflow wrote rehearsal-<tag>-ok without the base. That old name is honoured only for this literal tag and only in
# the previous job (its wall was v1.0.1 over v1.0.0). LEGACY: deleted in the first commit after v1.0.2 is published, with its branch in marker_names and its tests.
LEGACY_MARKER_TAG = "v1.0.1"                    # deleted in the first commit after v1.0.2 is published


# ---------------------------------------------------------------------------------------------------------------- versions and the plan

def semver(tag):
    m = SEMVER.match(tag or "")
    return tuple(int(x) for x in m.groups()) if m else None


def _assets(rel):
    return {a.get("name"): a for a in rel.get("assets") or []}


def _published(rel):
    return not rel.get("draft") and not rel.get("prerelease")


def parse_ts(text):
    """An ISO-8601 time of the GitHub API ('2026-12-15T10:00:00Z') as an aware UTC datetime, or None."""
    try:
        return datetime.datetime.fromisoformat(str(text).replace("Z", "+00:00")).astimezone(datetime.timezone.utc)
    except (ValueError, TypeError):
        return None


def ready_at(release, names):
    """When the release could first have been rehearsed: the latest of its publication and the upload of the files a device needs."""
    times = [parse_ts(release.get("published_at"))]
    assets = _assets(release)
    for n in names:
        times.append(parse_ts((assets.get(n) or {}).get("created_at")))
    times = [t for t in times if t]
    return max(times) if times else None


def base_candidates(releases):
    """The releases a wall can start from, highest first: published, a vX.Y.Z tag, carrying both Mithnah-X-setup.exe and Mithnah-X-full.mup (the same
    condition as release.yml's choice of the delta base)."""
    out = []
    for r in releases:
        t = r.get("tag_name")
        s = semver(t)
        if s and _published(r) and {"Mithnah-%s-setup.exe" % t[1:], "Mithnah-%s-full.mup" % t[1:]} <= set(_assets(r)):
            out.append((s, r))
    return [r for _s, r in sorted(out, key=lambda c: c[0], reverse=True)]


def _job(base):
    if base not in BASES:
        raise ValueError("unknown job %r (one of %s)" % (base, ", ".join(BASES)))
    return base


def choose_base(releases, latest_tag, base):
    """(the base release of the job or None, the number of older candidates). `previous` = the highest candidate older than the latest; `two-back` = the
    second highest. Counted over candidate releases, not version numbers, so a skipped or Electron version does not shift it."""
    idx = BASES.index(_job(base))
    lt = semver(latest_tag)
    older = [r for r in base_candidates(releases) if lt and semver(r["tag_name"]) < lt]
    return (older[idx] if len(older) > idx else None), len(older)


def delta_name(prev_version, version):
    return "Mithnah-%s-to-%s-delta.mup" % (prev_version, version)       # release.yml: the delta against the previous release


def marker_names(tag, base_tag, base):
    """[(artifact name, ok | failed)]: the marker names of `tag` rehearsed from `base_tag` in the job `base`. Empty when either is no vX.Y.Z tag (nothing is
    looked up then). The previous job of the literal tag LEGACY_MARKER_TAG also honours the one-job workflow's rehearsal-<tag>-ok (Q5c)."""
    _job(base)
    if not semver(tag) or not semver(base_tag):
        return []
    names = [("rehearsal-%s-from-%s-ok" % (tag, base_tag), "ok"), ("rehearsal-%s-from-%s-failed" % (tag, base_tag), "failed")]
    if base == "previous" and tag == LEGACY_MARKER_TAG:          # LEGACY (Q5c): deleted in the first commit after v1.0.2 is published
        names.append(("rehearsal-%s-ok" % tag, "ok"))
    return names


def names_for(releases, latest_tag, base):
    """The marker names the job must look up tonight (marker_names over choose_base); [] when the job has no base."""
    b, _n = choose_base(releases, latest_tag, base)
    return marker_names(latest_tag, b["tag_name"], base) if b else []


def start_problem(local_minutes):
    """None when a run that begins its plan at `local_minutes` (minutes since local midnight) can still arm inside 02:00-03:30 and be judged within the wall
    step's timeout; else the reason. The wall step starts PREP_BUDGET_MIN after the plan, waits at most STAGE_WAIT for the staging, arms at 02:00 at the
    earliest, and the apply takes at most APPLY_WAIT; all of it must fit inside WALL_STEP_TIMEOUT_MIN."""
    m = local_minutes
    if not (m >= START_FROM_MIN or m <= START_UNTIL_MIN):
        return "started at %02d:%02d local, outside %02d:%02d-%02d:%02d (the earliest start that reaches the window, and the latest)" % (
            divmod(m, 60) + divmod(START_FROM_MIN, 60) + divmod(START_UNTIL_MIN, 60))
    t = m if m >= START_FROM_MIN else m + 24 * 60             # minutes since the local midnight that began the evening
    begin = t + PREP_BUDGET_MIN                                 # the wall step starts
    armed = max(24 * 60 + WINDOW_START_MIN, begin + STAGE_WAIT_S // 60)       # the latest the wall can arm: staging done, window open
    if armed >= 24 * 60 + WINDOW_END_MIN:
        return "started at %02d:%02d local: the wall could not arm before the window closes at 03:30" % divmod(m, 60)
    if armed + APPLY_WAIT_S // 60 > t + WALL_STEP_TIMEOUT_MIN:         # the wall step may start as early as the plan itself: the shortest time it has
        return "started at %02d:%02d local: the wall step's %d min timeout would end before the apply is judged" % (divmod(m, 60) + (WALL_STEP_TIMEOUT_MIN,))
    return None


def plan(releases, latest_tag, done_ok=0, done_failed=0, force=False, local_minutes=None, repo="", now_utc=None, event="", base="previous"):
    """Decide tonight's run of ONE job (rulings 271-274, per job by Plan 5). `releases`: the GitHub API list; `done_ok`/`done_failed`: the job's trusted
    markers (count_markers over marker_names); `base`: the job, previous (expects the delta) or two-back (expects the full package). Returns a dict with
    `action` (rehearse | neutral | fail) and `reason`; never raises for any release list (an unknown job is a ValueError). `attention` marks a neutral end
    the owner must look at.

    NIGHT x STATE -> outcome (colour of the run), for each job alone: a marker is the job's own (rehearsal-<tag>-from-<base>-ok|failed), so one job's
    marker never marks the other. "ready" = when the release could first be rehearsed (ready_at: publication and upload of the feed, its .sig and the full
    package, and for the previous job its delta); "cannot start" = this run cannot arm in tonight's 02:00-03:30 window and be judged (start_problem: a plan
    outside 22:30-02:15 local, at ANY hour, for schedule and workflow_dispatch alike; ruling 284). The event changes only the words: a scheduled run says
    "too late tonight", a dispatched one "not tonight's window". Every row has a test (test_rehearsal.NightTable).

     #  marker   ready             start         force | end of the night                                                    colour  marker afterwards
     1  ok       any               any           no    | neutral: already rehearsed (ok)                                     green   unchanged
     2  failed   any               any           no    | neutral: already rehearsed (failed), never retried by itself        green   unchanged
     3  ok|fail  any               can start     yes   | rehearse (then as rows 5-7)                                         -       -
     4  ok|fail  any               cannot start  yes   | neutral: "force was asked, nothing ran tonight" (ruling 282)        green   unchanged
     5  none     <= 85 d           can start     any   | rehearse; the wall ran and passed                                   green   -ok
     6  none     <= 85 d           can start     any   | rehearse; the wall ran and failed, was cancelled or timed out       red     -failed
                                                       | (previous job: a wrong_base fallback to the full package fails, Q5a)
     7  none     <= 85 d           can start     any   | rehearse; failed BEFORE the wall (installer download, feed missing  red     none: logs as prewall-<tag>-from-
                                                       | or not verifying, the feed offering the base another kind of               <base>-<run_id>-<attempt>; the
                                                       | package than the job expects, no 206): not a rehearsal                     next night tries again
     8  none     <= 72 h           cannot start  any   | neutral, at any hour (with force: "force was asked, nothing ran")   green   none
     9  none     > 72 h, <= 85 d   cannot start  any   | fail: not rehearsed for N nights (ruling 274), at any hour           red     none
    10  none     > 85 d            any           no    | neutral: needs attention (warning + summary; start by hand, force)  green   none
    11  none     > 85 d            can start     yes   | rehearse (then as rows 5-7)                                         -       -
    12  none     > 85 d            cannot start  yes   | fail: not rehearsed for N nights                                    red     none
    13  -        -                 -             -     | the latest release lacks latest.json, .sig or the full package: fail red     none
   13b  -        -                 -             -     | previous job: the latest lacks its delta from the base (Q5b): fail  red     none
    14  -        -                 -             -     | no rebuild release, or no older base of the rebuild: neutral        green   none
                                                       | (two-back with only one older base: neutral, "no release two back")

    Rows 13 and 13b come before the marker: a release a device cannot update from (by the delta, for 13b) is red whatever was rehearsed.
    Row 12 is red by ruling 274 (no marker, ready more than 72 h, and the run could not start in the window), exactly as row 9: force plays no part in the
    colour; it only lets a release older than 85 days past row 10 (ruling 283).
    Boundaries: exactly 72 h is "<= 72 h", exactly 85 d is "<= 85 d". There is no noon cliff: 11:59 and 12:01 end alike (ruling 284).
    Without `now_utc`, or when no ready time is known, the age is unknown and rows 5-8 apply. A marker (ok or failed) exists only when the wall step started
    (rehearsal.yml, ruling 271)."""
    _job(base)
    p = {"action": "neutral", "reason": "", "tag": latest_tag or "", "version": "", "prev_tag": "", "prev_version": "", "installer_name": "", "installer_url": "",
         "installer_size": 0, "installer_digest": "", "sums_url": "", "marker": "", "attention": False, "job": base, "expect": EXPECT[base]}
    latest = next((r for r in releases if r.get("tag_name") == latest_tag and _published(r)), None)
    if not latest or not semver(latest_tag):
        p["reason"] = "no published release with a vX.Y.Z tag"
        return p
    v = latest_tag[1:]
    p["version"] = v
    assets = _assets(latest)
    if "Mithnah-%s-setup.exe" % v not in assets:
        p["reason"] = "the latest release %s has no Mithnah-%s-setup.exe: it is not a release of the rebuild (the v0.x releases are Electron)" % (latest_tag, v)
        return p
    need = ["latest.json", "latest.json.sig", "Mithnah-%s-full.mup" % v]
    missing = [n for n in need if n not in assets]
    if missing:
        p["action"] = "fail"
        p["reason"] = "release %s is published without %s: a device cannot update from it (ruling 253)" % (latest_tag, ", ".join(missing))
        return p
    prev, older = choose_base(releases, latest_tag, base)
    if older == 0:
        p["reason"] = ("no usable previous published release (an installer and a full package of the rebuild older than %s): nothing to update from" %
                       latest_tag)
        return p
    if prev is None:                    # two-back with a single older base
        p["reason"] = "no release two back of %s: nothing to rehearse by the full package (only %d older release of the rebuild)" % (latest_tag, older)
        return p
    pv = prev["tag_name"][1:]
    p.update(prev_tag=prev["tag_name"], prev_version=pv, marker="rehearsal-%s-from-%s" % (latest_tag, prev["tag_name"]))
    if base == "previous":
        dn = delta_name(pv, v)
        if dn not in assets:            # row 13b (Q5b)
            p["action"] = "fail"
            p["reason"] = ("release %s is published without its delta from %s (%s): a wall on %s would download the full package" %
                           (latest_tag, prev["tag_name"], dn, prev["tag_name"]))
            return p
        need.append(dn)
    marked = bool(done_ok or done_failed)
    if marked and not force:
        p["reason"] = "%s from %s was already rehearsed (%s): a failed rehearsal is never retried by itself, run it by hand with force" % (
            latest_tag, prev["tag_name"], "ok" if done_ok else "failed")
        return p
    inst = _assets(prev)["Mithnah-%s-setup.exe" % pv]
    ready = age = None
    if now_utc is not None and not marked:
        ready = ready_at(latest, need)
        age = now_utc - ready if ready else None
    if age is not None and age > RERUN_UNTIL and not force:
        p["attention"] = True
        p["reason"] = ("needs attention: %s from %s has no rehearsal marker although it was ready on %s UTC, more than %d days ago (a marker lives 90 days: an "
                       "expired one must not repeat a failed rehearsal). Not rerun by itself: start the workflow by hand with force when a rehearsal is wanted" %
                       (latest_tag, prev["tag_name"], ready.strftime("%Y-%m-%d %H:%M"), RERUN_UNTIL.days))
        return p
    if local_minutes is not None:
        why = start_problem(local_minutes)
        if why:
            # ruling 284: the event chooses only the words; the colour is the same at every hour, for schedule and dispatch
            why = "%s: %s" % ("not tonight's window" if event == "workflow_dispatch" else "too late tonight", why)
            p["reason"] = why
            if age is not None and age > LATE_RED_AFTER:          # ruling 274: no marker, ready more than 72 h, and this run could not start in the window
                p["action"] = "fail"
                p["reason"] = "%s from %s not rehearsed for %d nights: no marker although it was ready on %s UTC, and this run could not start in the window (%s)" % (
                    latest_tag, prev["tag_name"], age.days, ready.strftime("%Y-%m-%d %H:%M"), why)
            elif force:                                           # ruling 282
                p["reason"] = "force was asked, nothing ran tonight: %s" % why
            return p
    p.update(action="rehearse", reason="%s from %s by the %s package" % (latest_tag, prev["tag_name"], EXPECT[base]), installer_name=inst["name"],
             installer_url=inst.get("browser_download_url", ""), installer_size=int(inst.get("size") or 0), installer_digest=inst.get("digest") or "",
             sums_url=(_assets(prev).get("SHA256SUMS") or {}).get("browser_download_url", ""))
    return p


# ---------------------------------------------------------------------------------------------------------------- the marker "already rehearsed" (ruling 276)

def parse_pages(text):
    """The output of `gh api --paginate .../actions/artifacts?...`: one JSON object per page, back to back (or one array of them with --slurp). Returns the
    list of artifacts. Anything else (empty output, a page that is not an object with an `artifacts` list, trailing garbage) raises ValueError: an API answer
    that cannot be read is never "no marker" (that would rerun a failed rehearsal)."""
    dec, i, docs = json.JSONDecoder(), 0, []
    text = text or ""
    while True:
        while i < len(text) and text[i].isspace():
            i += 1
        if i >= len(text):
            break
        try:
            doc, i = dec.raw_decode(text, i)
        except json.JSONDecodeError as e:
            raise ValueError("the artifact listing is not JSON: %s" % e)
        docs.extend(doc if isinstance(doc, list) else [doc])
    if not docs:
        raise ValueError("the artifact listing is empty")
    out, totals = [], set()
    for d in docs:
        if not isinstance(d, dict) or not isinstance(d.get("artifacts"), list):
            raise ValueError("an artifact listing page has no artifacts list")
        if "total_count" in d:
            if not isinstance(d["total_count"], int) or isinstance(d["total_count"], bool):
                raise ValueError("an artifact listing page has an unusable total_count")
            totals.add(d["total_count"])
        out.extend(d["artifacts"])
    if totals and totals != {len(out)}:          # ruling 287: a page lost or a listing that changed under the pagination
        raise ValueError("the artifact listing says total_count %s but %d artifacts were read" % (sorted(totals), len(out)))
    return out


def _repo_facts(repo):
    rid, branch = repo.get("id"), repo.get("default_branch")
    if not isinstance(rid, int) or isinstance(rid, bool) or not isinstance(branch, str) or not branch:
        raise ValueError("the repository answer has no usable id and default branch")
    return rid, branch


def _same(a, b):
    return isinstance(a, str) and isinstance(b, str) and a.casefold() == b.casefold()


def _expired(a, now_utc):
    if not isinstance(a.get("expired"), bool):          # ruling 286: never guessed
        raise ValueError("artifact %r has an expired flag that is not a bool" % (a.get("id"),))
    if a["expired"]:
        return True
    exp = parse_ts(a.get("expires_at")) if a.get("expires_at") else None
    return exp is not None and exp <= now_utc


def _label(names):
    return names[0][0].rsplit("-", 1)[0] if names else "(no marker)"


def _candidates(page_texts, names, repo, now_utc, rejected=None):
    """[(kind, artifact)] that pass the artifact's own facts: one of the job's marker names (marker_names; case-insensitive), not expired, and produced by a
    run whose repository and head repository are this repository (compared by id). One saved listing per name, exactly: a name not looked up is never "no
    marker". An artifact with a marker's name that fails is appended to `rejected` as (artifact id, run id, [fields])."""
    if len(page_texts) != len(names):
        raise ValueError("every marker name of the job must be looked up: %d listings for %d names (%s)" % (len(page_texts), len(names), ", ".join(n for n, _k in names)))
    rid, branch = _repo_facts(repo)
    names = {n.casefold(): k for n, k in names}
    seen, out = set(), []
    for text in page_texts:
        for a in parse_pages(text):
            if not isinstance(a, dict):
                raise ValueError("an artifact entry is not an object")
            kind = names.get(a.get("name").casefold()) if isinstance(a.get("name"), str) else None
            wr = a.get("workflow_run") or {}
            if kind is None or a.get("id") in seen:
                continue
            seen.add(a.get("id"))
            bad = []
            if _expired(a, now_utc):
                bad.append("expired")
            if wr.get("repository_id") != rid:
                bad.append("repository id")
            if wr.get("head_repository_id") != rid:
                bad.append("head repository id")
            if not _same(wr.get("head_branch"), branch):
                bad.append("branch")
            if not isinstance(wr.get("id"), int) or isinstance(wr.get("id"), bool):
                bad.append("run id")
            if bad:
                if rejected is not None:
                    rejected.append((a.get("id"), wr.get("id") if isinstance(wr.get("id"), int) else None, bad))
                continue
            out.append((kind, a))
    return out


def candidate_run_ids(page_texts, names, repo, now_utc):
    """The workflow run ids whose `actions/runs/<id>` the workflow must fetch (digits only, sorted, unique)."""
    return sorted({a["workflow_run"]["id"] for _k, a in _candidates(page_texts, names, repo, now_utc)})


def run_problems(run, run_id, repo, workflow):
    """The names of the fields that keep a run's marker from counting ([] = trusted). A marker counts only from THIS repository's rehearsal.yml (path and
    workflow id), on the default branch, started by the schedule or by a person with write access (workflow_dispatch). A fork pull request run can upload an
    artifact of the same name; it is never counted."""
    rid, branch = _repo_facts(repo)
    path = run.get("path") if isinstance(run.get("path"), str) else ""
    checks = (("run id", run.get("id") == run_id), ("event", run.get("event") in TRUSTED_EVENTS), ("branch", _same(run.get("head_branch"), branch)),
              ("path", path.split("@", 1)[0].casefold() == WORKFLOW_PATH.casefold()), ("workflow_id", run.get("workflow_id") == workflow.get("id")),
              ("repository id", (run.get("repository") or {}).get("id") == rid), ("head repository id", (run.get("head_repository") or {}).get("id") == rid))
    return [name for name, ok in checks if not ok]


def trusted_run(run, run_id, repo, workflow):
    return not run_problems(run, run_id, repo, workflow)


def count_markers(page_texts, runs, repo, workflow, names, now_utc, log=print):
    """(ok, failed): the trusted markers of one job. `names`: marker_names(tag, base tag, job); `page_texts`: one saved listing per name; `runs`: {run id: actions/runs/<id> answer}; `repo`: the
    repos/<R> answer; `workflow`: the actions/workflows/rehearsal.yml answer. A candidate whose run was not fetched, or an unreadable answer, raises.
    Every rejected candidate is logged with the NAMES of the fields that failed (never their values: a fork chooses them), plus one ::warning (ruling 285)."""
    if not isinstance(workflow, dict) or not isinstance(workflow.get("id"), int) or not _same(str(workflow.get("path", "")).split("@", 1)[0], WORKFLOW_PATH):
        raise ValueError("the workflow answer is not %s" % WORKFLOW_PATH)
    ok = failed = 0
    rejected = []
    tag = _label(names)
    for kind, a in _candidates(page_texts, names, repo, now_utc, rejected):
        run_id = a["workflow_run"]["id"]
        if run_id not in runs:
            raise ValueError("the run %d of the candidate marker %s was not fetched" % (run_id, a.get("name")))
        bad = run_problems(runs[run_id], run_id, repo, workflow)
        if bad:
            rejected.append((a.get("id"), run_id, bad))
            continue
        ok += kind == "ok"
        failed += kind == "failed"
    for aid, run_id, bad in rejected:
        log("marker candidate artifact %s (run %s) of %s: rejected, failed fields: %s" % (aid, run_id, tag, ", ".join(bad)))
    if rejected:
        log("::warning title=markers::%d marker candidate(s) of %s rejected (not this repository's scheduled or dispatched rehearsal.yml on the default branch, "
            "or expired); the job log names the failed fields" % (len(rejected), tag))
    return ok, failed


# ---------------------------------------------------------------------------------------------------------------- http with the redirect chain

class _NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *a, **k):
        return None


def redact(url):
    """A signed redirect target carries a token in its query: host and path stay, the query becomes its length."""
    u = urllib.parse.urlsplit(url)
    return urllib.parse.urlunsplit((u.scheme, u.netloc, u.path, "", "")) + ("?<%d chars>" % len(u.query) if u.query else "")


_KEEP = ("content-length", "content-range", "accept-ranges", "content-type", "etag", "last-modified", "content-disposition", "location")


def _pick(headers):
    out = {}
    for k in _KEEP:
        v = headers.get(k)
        if v is not None:
            out[k] = redact(v) if k == "location" else v
    return out


def get(url, headers=None, dest=None, hops=None, max_redirects=6, timeout=120, limit=None):
    """GET following redirects by hand so every hop is recorded: (status, headers, body bytes or None when written to `dest`). Sends no credentials.
    `limit`: read at most that many bytes of the body, then close the connection (the rest is never read)."""
    opener = urllib.request.build_opener(_NoRedirect)
    for _ in range(max_redirects + 1):
        req = urllib.request.Request(url, headers=dict({"User-Agent": "mithnah-rehearsal"}, **(headers or {})))
        try:
            resp = opener.open(req, timeout=timeout)
            status, hdrs, stream = resp.status, resp.headers, resp
        except urllib.error.HTTPError as e:
            status, hdrs, stream = e.code, e.headers, e
        if hops is not None:
            sent = {"Range": req.get_header("Range")} if req.get_header("Range") else {}
            hops.append({"url": redact(url), "status": status, "sent": sent, "headers": _pick(hdrs)})
        if status in (301, 302, 303, 307, 308) and hdrs.get("Location"):
            url = urllib.parse.urljoin(url, hdrs["Location"])
            stream.close()
            continue
        try:
            if dest:
                with open(dest, "wb") as f:
                    while True:
                        chunk = stream.read(1 << 20)
                        if not chunk:
                            break
                        f.write(chunk)
                return status, hdrs, None
            return status, hdrs, (stream.read() if limit is None else stream.read(limit))
        finally:
            stream.close()
    raise RuntimeError("more than %d redirects from %s" % (max_redirects, redact(url)))


def sha(path, algo="sha256"):
    h = hashlib.new(algo)
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def format_hops(hops):
    lines = []
    for i, h in enumerate(hops, 1):
        hd = "; ".join("%s: %s" % kv for kv in h["headers"].items())
        sent = "".join("  sent %s: %s" % kv for kv in (h.get("sent") or {}).items())
        lines.append("%d. %d %s%s%s" % (i, h["status"], h["url"], sent, ("  [" + hd + "]") if hd else ""))
    return "\n".join(lines)


# ---------------------------------------------------------------------------------------------------------------- the feed and the package

def pick_package(feed, installed):
    """core/update/feed.cpp choosePackage: newer than installed; a delta whose baseVersion is the installed one first, else the first full."""
    def ver(s):
        return tuple(int(x) for x in s.split("."))
    if ver(feed["version"]) <= ver(installed):
        raise ValueError("the feed offers %s, not newer than the installed %s" % (feed["version"], installed))
    full = None
    for p in feed["packages"]:
        if p.get("kind") == "delta" and p.get("baseVersion") == installed:
            return p, "%s-delta.mup" % feed["version"]
        if p.get("kind") == "full" and full is None:
            full = p
    if full is None:
        raise ValueError("no package fits the installed %s" % installed)
    return full, "%s-full.mup" % feed["version"]      # app/integration/update_controller.cpp:226 finalPath = <version>-<kind>.mup, partPath = finalPath + ".part"


PUBKEY_ARG = re.compile(r"^(?:([A-Za-z0-9_-]{1,8})=)?([0-9a-fA-F]+)$")


def _parse_key(item, i):
    m = PUBKEY_ARG.match(item or "")
    if not m:
        raise ValueError("public key %d is not [LABEL=]HEX" % (i + 1))
    return (m.group(1) or chr(ord("A") + i % 26), m.group(2))


def parse_pubkeys(items):
    """['A=hex', 'B=hex', 'hex'] -> [(label, hex)]: a key without a label is named by its position (A, B, C...); a lone key B keeps its label B."""
    return [_parse_key(item, i) for i, item in enumerate(items or [])]


def verify_feed(json_bytes, sig, pubkeys):
    """Independent of the wall: the feed must verify under one of the production keys (empty list = not checked, reported as such). `pubkeys`: [LABEL=]hex strings or
    (label, hex) pairs."""
    keys = [k if isinstance(k, tuple) else _parse_key(k, i) for i, k in enumerate(pubkeys or [])]
    if not keys:
        return "not checked (no public key given)"
    import ed25519
    for label, k in keys:
        if ed25519.verify(bytes.fromhex(k), json_bytes, sig):
            return "verified with production key %s" % label
    raise ValueError("the signature of latest.json verifies with none of the %d production keys given (%s)" % (len(keys), ", ".join(l for l, _ in keys)))


def write_prefix(url, size, part_path, hops):
    """ONE range request to the real asset URL, written as the .part file: the first half of the package. Returns the prefix length."""
    if size < 2:
        raise ValueError("package of %d bytes cannot be split" % size)
    n = size // 2
    status, hdrs, body = get(url, {"Range": "bytes=0-%d" % (n - 1)}, hops=hops)
    cr = hdrs.get("Content-Range") or ""
    if status != 206:
        raise ValueError("the range request answered %d, not 206 (the server does not honour Range here)" % status)
    if not re.match(r"^bytes 0-%d/%d$" % (n - 1, size), cr):
        raise ValueError("Content-Range %r does not match bytes 0-%d/%d" % (cr, n - 1, size))
    if len(body) != n:
        raise ValueError("got %d bytes for a range of %d" % (len(body), n))
    os.makedirs(os.path.dirname(part_path), exist_ok=True)
    with open(part_path, "wb") as f:
        f.write(body)
    return n


def probe_range(url, start, size, hops, length=16):
    """The resume exactly as the wall asks for it: `Range: bytes=<start>-`, open-ended (core/update/wininet_http_client.cpp:48), on the real asset URL, with
    <start> = the size of the placed prefix. Must answer 206 with `Content-Range: bytes <start>-<size-1>/<size>`. Only `length` bytes are read, then the
    connection is closed (the rest of the package is never downloaded). Returns (the Range header as sent, the number of bytes read)."""
    if not 0 <= start < size:
        raise ValueError("no byte left to probe at offset %d of %d" % (start, size))
    rng = "bytes=%d-" % start
    status, hdrs, body = get(url, {"Range": rng}, hops=hops, limit=length)
    cr = hdrs.get("Content-Range") or ""
    if status != 206:
        raise ValueError("the resume probe Range: %s answered %d, not 206: the wall could not resume this download" % (rng, status))
    if cr != "bytes %d-%d/%d" % (start, size - 1, size):
        raise ValueError("Content-Range %r does not match bytes %d-%d/%d" % (cr, start, size - 1, size))
    want = min(length, size - start)
    if len(body) != want:
        raise ValueError("got %d bytes for a probe of %d" % (len(body), want))
    return rng, len(body)


# ---------------------------------------------------------------------------------------------------------------- seeding

def local_offset():
    return time.localtime().tm_gmtoff or 0


def zone_problem(profile):
    if profile.get("zone") != "Asia/Riyadh":
        return "the profile zone is %r: this rehearsal sets the runner to Arab Standard Time (Asia/Riyadh)" % profile.get("zone")
    if local_offset() != RIYADH_OFFSET_S:
        return "the runner's UTC offset is %+d s, not +10800: tzutil did not take effect" % local_offset()
    return None


def config_from_profile(profile):
    """The fresh-install config of core/config/schema.cpp defaultConfigFor (the profile's place, zone, method, calendar; default mosque name, 12 h clock) with the
    first run finished. Built on the acceptance seed so every field the app writes is present (a lenient parse then corrects nothing and never rewrites it)."""
    import seed
    place = profile["place"]
    c = seed.config(method=profile["method"], city={"lat": place["lat"], "lng": place["lng"], "name": place["nameAr"]}, zone=profile["zone"])
    c["calendar"] = profile["calendar"]
    c["mosqueName"] = "مئذنة"      # kDefaultMosqueName (core/config/schema.cpp:23)
    c["clockFormat"] = "12"                                    # defaultConfigFor
    c["onboardingCompleted"] = True
    # The acceptance seed switches three optional features ON for its screens; a fresh install has them OFF (core/config/schema.h struct Features): tested against schema.h.
    c["features"] = dict(c["features"], announcementBanner=False, qiblaDisplay=False, autoContentToday=False)
    return c


def default_dirs():
    return (os.path.join(os.environ.get("LOCALAPPDATA", ""), "Programs", "Mithnah"), os.path.join(os.environ.get("APPDATA", ""), "Mithnah"))


def tree_version(install_dir):
    try:
        with open(os.path.join(install_dir, "app", ".mithnah-tree"), encoding="utf-8") as f:
            return f.read().splitlines()[1].split(" ", 1)[1]
    except (OSError, IndexError):
        return None


def read_text(path):
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


# ---------------------------------------------------------------------------------------------------------------- the verdict on the logs

APP_STAMP = re.compile(r"^(\d{4})-(\d\d)-(\d\d)T(\d\d):(\d\d):(\d\d)\.(\d{3})Z ")


def app_local_minutes(line, offset_s=RIYADH_OFFSET_S):
    m = APP_STAMP.match(line)
    if not m:
        return None
    y, mo, d, h, mi, s, ms = (int(x) for x in m.groups())
    t = datetime.datetime(y, mo, d, h, mi, s) + datetime.timedelta(seconds=offset_s)
    return t.hour * 60 + t.minute


FINDING_PREFIX = "FINDING for the director: "
FINDING_WARNING = "delta fell back to full after wrong_base: the installer tree differs from the full package - report to the director"


def staged_rx(old, new):
    """The app's staged line for this update, of EITHER package kind (app/integration/update_controller.cpp:295-298 appends ' package=delta|full')."""
    return r"installed=%s offered=%s result=staged" % (re.escape(old), re.escape(new))


FALLBACK_MARK = "(the expected delta was refused as wrong_base first; the full package was staged)"


def findings_of(checks):
    """The names of the FINDING checks (ruling 368): passing checks that the director must still look at."""
    return [n for n, _ok, _l in checks if n.startswith(FINDING_PREFIX)]


def fell_back(checks):
    """True when the app refused the expected delta as wrong_base and staged the full package (a FINDING, or a failure in the previous job)."""
    return any(FALLBACK_MARK in n for n, _ok, _l in checks)


def fallback_rule(p):
    """How a wrong_base fallback to the full package is judged: "fail" in the previous job (Q5a, director ruling 415, amending ruling 368 for this
    workflow: the wall on the release before must take the delta), else ruling 368's PASS plus a FINDING. The two-back job expects the full package, so
    no job of rehearsal.yml reaches the FINDING path any more; it stays for a plan without a job."""
    return "fail" if p.get("job") == "previous" else "finding"


# Ruling 439 (coherence M2): the launcher's REAL event vocabulary (launcher/main.cpp, launcher/core/supervisor.cpp, launcher/core/update_applier.cpp),
# each name decided once. Any failure event in launcher.log fails "launcher: no rollback, rejection or failed step", even when a later attempt
# went on to confirm the update. A name in neither table also fails it (fail closed, quoted with UNKNOWN_EVENT_MARK).
# tools/ci/test/test_rehearsal_launcher_events.py extracts every event= from the launcher sources and fails until a new one is put in one table.
# When the launcher stops writing an event, KEEP its entry and start its reason with LEGACY_MARK ("legacy: no longer written since vX; ..."): the
# rehearsal installs an older release first, and that base launcher may still write it. The test accepts an unwritten name only when so marked.
LEGACY_MARK = "legacy:"
LAUNCHER_FAILURE_EVENTS = {
    "app.failed": "the wall crashed, hung or stopped beating (supervisor.cpp); a restart that later succeeds still hides a crash",
    "app.start_failed": "the wall could not be started at all",
    "backoff": "written only right after app.failed: the launcher waits before starting a crashed wall again",
    "prepare.failed": "prepareLaunch() returned an error; the update could not be applied on that start",
    "prepare.gave_up": "prepare failed too often; the launcher starts the old or current tree without applying",
    "rollback.failed": "a trial failed and the rollback to the previous tree failed too",
    "update.rollback": "the trial of the new version failed and the launcher rolled back",
    "update.rejected": "the launcher refused the staged update (not newer, build failed too often, ...)",
    "build.failed": "building app.new/ from the staged package failed",
    "swap.app_new_invalid": "app.new/ did not verify at swap time; one failed attempt, rebuilt",
    "swap.rename_failed": "the rename of app.new/ to app/ failed; undone",
    "swap.undone": "the first trial start could not be recorded; the swap was undone (a later attempt may still confirm)",
    "swap.obsolete": "app.new/ no longer matched the staged version and was thrown away; one offered update cannot supersede itself",
    "restore.failed": "the data snapshot could not be copied back after a failed trial",
    "confirm.failed": "the healthy trial could not be recorded as confirmed",
    "confirm.unfinished": "the version was confirmed but its journal could not be closed; the next update would wait",
    "journal.lost": "the journal vanished during a trial or rollback; the launcher resumed from the folders",
    "journal.unreadable": "the journal could not be parsed; the launcher repaired without it",
    "journal.foreign": "the journal described another install state; the launcher repaired without it",
    "tree.unreadable": "a .mithnah-tree file is there but cannot be read",
    "bad_versions.unreadable": "the list of failed versions cannot be read",
    "bad_versions.failed": "a failed version could not be put on that list",
    "cleanup.failed": "a leftover folder could not be deleted; harmless for the user, but on a fresh runner it means a file is held, which a gate must see",
    "discards.failed": "the notice of a rejected update could not be written",
    "last_result.failed": "last-result.txt (what the app shows the user about the update) could not be written",
    "launcher.refused": "the launcher refused its data folder (a bad launcher data-dir flag or a forwarded app data-dir flag) and exited 2 without starting the wall",
}
LAUNCHER_BENIGN_EVENTS = {
    "launcher.start": "the launcher started (the order check needs it)",
    "launcher.exit": "the launcher ended; written when the rehearsal stops it",
    "launcher.data_dir": "where the data folder came from (source=appdata or flag); the folder itself is never logged",
    "app.started": "a wall started, trial=0 or trial=1 (the order check needs both)",
    "app.apply_update": "the wall exited 75 to have the staged update applied (the order check needs it)",
    "app.restart": "the wall asked for a plain restart; not a failure",
    "app.quit": "the wall quit as asked; written when the rehearsal stops the launcher",
    "stop": "a stop was requested (the rehearsal stops the launcher at the end)",
    "update.staged": "the armed check; armed=0 is caught by the order check, which needs armed=1",
    "update.postponed": "not now (not armed, disk space, an unreadable list): nothing is counted against the update and the app arms it again; "
                        "if it is never applied the order check fails",
    "update.space": "the free-space figure written before every build; a shortage shows as update.postponed reason=disk_space",
    "update.confirmed": "the trial was confirmed healthy (the order check needs it)",
    "trial.confirmed": "the trial was confirmed healthy (the order check needs it)",
    "journal": "each journal phase written on the normal apply path (build, swap, trial)",
    "old_tree.checked": "a probe of app.old/, run only on the repair paths that journal.lost / journal.unreadable / journal.foreign already fail",
    "oversleep": "the PC was suspended or starved past a deadline; the launcher gives fresh windows instead of killing the wall",
}
UNKNOWN_EVENT_MARK = "   [unknown launcher event: classify it in LAUNCHER_FAILURE_EVENTS or LAUNCHER_BENIGN_EVENTS]"
LAUNCHER_EVENT = re.compile(r"\bevent=([A-Za-z0-9_.]+)")


def launcher_failed_steps(lines):
    """The launcher.log lines that carry a failure event or an event neither table knows (marked), in log order."""
    out = []
    for l in lines:
        m = LAUNCHER_EVENT.search(l)
        if not m or m.group(1) in LAUNCHER_BENIGN_EVENTS:
            continue
        out.append(l if m.group(1) in LAUNCHER_FAILURE_EVENTS else l + UNKNOWN_EVENT_MARK)
    return out


def staged_line_of(app_text, old, new):
    """The app's first update.check line that staged this update (either kind), or ""."""
    return next((l for l in app_text.splitlines() if "event=update.check" in l and re.search(staged_rx(old, new), l)), "")


def evaluate(launcher_text, app_text, old, new, tree_ver, config_before, config_after, offset_s=RIYADH_OFFSET_S, expected_kind=None, wrong_base_fallback="finding"):
    """[(name, ok, [quoted lines])] - every claim the rehearsal makes, with the log lines that carry it.
    expected_kind (ruling 368): the package kind `prepare` placed the .part prefix for (package.json: delta or full). The staged line must carry
    package=<that kind>. One exception: delta expected, an earlier `result=wrong_base package=delta` line, and full staged = the app's own base-mismatch
    fallback. With wrong_base_fallback="finding" (ruling 368) it still PASSES but adds a FINDING check (findings_of) for the director; with "fail" (the
    previous job, Q5a: fallback_rule) the same check FAILS and there is no finding. Any other kind mismatch FAILS."""
    ll = launcher_text.splitlines()
    al = app_text.splitlines()
    out = []

    def add(name, ok, lines):
        out.append((name, bool(ok), list(lines)))

    def find(lines, rx, start=0):
        for i in range(start, len(lines)):
            if re.search(rx, lines[i]):
                return i
        return -1

    chk = [l for l in al if "event=update.check" in l]
    st = [l for l in chk if re.search(staged_rx(old, new), l)]
    trouble = [l for l in chk if re.search(r"result=(wrong_base|refused|failed)", l)]      # always quoted: a fallback or a retry must be visible
    base = "feed fetched, signature accepted, package downloaded, hash and signature accepted: update.check result=staged"
    if expected_kind is None:
        add("%s for %s -> %s" % (base, old, new), bool(st), (st or (chk[-3:] or ["(no event=update.check line in the app log)"])) + [l for l in trouble if l not in st])
    else:
        got = None
        if st:
            m = re.search(r"\bpackage=(\w+)", st[0])
            got = m.group(1) if m else None
        wb_rx = r"installed=%s offered=%s result=wrong_base package=delta\b" % (re.escape(old), re.escape(new))       # the SAME pair as the staged line
        wb = [l for l in chk[:chk.index(st[0])] if re.search(wb_rx, l)] if st else []
        quote = (st[:1] if st else (chk[-3:] or ["(no event=update.check line in the app log)"])) + [l for l in trouble if l not in st[:1]]
        if not st:
            add("%s package=%s for %s -> %s" % (base, expected_kind, old, new), False, quote)
        elif got == expected_kind:
            add("%s package=%s for %s -> %s" % (base, got, old, new), True, quote)
        elif expected_kind == "delta" and got == "full" and wb and wrong_base_fallback == "fail":
            add("%s package=full for %s -> %s %s: FAILURE in the previous job, a wall on the release before must take the delta (Q5a)" % (base, old, new, FALLBACK_MARK),
                False, wb[:1] + [l for l in quote if l not in wb[:1]])
        elif expected_kind == "delta" and got == "full" and wb:
            add("%s package=full for %s -> %s %s" % (base, old, new, FALLBACK_MARK), True, quote)
            add(FINDING_PREFIX + FINDING_WARNING, True, wb[:1] + st[:1] + ["the .part prefix was placed for the delta, so the resume check below does not describe the package that was staged"])
        else:
            add("%s package=%s EXPECTED, staged line says package=%s, no wrong_base fallback, for %s -> %s" % (base, expected_kind, got or "(no package field)", old, new), False, quote)
    armed = [l for l in al if re.search(r"update.* armed %s \(" % re.escape(new), l)]
    ok_arm = False
    if armed:
        m = re.search(r"armed (\S+) \((\w+)\): exit 75", armed[0])
        lm = app_local_minutes(armed[0], offset_s)
        ok_arm = bool(m and m.group(2) == "window" and lm is not None and WINDOW_START_MIN <= lm < WINDOW_END_MIN)
        armed = [armed[0] + "   [local %02d:%02d, UTC%+d]" % (divmod(lm, 60) + (offset_s // 3600,)) if lm is not None else armed[0]]
    add("armed inside 02:00-03:30 local by the window rule (not by the 48 h grace)", ok_arm, armed or ["(no 'armed' line in the app log)"])
    seq = [("launcher started", r"event=launcher\.start"), ("old wall started", r"event=app\.started trial=0"), ("old wall asked for the update", r"event=app\.apply_update"),
           ("launcher applies it (armed marker accepted)", r"event=update\.staged version=%s armed=1" % re.escape(new)),
           ("new wall started on trial", r"event=app\.started trial=1"), ("trial confirmed healthy: update confirmed", r"event=update\.confirmed version=%s" % re.escape(new)),
           ("trial confirmed healthy: trial.confirmed", r"event=trial\.confirmed")]
    pos, picked, ok_seq = 0, [], True
    for label, rx in seq:
        i = find(ll, rx, pos)
        if i < 0:
            ok_seq = False
            picked.append("(missing: %s)" % label)
            continue
        picked.append(ll[i])
        pos = i + 1
    add("launcher: start, apply, trial, healthy, in this order", ok_seq, picked)
    refused = launcher_failed_steps(ll)
    add("launcher: no rollback, rejection or failed step", not refused, refused or ["(none)"])
    add("installed version is now %s (app\\.mithnah-tree)" % new, tree_ver == new, ["version %s" % tree_ver])
    add("config.json unchanged by the update (sha256 before == after)", bool(config_before) and config_before == config_after, ["before %s" % config_before, "after  %s" % config_after])
    return out


# ---------------------------------------------------------------------------------------------------------------- commands

def _out(args):
    os.makedirs(args.out, exist_ok=True)
    return args.out


def _write_outputs(d):
    path = os.environ.get("GITHUB_OUTPUT")
    if path:
        with open(path, "a", encoding="utf-8") as f:
            for k, v in d.items():
                f.write("%s=%s\n" % (k, str(v).replace("\n", " ")))


def write_summary(text):
    """Appends to the job's step summary ($GITHUB_STEP_SUMMARY) when there is one."""
    path = os.environ.get("GITHUB_STEP_SUMMARY")
    if path:
        with open(path, "a", encoding="utf-8") as f:
            f.write(text.rstrip("\n") + "\n\n")


def _load(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def cmd_zone_check(args):
    why = zone_problem(_load(args.profile))
    print(why or "zone ok: UTC%+d, profile zone Asia/Riyadh" % (local_offset() // 3600))
    return 1 if why else 0


def _read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def cmd_marker_names(args):
    """Prints the job's marker names, one per line, for the Plan step's lookup; nothing at all when the job has no base (nothing to look up)."""
    try:
        names = names_for(_load(args.releases), args.latest, args.base)
    except (OSError, ValueError) as e:
        raise SystemExit("marker names: %s" % e)
    if names:
        print("\n".join(n for n, _k in names))
    return 0


def cmd_marker_runs(args):
    """Prints the run ids whose actions/runs/<id> the workflow must save for the marker decision, one per line."""
    try:
        names = names_for(_load(args.releases), args.latest, args.base)
        ids = candidate_run_ids([_read(a) for a in args.artifacts or []], names, _load(args.repo_json), datetime.datetime.now(datetime.timezone.utc))
    except (OSError, ValueError) as e:
        raise SystemExit("marker lookup: %s" % e)
    if ids:             # nothing at all when there is no candidate (not an empty line)
        print("\n".join(str(i) for i in ids))
    return 0


def markers_from_files(args, now_utc):
    """(ok, failed) of the job from the saved API answers; (0, 0) without any listing only when the job has no marker name (no vX.Y.Z latest, or no base:
    the plan is neutral then). Raises SystemExit on any doubt, and on listings given where Python finds no name (a skipped lookup is never "no marker")."""
    try:
        names = names_for(_load(args.releases), args.latest, args.base)
    except (OSError, ValueError) as e:
        raise SystemExit("marker lookup: %s" % e)
    if not names:
        if args.artifacts:
            raise SystemExit("marker lookup: %d listings given but the %s job of %s has no base and no marker name" % (len(args.artifacts), args.base, args.latest or "-"))
        return 0, 0
    if not args.artifacts or not args.repo_json or not args.workflow_json or not args.runs_dir:
        raise SystemExit("marker lookup: the saved artifact listings, repository, workflow and runs are required for %s" % _label(names))
    try:
        texts = [_read(a) for a in args.artifacts]
        repo = _load(args.repo_json)
        runs = {}
        for rid in candidate_run_ids(texts, names, repo, now_utc):
            path = os.path.join(args.runs_dir, "%d.json" % rid)
            if os.path.isfile(path):
                runs[rid] = _load(path)
        return count_markers(texts, runs, repo, _load(args.workflow_json), names, now_utc)
    except (OSError, ValueError) as e:
        raise SystemExit("marker lookup: %s" % e)


def cmd_plan(args):
    now = datetime.datetime.now()
    now_utc = datetime.datetime.now(datetime.timezone.utc)
    ok, failed = markers_from_files(args, now_utc)
    print("trusted markers of %s, %s job: ok %d, failed %d" % (args.latest or "-", args.base, ok, failed))
    p = plan(_load(args.releases), args.latest, ok, failed, args.force, now.hour * 60 + now.minute, args.repo, now_utc=now_utc, event=args.event, base=args.base)
    out = _out(args)
    with open(os.path.join(out, "plan.json"), "w", encoding="utf-8") as f:
        json.dump(p, f, indent=1)
    print("plan: %s - %s" % (p["action"], p["reason"]))
    if p["action"] == "neutral":      # every neutral end says so in the step summary: nothing else runs after the plan
        write_summary("## Rehearsal of the online update (%s job): %s\n\n%s\n\nLatest published release: %s. Nothing was installed or started." % (
            p["job"], "needs attention" if p["attention"] else "nothing to do tonight", p["reason"], p["tag"] or "none"))
        if p["attention"]:
            print("::warning title=rehearsal needs attention::%s" % p["reason"])
    _write_outputs({"action": p["action"], "tag": p["tag"], "base": p["prev_tag"], "job": p["job"], "expect": p["expect"], "reason": p["reason"],
                    "prev_version": p["prev_version"], "version": p["version"], "attention": str(p["attention"]).lower()})
    return 0


def cmd_install(args):
    p = _load(args.plan)
    out = _out(args)
    inst, _data = default_dirs()
    dest = os.path.join(out, p["installer_name"])
    hops = []
    status, _h, _ = get(p["installer_url"], dest=dest, hops=hops)
    ev = ["downloaded %s from %s" % (p["installer_name"], redact(p["installer_url"])), format_hops(hops)]
    if status != 200 or os.path.getsize(dest) != p["installer_size"]:
        raise SystemExit("installer download: status %d, %d bytes, the release says %d" % (status, os.path.getsize(dest), p["installer_size"]))
    got = sha(dest)
    want = None
    if p["installer_digest"].startswith("sha256:"):
        want = ("the release asset digest", p["installer_digest"][7:])
    elif p["sums_url"]:
        _s, _hd, body = get(p["sums_url"], hops=[])
        for line in body.decode("utf-8", "replace").splitlines():
            parts = line.split()
            if len(parts) == 2 and parts[1].lstrip("*") == p["installer_name"]:
                want = ("SHA256SUMS of %s" % p["prev_tag"], parts[0])
    if not want:
        raise SystemExit("no hash to compare the installer with (neither an asset digest nor a SHA256SUMS line)")
    ev.append("sha256 %s, %s says %s" % (got, want[0], want[1]))
    if got != want[1].lower():
        raise SystemExit("installer hash %s differs from %s %s" % (got, want[0], want[1]))
    r = subprocess.run([os.path.abspath(dest), "/S"], timeout=600)
    ev.append("%s /S exited %d" % (p["installer_name"], r.returncode))
    v = tree_version(inst)
    ev.append("installed in %s, app\\.mithnah-tree version %s" % (inst, v))
    with open(os.path.join(out, "install.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(ev) + "\n")
    print("\n".join(ev))
    if r.returncode != 0 or v != p["prev_version"] or not os.path.isfile(os.path.join(inst, "launcher.exe")):
        raise SystemExit("the previous release did not install (exit %d, version %s, wanted %s)" % (r.returncode, v, p["prev_version"]))
    return 0


def cmd_seed(args):
    import install_info
    out = _out(args)
    inst, data = default_dirs()
    profile = _load(args.profile)
    why = zone_problem(profile)
    if why:
        raise SystemExit(why)
    cfg = config_from_profile(profile)
    os.makedirs(data, exist_ok=True)
    path = os.path.join(data, "config.json")
    with open(path, "w", encoding="utf-8") as f:
        json.dump(cfg, f, ensure_ascii=False, indent=1)
    install_info.set_firewall(inst, "ok")
    h = sha(path)
    with open(os.path.join(out, "config.sha256.before"), "w") as f:
        f.write(h)
    left = sorted(n for n in os.listdir(data))
    print("seeded %s (sha256 %s, profile %s: %s, %s, %s); firewall=ok; data folder now holds %s" % (path, h, profile["id"], profile["place"]["nameAr"], profile["zone"], profile["method"], left))
    return 0


def cmd_prepare(args):
    p = _load(args.plan)
    out = _out(args)
    inst, _data = default_dirs()
    hops = []
    status, _h, body = get(args.feed_url, hops=hops)
    status2, _h2, sig = get(args.feed_url + ".sig", hops=hops)
    if status != 200 or status2 != 200 or len(sig) != 64:
        raise SystemExit("feed fetch: latest.json %d, latest.json.sig %d (%d bytes)" % (status, status2, len(sig or b"")))
    verdict = verify_feed(body, sig, parse_pubkeys(args.pubkey))
    feed = json.loads(body.decode("utf-8"))
    if feed["version"] != p["version"]:
        raise SystemExit("the feed offers %s but the latest release is %s: the feed and the release disagree" % (feed["version"], p["version"]))
    pkg, name = pick_package(feed, p["prev_version"])
    if pkg.get("kind") != p.get("expect"):       # Plan 5: the wall on this base would take another kind than the job rehearses -> before the wall (ruling 271)
        why = ("the feed offers the %s package %s to the installed %s, but the %s job expects the %s package: not a rehearsal of this job" %
               (pkg.get("kind"), name, p["prev_version"], p.get("job"), p.get("expect")))
        with open(os.path.join(out, "prepare.txt"), "w", encoding="utf-8") as f:
            f.write("feed %s: latest.json %d bytes; %s\n%s\n%s\n" % (redact(args.feed_url), len(body), verdict, format_hops(hops), why))
        raise SystemExit(why)
    part = os.path.join(inst, "update", "downloads", name + ".part")
    rhops = []
    n = write_prefix(pkg["url"], int(pkg["size"]), part, rhops)
    phops = []
    sent_range, got = probe_range(pkg["url"], n, int(pkg["size"]), phops)
    with open(os.path.join(out, "feed.json"), "wb") as f:
        f.write(body)
    with open(os.path.join(out, "package.json"), "w", encoding="utf-8") as f:
        json.dump({"package": pkg, "name": name, "prefix": n}, f, indent=1)
    ev = ["feed %s: latest.json %d bytes, latest.json.sig 64 bytes; %s" % (redact(args.feed_url), len(body), verdict), format_hops(hops),
          "the app will take the %s package %s (%d bytes, sha512 %s...)" % (pkg["kind"], name, pkg["size"], pkg["sha512"][:16]),
          "range request bytes=0-%d to the real asset URL:" % (n - 1), format_hops(rhops), "placed %d of %d bytes as %s" % (n, pkg["size"], part),
          "resume probe in the wall's own form, at the size of the placed prefix: sent \"Range: %s\", answered 206 with Content-Range bytes %d-%d/%d; read %d bytes "
          "and closed:" % (sent_range, n, int(pkg["size"]) - 1, int(pkg["size"]), got), format_hops(phops)]
    with open(os.path.join(out, "prepare.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(ev) + "\n")
    print("\n".join(ev))
    return 0


def _stop_launcher(proc):
    import ctypes
    h = ctypes.windll.kernel32.OpenEventW(0x2, False, "Local\\MithnahLauncher.Stop")
    if h:
        ctypes.windll.kernel32.SetEvent(h)
        ctypes.windll.kernel32.CloseHandle(h)
    try:
        return proc.wait(timeout=60)
    except subprocess.TimeoutExpired:
        proc.kill()
        return None


def command_lines(names=("launcher.exe", "mithnah.exe")):
    """The live command lines of the running processes of the shipped exes (Windows, Win32_Process), as [(name, pid, command line)]: shows that no switch was passed.
    Empty when they cannot be read (evidence only, never a verdict)."""
    try:
        ps = ("Get-CimInstance Win32_Process | Where-Object { %s } | ForEach-Object { '{0}|{1}|{2}' -f $_.Name, $_.ProcessId, $_.CommandLine }" %
              " -or ".join("$_.Name -eq '%s'" % n for n in names))
        r = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", ps], capture_output=True, timeout=60)
    except (OSError, subprocess.SubprocessError):
        return []
    out = []
    for line in r.stdout.decode("utf-8", "replace").splitlines():
        parts = line.strip().split("|", 2)
        if len(parts) == 3:
            out.append((parts[0], parts[1], parts[2]))
    return out


def next_deadline(now):
    d = now.replace(hour=3, minute=30, second=0, microsecond=0)
    return d if now < d else d + datetime.timedelta(days=1)


class PartWatcher(threading.Thread):
    """Samples update\\downloads every 20 ms and keeps each change of a .part size: the only evidence of the resume the shipped exe gives (it logs none)."""
    def __init__(self, folder):
        super().__init__(daemon=True)
        self.folder, self.samples, self.stop_ev, self.t0 = folder, [], threading.Event(), time.monotonic()

    def run(self):
        last = {}
        while not self.stop_ev.is_set():
            try:
                for n in os.listdir(self.folder):
                    if n.endswith(".part"):
                        s = os.path.getsize(os.path.join(self.folder, n))
                        if last.get(n) != s:
                            last[n] = s
                            self.samples.append((round(time.monotonic() - self.t0, 3), n, s))
                    elif n.endswith(".mup") and n + ".part" in last and last.get(n + ".part") != -1:
                        last[n + ".part"] = -1
                        self.samples.append((round(time.monotonic() - self.t0, 3), n + ".part", -1))   # renamed to the final name
            except OSError:
                pass
            time.sleep(0.02)

    def _mine(self, part_name):
        """The samples of the file the prefix was placed in (a base-mismatch fallback downloads <ver>-full.mup.part from zero: that is not a restart of the resume)."""
        return [s for s in self.samples if part_name is None or s[1] == part_name]

    def shrank(self, prefix, part_name=None):
        """True when a sampled .part size fell below the placed prefix: the download restarted from zero instead of resuming. part_name: only that file."""
        return any(0 <= s[2] < prefix for s in self._mine(part_name))

    def summary(self, prefix, part_name=None):
        mine = self._mine(part_name)
        part = [s for s in mine if s[2] >= 0]
        if not part:
            return "no .part sample%s: the download finished between two samples or never started" % (" of %s" % part_name if part_name else "")
        first, low, high = part[0][2], min(s[2] for s in part), max(s[2] for s in part)
        done = any(s[2] == -1 for s in mine)
        txt = "%sfirst .part size seen %d (placed %d), smallest %d, largest %d, %d changes, completed by rename: %s" % (part_name + ": " if part_name else "", first, prefix, low, high, len(part), done)
        others = sorted({s[1] for s in self.samples} - {s[1] for s in mine})
        if others:
            txt += "; other .part files seen and not judged here: %s" % ", ".join(others)
        if self.shrank(prefix, part_name):
            txt += "; the file SHRANK below the prefix: the download restarted from zero (the offset was not used)"
        else:
            txt += "; it never shrank below the prefix: consistent with a resume from the offset (the exe logs no resume line, so this is the evidence there is)"
        return txt


def resume_check(watcher, prefix, part_name=None):
    """The resume as a check of the verdict (ruling 277): the placed .part falling below the placed prefix means the download restarted from zero."""
    return ("resume: %s never shrank below the placed prefix of %d bytes" % (part_name or "the .part", prefix), not watcher.shrank(prefix, part_name), [watcher.summary(prefix, part_name)])


def hash_check(folder, name, entry):
    """(ok, line): the file `name` in `folder` against the sha512 of its feed entry."""
    path = os.path.join(folder, name)
    if not os.path.isfile(path):
        return False, "%s is not in update\\downloads any more" % name
    got = sha(path, "sha512")
    ok = got == entry["sha512"]
    return ok, "%s: sha512 %s... %s the feed's %s..." % (name, got[:16], "==" if ok else "!=", entry["sha512"][:16])


def final_checks(evaluated, pkg_ok, pkg_line, watcher, prefix, part_name=None, full_ok=None, full_line=None):
    """Every check of the verdict, in the order of the evidence: the log checks, the package hash second, the resume last.
    part_name: the .part the prefix was placed in (the resume is judged on that file only). full_ok / full_line: the hash of <ver>-full.mup against the feed's
    full entry; used when the delta fell back to full (a FINDING, or the previous job's failure): the full package is the one that was staged and applied,
    the delta is only quoted."""
    checks = list(evaluated)
    if fell_back(checks):
        checks.insert(1, ("the staged FULL package in update\\downloads has the sha512 of the signed feed (the expected delta was refused as wrong_base and is not judged)", bool(full_ok),
                          [full_line or "(the full package was not hashed)", "expected delta, quoted only: " + (pkg_line or "(not staged)")]))
    else:
        checks.insert(1, ("the package file in update\\downloads has the sha512 of the signed feed", pkg_ok, [pkg_line or "(not staged)"]))
    checks.append(resume_check(watcher, prefix, part_name))
    return checks


def passed(checks, failure):
    return all(c[1] for c in checks) and not failure


def cmd_run(args):
    p = _load(args.plan)
    out = _out(args)
    inst, data = default_dirs()
    old, new = p["prev_version"], p["version"]
    pk = _load(os.path.join(out, "package.json"))
    downloads = os.path.join(inst, "update", "downloads")
    logs = os.path.join(data, "logs")
    cfg_path = os.path.join(data, "config.json")
    before = read_text(os.path.join(out, "config.sha256.before")).strip()
    started = datetime.datetime.now()
    deadline = next_deadline(started)
    watcher = PartWatcher(downloads)
    watcher.start()
    proc = subprocess.Popen([os.path.join(inst, "launcher.exe")], cwd=inst, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)     # NO flags: the shipped launcher, as a user starts it
    notes, pkg_ok, pkg_line, failure = [], None, "", ""
    full_ok, full_line = None, ""
    part_name = pk["name"] + ".part"
    staged_at = armed_at = None
    cmdlines = []

    def logs_text():
        names = sorted(n for n in os.listdir(logs) if n.endswith(".log") or ".log." in n) if os.path.isdir(logs) else []
        return "\n".join(read_text(os.path.join(logs, n)) for n in names)

    def launcher_text():
        return read_text(os.path.join(inst, "update", "launcher.log"))

    try:
        stage_by = time.monotonic() + STAGE_WAIT_S
        while time.monotonic() < stage_by:
            if re.search(staged_rx(old, new), logs_text()):           # either kind: a wrong_base fallback to the full package is observed, not timed out
                staged_at = datetime.datetime.now()
                break
            if re.search(r"event=update\.check .*result=(failed|refused)", logs_text()):
                failure = "the first feed check failed"
                break
            if proc.poll() is not None:
                failure = "the launcher ended with code %s before the update was staged" % proc.returncode
                break
            time.sleep(1)
        if not failure and not staged_at:
            failure = "no 'result=staged' within %d min of the start" % (STAGE_WAIT_S // 60)
        if staged_at:
            pkg_ok, pkg_line = hash_check(downloads, pk["name"], pk["package"])
            if pk["package"]["kind"] == "delta":      # a base-mismatch fallback stages the full package: hash that one too (judged only after a fallback)
                try:
                    full = next(x for x in _load(os.path.join(out, "feed.json"))["packages"] if x.get("kind") == "full")
                    full_ok, full_line = hash_check(downloads, "%s-full.mup" % new, full)
                except (OSError, ValueError, StopIteration, KeyError):
                    full_ok, full_line = False, "the feed's full package entry could not be read from feed.json"
            watcher.stop_ev.set()
            cmdlines = command_lines()
            print("staged at %s; the wall idles until its window (deadline for 'armed': %s)" % (staged_at.strftime("%H:%M:%S"), deadline.strftime("%Y-%m-%d %H:%M")), flush=True)
            next_note = time.monotonic()
            while datetime.datetime.now() < deadline and not failure:
                if re.search(r"armed %s \(" % re.escape(new), logs_text()):
                    armed_at = datetime.datetime.now()
                    break
                if proc.poll() is not None:
                    failure = "the launcher ended with code %s while waiting for the window" % proc.returncode
                    break
                if time.monotonic() >= next_note:
                    next_note = time.monotonic() + 600
                    print("%s waiting for the window" % datetime.datetime.now().strftime("%H:%M"), flush=True)
                time.sleep(5)
            if not failure and not armed_at:
                failure = "no 'armed' line by %s (the window closes at 03:30): FAILURE, not retried" % deadline.strftime("%H:%M")
        if armed_at:
            by = time.monotonic() + APPLY_WAIT_S
            while time.monotonic() < by and not re.search(r"event=trial\.confirmed", launcher_text()):
                time.sleep(2)
    finally:
        watcher.stop_ev.set()
        code = _stop_launcher(proc) if proc.poll() is None else proc.returncode
        notes.append("launcher stopped with code %s" % code)
        os.makedirs(os.path.join(out, "logs"), exist_ok=True)
        for src, name in ((os.path.join(inst, "update", "launcher.log"), "launcher.log"), (os.path.join(inst, "update", "launcher.log.1"), "launcher.log.1"),
                          (os.path.join(inst, "update", "last-result.txt"), "last-result.txt"), (os.path.join(inst, "app", ".mithnah-tree"), "tree-manifest-head.txt")):
            t = read_text(src)
            if t:
                with open(os.path.join(out, "logs", name), "w", encoding="utf-8") as f:
                    f.write(t[:20000] if name.startswith("tree") else t)
        with open(os.path.join(out, "logs", "app.log"), "w", encoding="utf-8") as f:
            f.write(logs_text())
    after = sha(cfg_path) if os.path.isfile(cfg_path) else ""
    app_text = logs_text()
    checks = final_checks(evaluate(launcher_text(), app_text, old, new, tree_version(inst), before, after, expected_kind=pk["package"]["kind"],
                                   wrong_base_fallback=fallback_rule(p)), pkg_ok, pkg_line, watcher, pk["prefix"], part_name, full_ok, full_line)
    for f in findings_of(checks):
        print("::warning title=rehearsal finding::%s" % f[len(FINDING_PREFIX):])
    write_evidence(out, p, checks, failure, watcher.summary(pk["prefix"], part_name), notes, started, staged_at, armed_at, cmdlines, pk=pk,
                   staged_line=staged_line_of(app_text, old, new))
    ok = passed(checks, failure)
    with open(os.path.join(out, "result.json"), "w", encoding="utf-8") as f:
        json.dump({"pass": ok, "failure": failure, "findings": findings_of(checks), "checks": [[n, o] for n, o, _ in checks]}, f, indent=1)
    print(open(os.path.join(out, "evidence.md"), encoding="utf-8").read())
    return 0 if ok else 1


def package_applied(checks, pk, staged_line):
    """(the kind for the heading, [lines of the section "Package applied"]): package.json (what prepare placed, the kind the job expects) next to the staged
    line's package= field (what the app staged and the launcher applied)."""
    pkg = (pk or {}).get("package") or {}
    exp = pkg.get("kind")
    m = re.search(r"\bpackage=(\w+)", staged_line or "")
    got = m.group(1) if m else None
    if not staged_line:
        head, says = "%s package (expected; nothing was staged)" % (exp or "unknown"), "nothing was staged: no package applied (the %s package was expected)" % (exp or "unknown")
    elif got and got == exp:
        head, says = "%s package" % got, "%s package applied" % got
    elif exp == "delta" and got == "full" and fell_back(checks):
        head, says = "full package", "full package applied (expected delta, refused as wrong_base)"
    else:
        head, says = "%s package" % (got or "unknown"), "%s package applied (expected %s)" % (got or "an unnamed", exp or "unknown")
    if pkg:
        quote = "package.json: name %s, kind %s, base %s, size %s, sha512 %s..." % (pk.get("name"), exp, pkg.get("baseVersion") or "-", pkg.get("size"),
                                                                                    str(pkg.get("sha512", ""))[:16])
    else:
        quote = "package.json: (not read)"
    return head, [says, "```", quote, "staged line: %s" % (staged_line or "(none)"), "staged line's package= field: %s" % (got or "(none)"), "```"]


def write_evidence(out, p, checks, failure, resume, notes, started, staged_at, armed_at, cmdlines=(), pk=None, staged_line=""):
    head, section = package_applied(checks, pk, staged_line)
    L = ["# Rehearsal: %s from %s by the %s" % (p.get("tag", "") or "?", p.get("prev_tag", "") or "?", head), "",
         "Started %s local (Arab Standard Time); staged %s; armed %s. Job: %s." % (
             started.strftime("%Y-%m-%d %H:%M:%S"), staged_at.strftime("%H:%M:%S") if staged_at else "never", armed_at.strftime("%H:%M:%S") if armed_at else "never",
             p.get("job") or "-"),
         "", "## Package applied"] + section
    if failure:
        L += ["", "**FAILURE: %s**" % failure]
    for f in findings_of(checks):       # a passing run the director must still read (ruling 368); the artifact marker stays ok/failed
        L += ["", "> **FINDING (the run still PASSES): %s**" % f[len(FINDING_PREFIX):]]
    for n, ok, lines in checks:
        L += ["", "## %s: %s" % ("FINDING" if n.startswith(FINDING_PREFIX) else "PASS" if ok else "FAIL", n), "```"] + lines + ["```"]
    if cmdlines:        # the claim "no switch is passed" is made only when the command lines were actually read
        L += ["", "## Command lines of the running shipped exes (no switch is passed)", "```"] + ["%s (pid %s): %s" % c for c in cmdlines] + ["```"]
    else:
        L += ["", "## Command lines of the running shipped exes", "```", "(not readable) - nothing is claimed about the switches", "```"]
    L += ["", "## Resume (what is and is not shown)", "```", resume, "```",
          "Not shown: a mid-download cut (ruling 262), and the \"install now\" button on the real feed (ruling 263). The silent wait before 'armed' is known (1.0.2)."]
    for sec, name in (("Installer download and install", "install.txt"), ("Feed and range request", "prepare.txt")):
        t = read_text(os.path.join(out, name))
        if t:
            L += ["", "## " + sec, "```", t.rstrip(), "```"]
    L += ["", "\n".join(notes)]
    with open(os.path.join(out, "evidence.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(L) + "\n")


def finish_outcome(job_status, action, result_pass, wall_outcome):
    """ok only for a run whose wall step ran, whose job succeeded and whose verdict passed; else failed (the marker name, when the wall ran)."""
    return "ok" if job_status == "success" and action == "rehearse" and wall_outcome in WALL_RAN and result_pass is True else "failed"


def cmd_finish(args):
    out = _out(args)
    p = _load(args.plan) if os.path.isfile(args.plan) else {"action": "neutral", "reason": "no plan"}
    res = os.path.join(out, "result.json")
    result_pass = _load(res).get("pass") if os.path.isfile(res) else None
    outcome = finish_outcome(args.job_status, p.get("action"), result_pass, args.wall_outcome)
    ok = outcome == "ok"
    ev = os.path.join(out, "evidence.md")
    if p.get("action") == "rehearse" and args.wall_outcome not in WALL_RAN:       # ruling 271: not a rehearsal, no marker, the next night tries again
        L = ["# Rehearsal of the online update %s from %s: failed before the wall, not a rehearsal" % (p.get("tag", ""), p.get("prev_tag", "")), "",
             "%s. The wall step did not start (outcome %r, job status %s): no marker is written and the next night tries again. The logs are the artifact "
             "prewall-%s-from-%s-%s-%s." % (p.get("reason"), args.wall_outcome, args.job_status, p.get("tag", ""), p.get("prev_tag", ""),
                                          os.environ.get("GITHUB_RUN_ID", "<run id>"), os.environ.get("GITHUB_RUN_ATTEMPT", "<attempt>"))]
        for sec, name in (("Installer download and install", "install.txt"), ("Feed and range request", "prepare.txt")):
            t = read_text(os.path.join(out, name))
            if t:
                L += ["", "## " + sec, "```", t.rstrip(), "```"]
        with open(ev, "w", encoding="utf-8") as f:
            f.write("\n".join(L) + "\n")
        print("::error title=failed before the wall::%s: not a rehearsal, the next night tries again" % p.get("tag", ""))
    if not os.path.isfile(ev):
        with open(ev, "w", encoding="utf-8") as f:
            f.write("# Rehearsal: %s from %s\n\n%s - %s (job status %s)\n" % (p.get("tag", ""), p.get("prev_tag", ""), p.get("action"), p.get("reason"), args.job_status))
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write(read_text(ev) + "\n")
    _write_outputs({"outcome": outcome})
    print("outcome:", "ok" if ok else "failed")
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    z = sub.add_parser("zone-check")
    z.add_argument("profile")
    pl = sub.add_parser("plan")
    pl.add_argument("--repo", default="")
    pl.add_argument("--releases", required=True)
    pl.add_argument("--latest", default="")
    pl.add_argument("--base", required=True, choices=BASES, help="the job: previous (expects the delta) or two-back (expects the full package)")
    pl.add_argument("--artifacts", action="append", metavar="FILE", help="a saved `gh api --paginate actions/artifacts?name=...`, once per name of marker-names")
    pl.add_argument("--repo-json", help="the saved repos/<R> answer")
    pl.add_argument("--workflow-json", help="the saved actions/workflows/rehearsal.yml answer")
    pl.add_argument("--runs-dir", help="the saved actions/runs/<id> answers, as <id>.json")
    pl.add_argument("--force", action="store_true")
    pl.add_argument("--event", default="", help="GITHUB_EVENT_NAME: only the words of a run that cannot start (ruling 284)")
    pl.add_argument("--out", required=True)
    mn = sub.add_parser("marker-names")
    mn.add_argument("--releases", required=True)
    mn.add_argument("--latest", default="")
    mn.add_argument("--base", required=True, choices=BASES)
    mr = sub.add_parser("marker-runs")
    mr.add_argument("--repo-json", required=True)
    mr.add_argument("--releases", required=True)
    mr.add_argument("--base", required=True, choices=BASES)
    mr.add_argument("--latest", required=True)
    mr.add_argument("--artifacts", action="append", metavar="FILE", required=True)
    for name in ("install", "run"):
        s = sub.add_parser(name)
        s.add_argument("--plan", required=True)
        s.add_argument("--out", required=True)
    sd = sub.add_parser("seed")
    sd.add_argument("--profile", required=True)
    sd.add_argument("--out", required=True)
    pr = sub.add_parser("prepare")
    pr.add_argument("--plan", required=True)
    pr.add_argument("--feed-url", required=True)
    pr.add_argument("--pubkey", action="append", metavar="[LABEL=]HEX")
    pr.add_argument("--out", required=True)
    fi = sub.add_parser("finish")
    fi.add_argument("--plan", required=True)
    fi.add_argument("--out", required=True)
    fi.add_argument("--job-status", required=True)
    fi.add_argument("--wall-outcome", default="", help="steps.wall.outcome: success | failure | cancelled when the wall step started, else skipped or empty")
    args = ap.parse_args(argv)
    return {"zone-check": cmd_zone_check, "plan": cmd_plan, "marker-names": cmd_marker_names, "marker-runs": cmd_marker_runs, "install": cmd_install, "seed": cmd_seed, "prepare": cmd_prepare, "run": cmd_run, "finish": cmd_finish}[args.cmd](args)


if __name__ == "__main__":
    sys.exit(main())
