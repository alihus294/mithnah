#!/usr/bin/env python3
"""Launcher integration test (work order 6A): the REAL launcher.exe supervising a fake app\\mithnah.exe (fake_app.cpp) in a temporary
install folder. Runs natively on Windows (ctest on the Windows CI runner) or under Wine (run_wine.sh, mithnah-launcher-wine image).

    python3 -I run_scenarios.py --launcher launcher.exe --fake-app fake_app.exe --stopper stop_launcher.exe [--wine] [--work DIR]

Scenarios: normal run + argument forwarding + exit code, crash restart with backoff, hang kill + restart, single instance, full update
confirmed, update rolled back (config snapshot restored, version marked bad), delta update, stop request, splash timing hook, staged but
not armed, older version staged, rollback blocked at either rename (the old version runs from app.old\\),
a trial with an unwritable journal, an unreadable tree file, a build cut by a power failure, a delta whose base does not match,
a data folder the launcher refuses (not drive-absolute, or an app --data-dir forwarded): exit code 2, nothing started.

An update is applied the way the real app does it: the running version finds update\\staging, writes update\\armed and exits 75.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import time


# `python3 -I` (run_wine.sh, tests/integration/launcher/CMakeLists.txt) puts no folder on sys.path, not even the script's own.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import launcher_log as ll  # noqa: E402  (the launcher's event names, by its own table)

ARGS = None
FAILS = []


def check(cond, what):
    print(("PASS  " if cond else "FAIL  ") + what, flush=True)
    if not cond:
        FAILS.append(what)


def winpath(p):
    p = os.path.abspath(p)
    if ARGS.wine:
        return "Z:" + p.replace("/", "\\")
    return p


def run_launcher(root, extra, timeout=60, background=False, data_flag=None):
    """data_flag: the whole data-folder argument, in place of the absolute <root>\\data (s21 passes the forms the launcher must refuse)."""
    if data_flag is None:
        data_flag = "--launcher-data-dir=" + winpath(os.path.join(root, "data"))
    cmd = ([ARGS.wine_bin] if ARGS.wine else []) + [os.path.join(root, "launcher.exe"), data_flag, "--launcher-backoff-scale=10"] + extra
    if background:
        return subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t0 = time.monotonic()
    p = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=timeout)
    return p.returncode, time.monotonic() - t0


def tree_manifest(files, version, header="mithnah-tree 1", base=None):
    lines = [header, "version " + version]
    if base:
        lines.append("base " + base)
    for rel in sorted(files):
        data = files[rel]
        lines.append("file %s %d %s" % (hashlib.sha512(data).hexdigest(), len(data), rel))
    return ("\n".join(lines) + "\n").encode()


def version_files(version, **ini):
    cfg = {"version": version, "mode": "healthy", "run_ms": "1500", "exit": "0", "arm": "1"}
    cfg.update(ini)
    with open(ARGS.fake_app, "rb") as f:
        exe = f.read()
    return {"mithnah.exe": exe, "fakeapp.ini": "".join("%s=%s\n" % kv for kv in cfg.items()).encode(),
            "res/data.bin": (version * 100).encode()}


def write_tree(d, files, version):
    for rel, data in files.items():
        p = os.path.join(d, *rel.split("/"))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data)
    with open(os.path.join(d, ".mithnah-tree"), "wb") as f:
        f.write(tree_manifest(files, version))


def stage(root, files, version, base_files=None, base=None):
    st = os.path.join(root, "update", "staging.tmp")
    shutil.rmtree(st, ignore_errors=True)
    os.makedirs(os.path.join(st, "files"))
    for rel, data in files.items():
        if base_files is not None and base_files.get(rel) == data:
            continue  # delta: unchanged file not shipped
        p = os.path.join(st, "files", *rel.split("/"))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data)
    with open(os.path.join(st, "staging.txt"), "wb") as f:
        f.write(tree_manifest(files, version, "mithnah-staging 1", base))
    os.rename(st, os.path.join(root, "update", "staging"))


def tree_version(d):
    try:
        with open(os.path.join(d, ".mithnah-tree")) as f:
            return f.read().splitlines()[1].split(" ", 1)[1]
    except OSError:
        return None


def tree_ok(d, files):
    """Exact payload + manifest, computed independently of the launcher."""
    have = {}
    for dp, _, fns in os.walk(d):
        for fn in fns:
            rel = os.path.relpath(os.path.join(dp, fn), d).replace(os.sep, "/")
            with open(os.path.join(dp, fn), "rb") as f:
                have[rel] = f.read()
    want = dict(files)
    want[".mithnah-tree"] = have.get(".mithnah-tree", b"")
    return have == want


def runs(root):
    try:
        with open(os.path.join(root, "data", "fakeapp", "runs.log")) as f:
            return [l for l in f.read().splitlines() if l.startswith("start ")]
    except OSError:
        return []


def read(p):
    try:
        with open(p, encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def fresh_install(name, files, version):
    root = os.path.join(ARGS.work, name)
    shutil.rmtree(root, ignore_errors=True)
    os.makedirs(os.path.join(root, "update"))
    os.makedirs(os.path.join(root, "data"))
    shutil.copy(ARGS.launcher, os.path.join(root, "launcher.exe"))
    write_tree(os.path.join(root, "app"), files, version)
    with open(os.path.join(root, "data", "config.json"), "w") as f:
        f.write('{"original": true}')
    return root


def main():
    global ARGS
    ap = argparse.ArgumentParser()
    ap.add_argument("--launcher", required=True)
    ap.add_argument("--fake-app", required=True)
    ap.add_argument("--stopper", required=True)
    ap.add_argument("--wine", action="store_true")
    ap.add_argument("--wine-bin", default="wine")
    ap.add_argument("--work", default=None)
    ARGS = ap.parse_args()
    ARGS.work = ARGS.work or tempfile.mkdtemp(prefix="launcher-it-")
    os.makedirs(ARGS.work, exist_ok=True)

    v1 = version_files("1.0.0", run_ms="800")

    # 1. normal run: arguments forwarded, exit code 0 returned, environment present
    root = fresh_install("s1-normal", v1, "1.0.0")
    rc, secs = run_launcher(root, ["--size", "800x600", "--tick-log", 'C:\\a b\\log.csv'])
    r = runs(root)
    check(rc == 0, "s1 launcher exit code 0 (got %s, %.1fs)" % (rc, secs))
    check(len(r) == 1 and "launcher=1" in r[0], "s1 one start, contract env present: %s" % r)
    check(len(r) == 1 and r[0].endswith('args=--size 800x600 --tick-log "C:\\a b\\log.csv"'), "s1 arguments forwarded verbatim")
    check(ll.has(read(os.path.join(root, "update", "launcher.log")), "launcher.exit", " code=0"), "s1 launcher.log written")
    check(ll.has(read(os.path.join(root, "update", "launcher.log")), "launcher.data_dir", " source=flag"), "s1 the absolute --launcher-data-dir is used")

    # 2. crash restart with backoff: first 2 starts crash, the third runs and quits
    root = fresh_install("s2-crash", version_files("1.0.0", run_ms="800", bad_first="2"), "1.0.0")
    rc, secs = run_launcher(root, [])
    r = runs(root)
    log = read(os.path.join(root, "update", "launcher.log"))
    check(rc == 0 and len(r) == 3, "s2 crashed twice, restarted, then quit (rc=%s starts=%d)" % (rc, len(r)))
    check(ll.has(log, "backoff", " ms=100 failures=1") and ll.has(log, "backoff", " ms=200 failures=2"), "s2 backoff 100, 200 ms (scaled 10%)")

    # 3. hang: first start stops beating; killed after --launcher-hang-ms and restarted
    root = fresh_install("s3-hang", version_files("1.0.0", run_ms="800", bad_first="1", bad_mode="hang"), "1.0.0")
    rc, secs = run_launcher(root, ["--launcher-hang-ms=1500"])
    r = runs(root)
    check(rc == 0 and len(r) == 2, "s3 hung app killed and restarted (rc=%s starts=%d, %.1fs)" % (rc, len(r), secs))
    check("reason=hang" in read(os.path.join(root, "update", "launcher.log")), "s3 logged reason=hang")

    # 4. single instance: a second launcher exits 0 at once while the first runs
    root = fresh_install("s4-single", version_files("1.0.0", run_ms="5000"), "1.0.0")
    first = run_launcher(root, [], background=True)
    time.sleep(2.0)
    rc, secs = run_launcher(root, [], timeout=30)
    check(rc == 0 and secs < 10, "s4 second launcher exits 0 at once (rc=%s, %.1fs)" % (rc, secs))
    first.wait(timeout=60)
    check(first.returncode == 0 and len(runs(root)) == 1, "s4 only one app started (starts=%d)" % len(runs(root)))

    # 5. full update, confirmed by healthy
    root = fresh_install("s5-update", v1, "1.0.0")
    v2 = version_files("2.0.0", run_ms="800")
    stage(root, v2, "2.0.0")
    rc, secs = run_launcher(root, [])
    check(rc == 0, "s5 rc 0")
    check([l.split()[1] for l in runs(root)] == ["version=1.0.0", "version=2.0.0"], "s5 1.0.0 ran first and armed the update: %s" % runs(root))
    check(not os.path.exists(os.path.join(root, "update", "armed")), "s5 marker used up")
    check(tree_version(os.path.join(root, "app")) == "2.0.0" and tree_ok(os.path.join(root, "app"), v2), "s5 app\\ is exactly 2.0.0")
    check(tree_ok(os.path.join(root, "app.old"), v1), "s5 app.old\\ is exactly 1.0.0")
    check("result confirmed\nversion 2.0.0" in read(os.path.join(root, "update", "last-result.txt")), "s5 last-result confirmed")
    check(not os.path.exists(os.path.join(root, "update", "staging")) and not os.path.exists(os.path.join(root, "update", "journal.txt")),
          "s5 staging and journal gone")

    # 6. update that never reports healthy: rolled back, config restored, version marked bad (continues from s5's install)
    v3 = version_files("3.0.0", mode="nohealthy", config_write='{"migrated by": "3.0.0"}')
    stage(root, v3, "3.0.0")
    rc, secs = run_launcher(root, ["--launcher-trial-ms=2500"])
    check(rc == 0, "s6 rc 0 (%.1fs)" % secs)
    check(tree_ok(os.path.join(root, "app"), v2) and tree_version(os.path.join(root, "app")) == "2.0.0", "s6 app\\ rolled back to 2.0.0")
    check(read(os.path.join(root, "data", "config.json")) == '{"original": true}', "s6 config.json restored from the snapshot")
    check("3.0.0" in read(os.path.join(root, "update", "bad-versions.txt")), "s6 3.0.0 in bad-versions.txt")
    check("result rolled-back\nversion 3.0.0\nreason trial.no_healthy" in read(os.path.join(root, "update", "last-result.txt")),
          "s6 last-result rolled-back trial.no_healthy")
    check([l.split()[1] for l in runs(root)][-2:] == ["version=3.0.0", "version=2.0.0"], "s6 3.0.0 ran once, then 2.0.0")
    check(not os.path.exists(os.path.join(root, "app.failed")) and not os.path.exists(os.path.join(root, "update", "snapshot")),
          "s6 no leftovers")
    # the bad version is refused if staged again
    stage(root, v3, "3.0.0")
    rc, _ = run_launcher(root, [])
    check(rc == 0 and "reason staging.bad_version" in read(os.path.join(root, "update", "last-result.txt")), "s6 re-staged bad version refused")

    # 7. delta update: only changed files shipped, unchanged mithnah.exe taken from app\
    v4 = version_files("4.0.0", run_ms="800")
    v4["res/data.bin"] = v2["res/data.bin"]  # unchanged
    stage(root, v4, "4.0.0", base_files=v2, base="2.0.0")
    shipped = sorted(os.listdir(os.path.join(root, "update", "staging", "files")))
    rc, _ = run_launcher(root, [])
    check(shipped == ["fakeapp.ini"], "s7 delta ships only the changed file: %s" % shipped)
    check(rc == 0 and tree_ok(os.path.join(root, "app"), v4) and tree_version(os.path.join(root, "app")) == "4.0.0", "s7 app\\ is exactly 4.0.0")

    # 8. stop request (installer): the app gets its quit event and exits 0, the launcher exits 0
    root = fresh_install("s8-stop", version_files("1.0.0", run_ms="60000"), "1.0.0")
    first = run_launcher(root, [], background=True)
    time.sleep(2.5)
    subprocess.run(([ARGS.wine_bin] if ARGS.wine else []) + [ARGS.stopper], timeout=30)
    try:
        first.wait(timeout=30)
    except subprocess.TimeoutExpired:
        first.kill()
    check(first.returncode == 0, "s8 launcher exits 0 after the stop request (rc=%s)" % first.returncode)
    check("quit-event version=1.0.0" in read(os.path.join(root, "data", "fakeapp", "runs.log")), "s8 app saw its quit event")

    # 8b. stop request with a hung app that ignores its quit event: terminated after the 5 s grace, the launcher still exits 0
    root = fresh_install("s8b-stop-hung", version_files("1.0.0", mode="hang"), "1.0.0")
    first = run_launcher(root, ["--launcher-hang-ms=120000"], background=True)
    time.sleep(2.5)
    t0 = time.monotonic()
    subprocess.run(([ARGS.wine_bin] if ARGS.wine else []) + [ARGS.stopper], timeout=30)
    try:
        first.wait(timeout=20)
    except subprocess.TimeoutExpired:
        first.kill()
    secs = time.monotonic() - t0
    check(first.returncode == 0 and 4.0 <= secs < 12, "s8b hung app terminated after the grace, launcher exits 0 (rc=%s, %.1fs)" %
          (first.returncode, secs))
    if first.returncode != 0:
        subprocess.run((["wineserver", "-k"] if ARGS.wine else ["taskkill", "/F", "/IM", "launcher.exe", "/IM", "mithnah.exe"]), timeout=30)
        time.sleep(2)
    try:
        os.rename(os.path.join(root, "app"), os.path.join(root, "app.gone"))
        os.remove(os.path.join(root, "app.gone", "mithnah.exe"))  # on Windows this fails while the exe still runs
        gone = True
    except OSError:
        gone = False
    check(gone, "s8b no app process holds the tree")

    # 10. staged but not armed: neither the launcher start nor a crash restart applies it; a marker that is too old does not either
    root = fresh_install("s10-unarmed", version_files("1.0.0", run_ms="800", bad_first="1", arm="0"), "1.0.0")
    stage(root, v2, "2.0.0")
    rc, _ = run_launcher(root, [])
    check(rc == 0 and [l.split()[1] for l in runs(root)] == ["version=1.0.0"] * 2 and tree_version(os.path.join(root, "app")) == "1.0.0",
          "s10 not applied by a start and a crash restart: %s" % runs(root))
    check(os.path.exists(os.path.join(root, "update", "staging", "staging.txt")) and
          not os.path.exists(os.path.join(root, "update", "last-result.txt")), "s10 still staged, not refused")
    root = fresh_install("s10b-stale", version_files("1.0.0", run_ms="800", arm="stale-first"), "1.0.0")
    stage(root, v2, "2.0.0")
    rc, _ = run_launcher(root, [])
    log = read(os.path.join(root, "update", "launcher.log"))
    check(rc == 0 and "armed=0 reason=stale" in log and "armed=1" in log, "s10b marker of 11 minutes ago refused, the fresh one accepted")
    check([l.split()[1] for l in runs(root)] == ["version=1.0.0", "version=1.0.0", "version=2.0.0"], "s10b starts: %s" % runs(root))

    # 11. an older version staged (leftover next to a fresh install): refused and deleted
    root = fresh_install("s11-older", v1, "1.0.0")
    stage(root, version_files("0.9.0"), "0.9.0")
    rc, _ = run_launcher(root, [])
    check(rc == 0 and tree_version(os.path.join(root, "app")) == "1.0.0" and len(runs(root)) == 1 and
          "reason staging.not_newer" in read(os.path.join(root, "update", "last-result.txt")) and
          not os.path.exists(os.path.join(root, "update", "staging")), "s11 older version refused and deleted")

    # 12, 13. a rollback that cannot rename app.old\ back (12) or cannot move the failed app\ away (13): the old version runs from app.old\ after
    #     10 s with its own settings; the next start finishes. The block: on Windows an open file inside the folder to rename, under Wine
    #     (where that does not block a rename) a dangling link in the place of the target, which does not "exist" for the launcher but makes
    #     the rename fail.
    for name, first in (("s12", False), ("s13", True)):
        root = fresh_install(name + "-blocked", v1, "1.0.0")
        app, old, failed = (os.path.join(root, d) for d in ("app", "app.old", "app.failed"))
        os.rename(app, old)
        write_tree(app if first else failed, version_files("2.0.0", mode="crash"), "2.0.0")
        os.makedirs(os.path.join(root, "update", "snapshot"))
        shutil.copy(os.path.join(root, "data", "config.json"), os.path.join(root, "update", "snapshot", "config.json"))
        with open(os.path.join(root, "data", "config.json"), "w") as f:
            f.write('{"migrated by": "2.0.0"}')
        with open(os.path.join(root, "update", "journal.txt"), "wb") as f:
            f.write(b"mithnah-journal 1\nphase rollback\nversion 2.0.0\nprevious 1.0.0\nattempts 1\nreason trial.crash\n")
        blocker, link = None, failed if first else app
        if os.name == "nt":
            blocker = open(os.path.join(app if first else old, "res", "data.bin"), "rb")
        else:
            os.symlink(os.path.join(root, "nowhere"), link)
        rc, secs = run_launcher(root, [], timeout=90)
        r = runs(root)
        check(rc == 0 and len(r) == 1 and "version=1.0.0" in r[0] and "tree=app.old" in r[0], "%s old version ran from app.old\\ (rc=%s, %s)" % (name, rc, r))
        check(10 <= secs < 45, "%s after about 10 s of retries (%.1fs in all)" % (name, secs))
        check(read(os.path.join(root, "data", "config.json")) == '{"original": true}', name + " its settings were restored first")
        check("2.0.0" in read(os.path.join(root, "update", "bad-versions.txt")), name + " 2.0.0 marked bad")
        if blocker:
            blocker.close()
        else:
            os.remove(link)
        rc, _ = run_launcher(root, [])
        check(rc == 0 and "tree=app " in runs(root)[-1] and tree_ok(app, v1) and not os.path.exists(old) and
              not os.path.exists(failed) and not os.path.exists(os.path.join(root, "update", "journal.txt")),
              name + " the next start finishes the rollback")

    # 14, 15. an open trial whose journal cannot be written (14: PHASE7-RULINGS ruling 56), and one whose app\\.mithnah-tree cannot be read
    #     (15: ruling 57). The block is a folder in the place of the file. 2.0.0 is not started, the old version runs from app.old\\ after about
    #     10 s with its own settings, nobody is blamed; when the block is gone the trial goes on (and 2.0.0 fails it).
    for name in ("s14", "s15"):
        root = fresh_install(name + "-trial-blocked", v1, "1.0.0")
        app, old = (os.path.join(root, d) for d in ("app", "app.old"))
        os.rename(app, old)
        write_tree(app, version_files("2.0.0", mode="crash"), "2.0.0")
        os.makedirs(os.path.join(root, "update", "snapshot"))
        shutil.copy(os.path.join(root, "data", "config.json"), os.path.join(root, "update", "snapshot", "config.json"))
        with open(os.path.join(root, "data", "config.json"), "w") as f:
            f.write('{"migrated by": "2.0.0"}')
        journal = os.path.join(root, "update", "journal.txt")
        with open(journal, "wb") as f:
            f.write(b"mithnah-journal 1\nphase trial\nversion 2.0.0\nprevious 1.0.0\nattempts 1\nreason -\n")
        treefile, kept = os.path.join(app, ".mithnah-tree"), None
        if name == "s14":
            os.makedirs(os.path.join(journal + ".launcher-tmp", "x"))
        else:
            with open(treefile, "rb") as f:
                kept = f.read()
            os.remove(treefile)
            os.mkdir(treefile)
        rc, secs = run_launcher(root, [], timeout=90)
        r = runs(root)
        check(rc == 0 and len(r) == 1 and "version=1.0.0" in r[0] and "tree=app.old" in r[0], "%s old version ran from app.old\\ (rc=%s, %s)" % (name, rc, r))
        check(secs < 45, "%s within seconds (%.1fs in all)" % (name, secs))
        check(not read(os.path.join(root, "update", "bad-versions.txt")) and "phase trial" in read(journal), name + " the trial is still open, nothing marked bad")
        check(read(os.path.join(root, "data", "config.json")) == '{"original": true}', name + " the old version had its own settings")
        if name == "s14":
            shutil.rmtree(journal + ".launcher-tmp")
        else:
            os.rmdir(treefile)
            with open(treefile, "wb") as f:
                f.write(kept)
        rc, _ = run_launcher(root, [])
        r = runs(root)[1:]
        check(rc == 0 and len(r) == 2 and "version=2.0.0" in r[0] and "version=1.0.0" in r[1] and "tree=app " in r[1] and tree_ok(app, v1),
              "%s then the trial goes on, fails and is rolled back: %s" % (name, r))
        check("2.0.0" in read(os.path.join(root, "update", "bad-versions.txt")) and not os.path.exists(journal), name + " finished")

    # 16. the power went while app.new\\ was being built (ruling 59): the app starts at once, the update stays staged, the arming is used up
    root = fresh_install("s16-cut-build", version_files("1.0.0", run_ms="800", arm="0"), "1.0.0")
    stage(root, v2, "2.0.0")
    marker = "%d %d" % (int(time.time() * 1000) - 60000, 1000)
    with open(os.path.join(root, "update", "journal.txt"), "w", newline="\n") as f:
        f.write("mithnah-journal 1\nphase build\nversion 2.0.0\nprevious 1.0.0\nattempts 1\nreason -\nmarker %s\n" % marker)
    with open(os.path.join(root, "update", "armed"), "w", newline="\n") as f:
        f.write("mithnah-armed 1\nversion 2.0.0\nutc_ms %s\nuptime_ms %s\n" % tuple(marker.split()))
    write_tree(os.path.join(root, "app.new"), {"res/data.bin": b"torn"}, "2.0.0")
    rc, secs = run_launcher(root, [])
    check(rc == 0 and [l.split()[1] for l in runs(root)] == ["version=1.0.0"], "s16 the app started, nothing was built (%.1fs)" % secs)
    check(read(os.path.join(root, "update", "last-result.txt")) ==
          "mithnah-update-result 1\nresult postponed\nversion 2.0.0\nreason build_interrupted\ncount 1\n", "s16 last-result postponed, count 1")
    check(os.path.exists(os.path.join(root, "update", "staging", "staging.txt")) and not os.path.exists(os.path.join(root, "update", "armed")) and
          not os.path.exists(os.path.join(root, "app.new")) and not read(os.path.join(root, "update", "bad-versions.txt")),
          "s16 still staged, marker and app.new\\ gone, not marked bad")
    write_tree(os.path.join(root, "app"), version_files("1.0.0", run_ms="800"), "1.0.0")  # now it arms
    rc, _ = run_launcher(root, [])
    check(rc == 0 and tree_ok(os.path.join(root, "app"), v2) and tree_version(os.path.join(root, "app")) == "2.0.0", "s16 the next arming applies it")

    # 17. a delta made for other installed files (ruling 50): discarded, not marked bad; the full package of the same version then goes through
    root = fresh_install("s17-base", v1, "1.0.0")
    stage(root, v2, "2.0.0", base_files={"res/data.bin": v2["res/data.bin"]}, base="1.0.0")
    rc, _ = run_launcher(root, [])
    check(rc == 0 and read(os.path.join(root, "update", "last-result.txt")) ==
          "mithnah-update-result 1\nresult base-mismatch\nversion 2.0.0\nreason staging.base_mismatch\n", "s17 last-result base-mismatch")
    check(tree_ok(os.path.join(root, "app"), v1) and not read(os.path.join(root, "update", "bad-versions.txt")) and
          not os.path.exists(os.path.join(root, "update", "staging")), "s17 delta discarded, 2.0.0 not marked bad")
    stage(root, v2, "2.0.0")
    rc, _ = run_launcher(root, [])
    check(rc == 0 and tree_ok(os.path.join(root, "app"), v2), "s17 the full package is applied")

    # 18, 19. the journal of an open trial is gone (18) or zeroed (19) after a power cut (ruling 100): the crashing 2.0.0 gets one more start and is
    #     rolled back, instead of crashing for ever beside a complete app.old\\
    for name in ("s18", "s19"):
        root = fresh_install(name + "-journal-lost", v1, "1.0.0")
        app, old = (os.path.join(root, d) for d in ("app", "app.old"))
        os.rename(app, old)
        write_tree(app, version_files("2.0.0", mode="crash"), "2.0.0")
        snap = os.path.join(root, "update", "snapshot")
        os.makedirs(snap)
        shutil.copy(os.path.join(root, "data", "config.json"), os.path.join(snap, "config.json"))
        with open(os.path.join(snap, ".mithnah-trial"), "wb") as f:
            f.write(b"2.0.0")
        with open(os.path.join(root, "data", "config.json"), "w") as f:
            f.write('{"migrated by": "2.0.0"}')
        journal = os.path.join(root, "update", "journal.txt")
        if name == "s19":
            with open(journal, "wb") as f:
                f.write(b"\0" * 90)
        rc, secs = run_launcher(root, [])
        r = runs(root)
        check(rc == 0 and len(r) == 2 and "version=2.0.0" in r[0] and "version=1.0.0" in r[1] and tree_ok(app, v1),
              "%s one more trial start, then rolled back (%.1fs): %s" % (name, secs, r))
        check("2.0.0" in read(os.path.join(root, "update", "bad-versions.txt")) and not os.path.exists(journal) and
              read(os.path.join(root, "data", "config.json")) == '{"original": true}' and not os.path.exists(os.path.join(root, "data", ".mithnah-trial")),
              name + " listed, settings back, nothing left open")

    # 20. a staged file was zeroed by a power cut (ruling 99): thrown away and counted, not marked bad; the same version staged again is applied
    root = fresh_install("s20-staged-zeros", v1, "1.0.0")
    for count in (1, 2):
        stage(root, v2, "2.0.0")
        payload = os.path.join(root, "update", "staging", "files", "res", "data.bin")
        size = os.path.getsize(payload)
        with open(payload, "wb") as f:
            f.write(b"\0" * size)
        rc, _ = run_launcher(root, [])
        check(rc == 0 and tree_ok(os.path.join(root, "app"), v1) and read(os.path.join(root, "update", "last-result.txt")) ==
              "mithnah-update-result 1\nresult rejected\nversion 2.0.0\nreason staging.hash_mismatch\ncount %d\n" % count, "s20 thrown away, count %d" % count)
    check(not read(os.path.join(root, "update", "bad-versions.txt")), "s20 not marked bad")
    stage(root, v2, "2.0.0")
    rc, _ = run_launcher(root, [])
    check(rc == 0 and tree_ok(os.path.join(root, "app"), v2) and not os.path.exists(os.path.join(root, "update", "discards.txt")), "s20 staged again and applied")

    # 21. a data folder the launcher cannot honour (rulings 229, 230, 411): exit code 2 and one log line, before the splash; no app, no
    #     snapshot, no update applied, and no fallback to the default folder. The launcher and the app must use the same folder, so a forwarded
    #     app --data-dir is refused the same way. A staged, armed update waits beside it: nothing may touch it.
    elsewhere = os.path.join(ARGS.work, "s21-elsewhere")
    data = winpath(os.path.join(elsewhere, "data"))
    refused = [("relative", "--launcher-data-dir=data", [], "data_dir_not_absolute"),
               ("relative dot", "--launcher-data-dir=.\\data", [], "data_dir_not_absolute"),
               ("drive-relative", "--launcher-data-dir=C:foo", [], "data_dir_not_absolute"),
               ("root-relative", "--launcher-data-dir=\\foo", [], "data_dir_not_absolute"),
               ("UNC", "--launcher-data-dir=\\\\server\\share\\Mithnah", [], "data_dir_not_absolute"),
               ("extended", "--launcher-data-dir=\\\\?\\" + data, [], "data_dir_not_absolute"),
               ("device", "--launcher-data-dir=\\\\.\\" + data, [], "data_dir_not_absolute"),
               ("dot-dot", "--launcher-data-dir=" + data + "\\..\\data", [], "data_dir_not_absolute"),
               ("empty", "--launcher-data-dir=", [], "data_dir_not_absolute"),
               ("no value", "--launcher-data-dir", [], "data_dir_not_absolute"),
               ("too long", "--launcher-data-dir=" + data + "\\" + "a" * 200, [], "data_dir_not_absolute"),
               ("forwarded --data-dir X", None, ["--size", "800x600", "--data-dir", data], "data_dir_forwarded"),
               ("forwarded --data-dir=X", None, ["--data-dir=" + data], "data_dir_forwarded"),
               ("forwarded, quoted for a space", None, ["--data-dir=" + data + " x"], "data_dir_forwarded"),
               ("forwarded -data-dir", None, ["-data-dir", data], "data_dir_forwarded"),
               ("given twice, the last one relative", None, ["--launcher-data-dir=data"], "data_dir_not_absolute")]
    for i, (what, flag, extra, reason) in enumerate(refused):
        root = fresh_install("s21-refused-%d" % i, v1, "1.0.0")
        shutil.rmtree(elsewhere, ignore_errors=True)
        stage(root, v2, "2.0.0")
        with open(os.path.join(root, "update", "armed"), "w", newline="\n") as f:
            f.write("mithnah-armed 1\nversion 2.0.0\nutc_ms %d\nuptime_ms 1000\n" % (int(time.time() * 1000) - 1000))
        timing = os.path.join(root, "splash-timing.txt")   # written once the splash paints: absent proves the refusal came first
        try:
            rc, secs = run_launcher(root, extra + ["--launcher-splash-timing=" + winpath(timing)], timeout=30, data_flag=flag)
        except subprocess.TimeoutExpired:
            rc, secs = "timeout", 30.0
            subprocess.run((["wineserver", "-k"] if ARGS.wine else ["taskkill", "/F", "/IM", "launcher.exe", "/IM", "mithnah.exe"]), timeout=30)
        log = read(os.path.join(root, "update", "launcher.log"))
        apps = [os.path.join(dp, f) for top in (root, elsewhere) for dp, _, fns in os.walk(top) for f in fns if f == "runs.log"]
        check(rc == 2 and secs < 15, "s21 %s: exit code 2 at once (rc=%s, %.1fs)" % (what, rc, secs))
        events = [l.split(" ", 1)[-1] for l in log.splitlines()]  # each line is "<timestamp> event=..."
        check(events == [ll.ev("launcher.refused") + " reason=" + reason], "s21 %s: only the refused line, reason %s: %r" % (what, reason, log))
        check(not apps, "s21 %s: the app never started: %s" % (what, apps))
        check(tree_version(os.path.join(root, "app")) == "1.0.0" and os.path.exists(os.path.join(root, "update", "staging", "staging.txt")) and
              os.path.exists(os.path.join(root, "update", "armed")) and not os.path.exists(os.path.join(root, "update", "snapshot.tmp")) and
              not os.path.exists(os.path.join(root, "update", "snapshot")) and not os.path.exists(os.path.join(root, "app.old")),
              "s21 %s: no snapshot, nothing applied, the update still staged and armed" % what)
        check(read(os.path.join(root, "data", "config.json")) == '{"original": true}', "s21 %s: the data folder untouched" % what)
        check(not os.path.exists(timing), "s21 %s: refused before the splash (no splash timing file)" % what)
    # the last --launcher-data-dir wins: a bad one followed by a good one runs normally, in the good folder
    root = fresh_install("s21-last-wins", v1, "1.0.0")
    rc, _ = run_launcher(root, ["--launcher-data-dir=" + winpath(os.path.join(root, "data"))], data_flag="--launcher-data-dir=data\\..\\x")
    check(rc == 0 and len(runs(root)) == 1 and ll.has(read(os.path.join(root, "update", "launcher.log")), "launcher.data_dir", " source=flag"),
          "s21 a refused value followed by a good one: the last one wins (rc=%s, starts=%d)" % (rc, len(runs(root))))
    # the refusal comes before the single-instance lock: with a wall running, a bad flag still exits 2 (a second good launcher exits 0, s4)
    root = fresh_install("s21-while-running", version_files("1.0.0", run_ms="5000"), "1.0.0")
    first = run_launcher(root, [], background=True)
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline and not runs(root):
        time.sleep(0.2)
    check(len(runs(root)) == 1, "s21 the first wall has started before the second launch (starts=%d)" % len(runs(root)))
    rc, secs = run_launcher(root, [], timeout=30, data_flag="--launcher-data-dir=data")
    check(rc == 2 and secs < 10 and ll.has(read(os.path.join(root, "update", "launcher.log")), "launcher.refused", " reason=data_dir_not_absolute"),
          "s21 refused with exit code 2 while a wall runs (rc=%s, %.1fs)" % (rc, secs))
    first.wait(timeout=60)
    check(first.returncode == 0 and len(runs(root)) == 1, "s21 the running wall went on undisturbed (rc=%s, starts=%d)" % (first.returncode, len(runs(root))))

    # 9. splash timing hook
    root = fresh_install("s9-splash", v1, "1.0.0")
    timing = os.path.join(root, "splash-timing.txt")
    rc, secs = run_launcher(root, ["--launcher-splash-only", "--launcher-splash-timing=" + winpath(timing)])
    t = read(timing)
    # the contract at the top of tools/ci/coldstart.ps1: one whole number of ms per phase, each phase not earlier than the one before
    phases = [l.split("=", 1) for l in t.splitlines()]
    ms = [int(p[1]) for p in phases if len(p) == 2 and p[1].isdigit()]
    check(rc == 0 and [p[0] for p in phases] == ["main_entry_ms", "window_created_ms", "splash_painted_ms"] and len(ms) == 3 and ms == sorted(ms),
          "s9 splash timing written: %r (wall %.2fs incl. %s)" % (t, secs, "wine" if ARGS.wine else "process"))
    check(not runs(root), "s9 splash-only starts no app")

    print("RESULT: %s (%d failed)" % ("PASS" if not FAILS else "FAIL", len(FAILS)))
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
