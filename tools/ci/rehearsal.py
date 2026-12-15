#!/usr/bin/env python3
"""Rehearsal of the online update on the REAL feed (rulings 256-264): the helper of .github/workflows/rehearsal.yml. Standard library only.

  rehearsal.py zone-check <profile.json>                       the runner's zone is the wall's zone (Windows "Arab Standard Time" = Asia/Riyadh, +03:00, no DST)
  rehearsal.py plan --repo R --releases releases.json --latest TAG --done-ok N --done-failed N [--force] [--out DIR]
                                                               what tonight's run does: rehearse | neutral | fail (outputs to $GITHUB_OUTPUT, plan.json); every neutral end
                                                               writes $GITHUB_STEP_SUMMARY
  rehearsal.py install --plan DIR/plan.json --out DIR          download the PREVIOUS published installer from its real URL, check its hash, install it silently
  rehearsal.py seed --profile P --out DIR                      config.json (onboarding completed + the build's profile defaults) and install-info firewall=ok. Nothing else
  rehearsal.py prepare --plan P --feed-url U [--pubkey [LABEL=]HEX]... --out DIR
                                                               fetch + verify the real feed, one range request to the real asset URL (status, headers, redirect
                                                               chain), put a true prefix of the package where the wall resumes it, and one probe of the next 16 bytes
  rehearsal.py run --plan P --out DIR                          start the installed launcher (NO flags), wait for staged / armed (02:00-03:30) / apply / healthy,
                                                               then judge the logs; exit 1 on any failed check
  rehearsal.py finish --plan P --out DIR --job-status S        evidence.md to the step summary, outcome ok|failed for the artifact name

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
SCHEDULE_UTC = (21, 30)             # cron '30 21 * * *' of rehearsal.yml
SEMVER = re.compile(r"^v(\d+)\.(\d+)\.(\d+)$")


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


def previous_night_slot(now_utc):
    """The scheduled slot (21:30 UTC) before the one this run belongs to: the most recent slot at or before `now_utc`, minus one day."""
    slot = now_utc.replace(hour=SCHEDULE_UTC[0], minute=SCHEDULE_UTC[1], second=0, microsecond=0)
    if slot > now_utc:
        slot -= datetime.timedelta(days=1)
    return slot - datetime.timedelta(days=1)


def ready_at(release, names):
    """When the release could first have been rehearsed: the latest of its publication and the upload of the files a device needs."""
    times = [parse_ts(release.get("published_at"))]
    assets = _assets(release)
    for n in names:
        times.append(parse_ts((assets.get(n) or {}).get("created_at")))
    times = [t for t in times if t]
    return max(times) if times else None


def start_problem(local_minutes):
    """None when a run that begins its plan at `local_minutes` (minutes since local midnight) can still arm inside 02:00-03:30 and be judged within the wall
    step's timeout; else the reason. The wall step starts PREP_BUDGET_MIN after the plan, waits at most STAGE_WAIT for the staging, arms at 02:00 at the
    earliest, and the apply takes at most APPLY_WAIT; all of it must fit inside WALL_STEP_TIMEOUT_MIN."""
    m = local_minutes
    if not (m >= START_FROM_MIN or m <= START_UNTIL_MIN):
        late = m < 12 * 60
        return "started at %02d:%02d local: %s (the latest start is %02d:%02d, the earliest %02d:%02d)" % (
            divmod(m, 60) + (("too late tonight" if late else "too early for tonight's window"),) + divmod(START_UNTIL_MIN, 60) + divmod(START_FROM_MIN, 60))
    t = m if m >= START_FROM_MIN else m + 24 * 60             # minutes since the local midnight that began the evening
    begin = t + PREP_BUDGET_MIN                                 # the wall step starts
    armed = max(24 * 60 + WINDOW_START_MIN, begin + STAGE_WAIT_S // 60)       # the latest the wall can arm: staging done, window open
    if armed >= 24 * 60 + WINDOW_END_MIN:
        return "started at %02d:%02d local: too late tonight, the wall could not arm before the window closes at 03:30" % divmod(m, 60)
    if armed + APPLY_WAIT_S // 60 > t + WALL_STEP_TIMEOUT_MIN:         # the wall step may start as early as the plan itself: the shortest time it has
        return "started at %02d:%02d local: too late tonight, the wall step's %d min timeout would end before the apply is judged" % (divmod(m, 60) + (WALL_STEP_TIMEOUT_MIN,))
    return None


def plan(releases, latest_tag, done_ok=0, done_failed=0, force=False, local_minutes=None, repo="", now_utc=None):
    """Decide tonight's run. `releases`: the GitHub API list. Returns a dict with `action` (rehearse | neutral | fail) and `reason`; never raises.
    `attention` is true on a neutral end that the owner must look at: no marker for a release that was ready before the previous night (never rerun silently:
    a marker that expired after 90 days must not repeat a failed rehearsal), only when `now_utc` is given."""
    p = {"action": "neutral", "reason": "", "tag": latest_tag or "", "version": "", "prev_tag": "", "prev_version": "", "installer_name": "", "installer_url": "",
         "installer_size": 0, "installer_digest": "", "sums_url": "", "marker": "", "attention": False}
    latest = next((r for r in releases if r.get("tag_name") == latest_tag and _published(r)), None)
    if not latest or not semver(latest_tag):
        p["reason"] = "no published release with a vX.Y.Z tag"
        return p
    v = latest_tag[1:]
    p["version"] = v
    p["marker"] = "rehearsal-%s" % latest_tag
    assets = _assets(latest)
    if "Mithnah-%s-setup.exe" % v not in assets:
        p["reason"] = "the latest release %s has no Mithnah-%s-setup.exe: it is not a release of the rebuild (the v0.x releases are Electron)" % (latest_tag, v)
        return p
    missing = [n for n in ("latest.json", "latest.json.sig", "Mithnah-%s-full.mup" % v) if n not in assets]
    if missing:
        p["action"] = "fail"
        p["reason"] = "release %s is published without %s: a device cannot update from it (ruling 253)" % (latest_tag, ", ".join(missing))
        return p
    if (done_ok or done_failed) and not force:
        p["reason"] = "%s was already rehearsed (%s): a failed rehearsal is never retried by itself, run it by hand with force" % (latest_tag, "ok" if done_ok else "failed")
        return p
    cands = []
    for r in releases:
        t = r.get("tag_name")
        s = semver(t)
        if not s or not _published(r) or s >= semver(latest_tag):
            continue
        if "Mithnah-%s-setup.exe" % t[1:] in _assets(r):
            cands.append((s, r))
    if not cands:
        p["reason"] = "no usable previous published release (an installer of the rebuild older than %s): nothing to update from" % latest_tag
        return p
    cands.sort(key=lambda c: c[0])
    prev = cands[-1][1]
    pv = prev["tag_name"][1:]
    inst = _assets(prev)["Mithnah-%s-setup.exe" % pv]
    if now_utc is not None and not force and not (done_ok or done_failed):
        ready = ready_at(latest, ("latest.json", "latest.json.sig", "Mithnah-%s-full.mup" % v))
        if ready and ready < previous_night_slot(now_utc):
            p["attention"] = True
            p["reason"] = ("needs attention: %s has no rehearsal marker although it was ready on %s UTC, before the previous night's run (a marker lives 90 days: an expired "
                           "one must not repeat a failed rehearsal). Not rerun by itself: start the workflow by hand with force when a rehearsal is wanted" %
                           (latest_tag, ready.strftime("%Y-%m-%d %H:%M")))
            return p
    if local_minutes is not None:
        why = start_problem(local_minutes)
        if why:
            p["reason"] = why
            return p
    p.update(action="rehearse", reason="%s over %s" % (latest_tag, prev["tag_name"]), prev_tag=prev["tag_name"], prev_version=pv, installer_name=inst["name"],
             installer_url=inst.get("browser_download_url", ""), installer_size=int(inst.get("size") or 0), installer_digest=inst.get("digest") or "",
             sums_url=(_assets(prev).get("SHA256SUMS") or {}).get("browser_download_url", ""))
    return p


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


def get(url, headers=None, dest=None, hops=None, max_redirects=6, timeout=120):
    """GET following redirects by hand so every hop is recorded: (status, headers, body bytes or None when written to `dest`). Sends no credentials."""
    opener = urllib.request.build_opener(_NoRedirect)
    for _ in range(max_redirects + 1):
        req = urllib.request.Request(url, headers=dict({"User-Agent": "mithnah-rehearsal"}, **(headers or {})))
        try:
            resp = opener.open(req, timeout=timeout)
            status, hdrs, stream = resp.status, resp.headers, resp
        except urllib.error.HTTPError as e:
            status, hdrs, stream = e.code, e.headers, e
        if hops is not None:
            hops.append({"url": redact(url), "status": status, "headers": _pick(hdrs)})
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
            return status, hdrs, stream.read()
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
        lines.append("%d. %d %s%s" % (i, h["status"], h["url"], ("  [" + hd + "]") if hd else ""))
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
    """The resume as the wall asks for it: Range: bytes=<start>-<start+length-1> on the real asset URL (the wall sends bytes=<offset>-, core/update/wininet_http_client.cpp:48).
    Must answer 206 with the matching Content-Range and exactly those bytes. Returns the number of bytes got."""
    end = min(start + length - 1, size - 1)
    if start > end:
        raise ValueError("no byte left to probe at offset %d of %d" % (start, size))
    status, hdrs, body = get(url, {"Range": "bytes=%d-%d" % (start, end)}, hops=hops)
    cr = hdrs.get("Content-Range") or ""
    if status != 206:
        raise ValueError("the resume probe bytes=%d-%d answered %d, not 206: the wall could not resume this download" % (start, end, status))
    if not re.match(r"^bytes %d-%d/%d$" % (start, end, size), cr):
        raise ValueError("Content-Range %r does not match bytes %d-%d/%d" % (cr, start, end, size))
    if len(body) != end - start + 1:
        raise ValueError("got %d bytes for a probe of %d" % (len(body), end - start + 1))
    return len(body)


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


def evaluate(launcher_text, app_text, old, new, tree_ver, config_before, config_after, offset_s=RIYADH_OFFSET_S):
    """[(name, ok, [quoted lines])] - every claim the rehearsal makes, with the log lines that carry it."""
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
    st = [l for l in chk if re.search(r"installed=%s offered=%s result=staged" % (re.escape(old), re.escape(new)), l)]
    add("feed fetched, signature accepted, package downloaded, hash and signature accepted: update.check result=staged for %s -> %s" % (old, new), bool(st),
        st or (chk[-3:] or ["(no event=update.check line in the app log)"]))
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
    refused = [l for l in ll if re.search(r"event=update\.(rollback|rejected)|event=(confirm|prepare|swap|build)\.failed|event=app\.start_failed", l)]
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


def cmd_plan(args):
    now = datetime.datetime.now()
    p = plan(_load(args.releases), args.latest, args.done_ok, args.done_failed, args.force, now.hour * 60 + now.minute, args.repo,
             now_utc=datetime.datetime.now(datetime.timezone.utc))
    out = _out(args)
    with open(os.path.join(out, "plan.json"), "w", encoding="utf-8") as f:
        json.dump(p, f, indent=1)
    print("plan: %s - %s" % (p["action"], p["reason"]))
    if p["action"] == "neutral":      # every neutral end says so in the step summary: nothing else runs after the plan
        write_summary("## Rehearsal of the online update: %s\n\n%s\n\nLatest published release: %s. Nothing was installed or started." % (
            "needs attention" if p["attention"] else "nothing to do tonight", p["reason"], p["tag"] or "none"))
        if p["attention"]:
            print("::warning title=rehearsal needs attention::%s" % p["reason"])
    _write_outputs({"action": p["action"], "tag": p["tag"], "reason": p["reason"], "prev_version": p["prev_version"], "version": p["version"], "attention": str(p["attention"]).lower()})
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
    part = os.path.join(inst, "update", "downloads", name + ".part")
    rhops = []
    n = write_prefix(pkg["url"], int(pkg["size"]), part, rhops)
    phops = []
    got = probe_range(pkg["url"], n, int(pkg["size"]), phops)
    with open(os.path.join(out, "feed.json"), "wb") as f:
        f.write(body)
    with open(os.path.join(out, "package.json"), "w", encoding="utf-8") as f:
        json.dump({"package": pkg, "name": name, "prefix": n}, f, indent=1)
    ev = ["feed %s: latest.json %d bytes, latest.json.sig 64 bytes; %s" % (redact(args.feed_url), len(body), verdict), format_hops(hops),
          "the app will take the %s package %s (%d bytes, sha512 %s...)" % (pkg["kind"], name, pkg["size"], pkg["sha512"][:16]),
          "range request bytes=0-%d to the real asset URL:" % (n - 1), format_hops(rhops), "placed %d of %d bytes as %s" % (n, pkg["size"], part),
          "resume probe, the offset of the placed prefix (the wall sends bytes=%d-): Range: bytes=%d-%d answered with %d bytes:" % (n, n, n + got - 1, got), format_hops(phops)]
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

    def shrank(self, prefix):
        """True when a sampled .part size fell below the placed prefix: the download restarted from zero instead of resuming."""
        return any(0 <= s[2] < prefix for s in self.samples)

    def summary(self, prefix):
        part = [s for s in self.samples if s[2] >= 0]
        if not part:
            return "no .part sample: the download finished between two samples or never started"
        first, low, high = part[0][2], min(s[2] for s in part), max(s[2] for s in part)
        done = any(s[2] == -1 for s in self.samples)
        txt = "first .part size seen %d (placed %d), smallest %d, largest %d, %d changes, completed by rename: %s" % (first, prefix, low, high, len(part), done)
        if self.shrank(prefix):
            txt += "; the file SHRANK below the prefix: the download restarted from zero (the offset was not used)"
        else:
            txt += "; it never shrank below the prefix: consistent with a resume from the offset (the exe logs no resume line, so this is the evidence there is)"
        return txt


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
            if re.search(r"installed=%s offered=%s result=staged" % (re.escape(old), re.escape(new)), logs_text()):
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
            final = os.path.join(downloads, pk["name"])
            if os.path.isfile(final):
                got = sha(final, "sha512")
                pkg_ok = got == pk["package"]["sha512"]
                pkg_line = "%s: sha512 %s... %s the feed's %s..." % (pk["name"], got[:16], "==" if pkg_ok else "!=", pk["package"]["sha512"][:16])
            else:
                pkg_line = "%s is not in update\\downloads any more" % pk["name"]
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
    checks = evaluate(launcher_text(), logs_text(), old, new, tree_version(inst), before, after)
    checks.insert(1, ("the package file in update\\downloads has the sha512 of the signed feed", pkg_ok, [pkg_line or "(not staged)"]))
    resume = watcher.summary(pk["prefix"])
    write_evidence(out, p, checks, failure, resume, notes, started, staged_at, armed_at, watcher.shrank(pk["prefix"]), cmdlines)
    ok = all(c[1] for c in checks) and not failure
    with open(os.path.join(out, "result.json"), "w", encoding="utf-8") as f:
        json.dump({"pass": ok, "failure": failure, "checks": [[n, o] for n, o, _ in checks]}, f, indent=1)
    print(open(os.path.join(out, "evidence.md"), encoding="utf-8").read())
    return 0 if ok else 1


def write_evidence(out, p, checks, failure, resume, notes, started, staged_at, armed_at, shrank=False, cmdlines=()):
    L = ["# Rehearsal of the online update: %s" % p["reason"], "",
         "Started %s local (Arab Standard Time); staged %s; armed %s." % (started.strftime("%Y-%m-%d %H:%M:%S"), staged_at.strftime("%H:%M:%S") if staged_at else "never",
                                                                       armed_at.strftime("%H:%M:%S") if armed_at else "never")]
    if failure:
        L += ["", "**FAILURE: %s**" % failure]
    for n, ok, lines in checks:
        L += ["", "## %s: %s" % ("PASS" if ok else "FAIL", n), "```"] + lines + ["```"]
    if shrank:      # visible, but not a verdict of the job: the rest of the evidence still decides
        L += ["", "**FAIL (resume): the .part file shrank below the placed prefix: the download restarted from zero instead of resuming at the offset.**"]
    L += ["", "## Command lines of the running shipped exes (no switch is passed)", "```"] + (
        ["%s (pid %s): %s" % c for c in cmdlines] or ["(not readable)"]) + ["```"]
    L += ["", "## Resume (what is and is not shown)", "```", resume, "```",
          "Not shown: a mid-download cut (ruling 262), and the \"install now\" button on the real feed (ruling 263). The silent wait before 'armed' is known (1.0.2)."]
    for sec, name in (("Installer download and install", "install.txt"), ("Feed and range request", "prepare.txt")):
        t = read_text(os.path.join(out, name))
        if t:
            L += ["", "## " + sec, "```", t.rstrip(), "```"]
    L += ["", "\n".join(notes)]
    with open(os.path.join(out, "evidence.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(L) + "\n")


def cmd_finish(args):
    out = _out(args)
    p = _load(args.plan) if os.path.isfile(args.plan) else {"action": "neutral", "reason": "no plan"}
    res = os.path.join(out, "result.json")
    ok = args.job_status == "success" and p.get("action") == "rehearse" and os.path.isfile(res) and _load(res).get("pass") is True
    ev = os.path.join(out, "evidence.md")
    if not os.path.isfile(ev):
        with open(ev, "w", encoding="utf-8") as f:
            f.write("# Rehearsal: %s\n\n%s - %s (job status %s)\n" % (p.get("tag", ""), p.get("action"), p.get("reason"), args.job_status))
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write(read_text(ev) + "\n")
    _write_outputs({"outcome": "ok" if ok else "failed"})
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
    pl.add_argument("--done-ok", type=int, default=0)
    pl.add_argument("--done-failed", type=int, default=0)
    pl.add_argument("--force", action="store_true")
    pl.add_argument("--out", required=True)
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
    args = ap.parse_args(argv)
    return {"zone-check": cmd_zone_check, "plan": cmd_plan, "install": cmd_install, "seed": cmd_seed, "prepare": cmd_prepare, "run": cmd_run, "finish": cmd_finish}[args.cmd](args)


if __name__ == "__main__":
    sys.exit(main())
