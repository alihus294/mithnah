#!/usr/bin/env python3
"""The REAL launcher.exe supervising the REAL mithnah.exe from a staged app folder (7-INT): P0-1, "an installed copy does not work".
Runs on Windows (after tools/ci/stage.ps1), or under Wine with a cross-built pair. Reuses the helpers of the launcher's own scenarios.

    python3 run_installed.py --app-dir stage/app --launcher launcher.exe --fake-app fake_app.exe --stopper stop_launcher.exe
                             [--wine] [--work DIR]

 i1  the wall outlives the launcher's grace and hang times: the heartbeat arrives
 i2  a second start by hand ends with 0 and the wall goes on
 i3  the installer's stop request ends both with 0 and the last-seen time is on disk
 i4  an update to the real app is confirmed: the app reported healthy
 i5  the same update without content\\data is rolled back: it never reported healthy
 i6  the wall also runs from app.old\\ (same files, other folder) and finds its content there
 i7  a wall started by hand is replaced by the launcher's: the first one ends with 0, the launcher's goes on
 i8  (Wine only: it needs a way to freeze a process) a frozen wall is killed as hung and started again; a start by hand meanwhile ends with 0
"""
import argparse
import os
import signal
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "launcher"))
import run_scenarios as s  # noqa: E402


def load_tree(d):
    out = {}
    for dp, _, fns in os.walk(d):
        for fn in fns:
            p = os.path.join(dp, fn)
            rel = os.path.relpath(p, d).replace(os.sep, "/")
            if rel != ".mithnah-tree":
                with open(p, "rb") as f:
                    out[rel] = f.read()
    return out


def install(name, files, version):
    root = s.fresh_install(name, files, version)
    os.remove(os.path.join(root, "data", "config.json"))  # a first run
    return root


def log_of(root):
    return s.read(os.path.join(root, "update", "launcher.log"))


def stop(proc):
    subprocess.run(([s.ARGS.wine_bin] if s.ARGS.wine else []) + [s.ARGS.stopper], timeout=60)
    try:
        return proc.wait(timeout=60)
    except subprocess.TimeoutExpired:
        proc.kill()
        return None


def wait_for(cond, seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if cond():
            return True
        time.sleep(0.5)
    return cond()


def main():
    ap = argparse.ArgumentParser()
    for a in ("--app-dir", "--launcher", "--fake-app", "--stopper"):
        ap.add_argument(a, required=True)
    ap.add_argument("--wine", action="store_true")
    ap.add_argument("--wine-bin", default="wine")
    ap.add_argument("--work", default=None)
    s.ARGS = ap.parse_args()
    s.ARGS.work = s.ARGS.work or tempfile.mkdtemp(prefix="installed-it-")
    os.makedirs(s.ARGS.work, exist_ok=True)
    real = load_tree(s.ARGS.app_dir)
    size = ["--size", "1024x768"]

    root = install("i1-real", real, "1.0.0")
    wall = s.run_launcher(root, ["--launcher-hang-ms=9000", "--launcher-grace-ms=20000"] + size, background=True)
    time.sleep(45)
    log = log_of(root)
    s.check(wall.poll() is None and log.count("event=app.started") == 1 and "event=app.failed" not in log,
            "i1 the real wall outlives grace (20 s) and hang (9 s): one start, no failure in 45 s")
    cmd = ([s.ARGS.wine_bin] if s.ARGS.wine else []) + [os.path.join(root, "app", "mithnah.exe"), "--data-dir",
                                                        s.winpath(os.path.join(root, "data"))] + size
    try:
        rc = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=40).returncode
    except subprocess.TimeoutExpired:
        rc = None
    time.sleep(3)
    log = log_of(root)
    s.check(rc == 0 and wall.poll() is None and log.count("event=app.started") == 1 and "event=app.quit" not in log,
            "i2 a second start by hand ends with 0, the first goes on (rc=%s)" % rc)
    rc = stop(wall)
    s.check(rc == 0 and "event=app.failed" not in log_of(root), "i3 the stop request ends the launcher with 0 (rc=%s)" % rc)
    s.check(os.path.exists(os.path.join(root, "data", "time.json")), "i3 time.json written on quit")

    without_data = {k: v for k, v in real.items() if not k.startswith("content/data/")}
    arming = s.version_files("1.0.0", run_ms="800")
    for tag, files, healthy in (("i4", real, True), ("i5", without_data, False)):
        root = install(tag + "-update", arming, "1.0.0")
        s.stage(root, files, "2.0.0")
        wall = s.run_launcher(root, ["--launcher-trial-ms=30000"] + size, background=True)
        result = os.path.join(root, "update", "last-result.txt")
        wait_for(lambda: s.read(result) != "" or wall.poll() is not None, 90)
        text = s.read(result)
        if healthy:
            s.check("result confirmed\nversion 2.0.0" in text, "i4 the real app reported healthy, update confirmed: %r" % text)
        else:
            s.check("result rolled-back\nversion 2.0.0\nreason trial.no_healthy" in text, "i5 without content/data: rolled back: %r" % text)
        stop(wall) if wall.poll() is None else None

    # i6: the launcher runs app.old\ in place when a rename is blocked; the files are the same, only the folder differs
    root = install("i6-old", real, "1.0.0")
    os.rename(os.path.join(root, "app"), os.path.join(root, "app.old"))
    out = os.path.join(root, "log.csv")
    cmd = ([s.ARGS.wine_bin] if s.ARGS.wine else []) + [os.path.join(root, "app.old", "mithnah.exe"), "--data-dir",
                                                        s.winpath(os.path.join(root, "data")), "--exit-after-first-paint", "5", "--tick-log",
                                                        s.winpath(out)] + size
    rc = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=90).returncode
    logs = "".join(s.read(os.path.join(dp, f)) for dp, _, fs in os.walk(os.path.join(root, "data")) for f in fs if f.endswith(".log"))
    s.check(rc == 0 and os.path.exists(out + ".startup") and "missing" not in logs and "data:" not in logs, "i6 runs from app.old (rc=%s) %s" % (rc, logs[-400:]))

    # i7
    root = install("i7-takeover", real, "1.0.0")
    app_cmd = ([s.ARGS.wine_bin] if s.ARGS.wine else []) + [os.path.join(root, "app", "mithnah.exe"), "--data-dir",
                                                            s.winpath(os.path.join(root, "data"))] + size
    by_hand = subprocess.Popen(app_cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(8)
    running = by_hand.poll() is None
    wall = s.run_launcher(root, size, background=True)
    wait_for(lambda: by_hand.poll() is not None, 20)
    time.sleep(5)
    log = log_of(root)
    s.check(running and by_hand.poll() == 0 and wall.poll() is None and log.count("event=app.started") == 1 and "event=app.quit" not in log,
            "i7 the launcher's wall takes over from one started by hand (rc=%s)" % by_hand.poll())
    stop(wall)
    if by_hand.poll() is None:
        by_hand.kill()

    if s.ARGS.wine:
        root = install("i8-hung", real, "1.0.0")
        wall = s.run_launcher(root, ["--launcher-hang-ms=15000", "--launcher-grace-ms=20000"] + size, background=True)
        time.sleep(10)
        pids = subprocess.run(["pgrep", "-f", "i8-hung.*mithnah.exe"], capture_output=True, text=True).stdout.split()
        for pid in pids:
            os.kill(int(pid), signal.SIGSTOP)
        app_cmd[1] = os.path.join(root, "app", "mithnah.exe")
        app_cmd[3] = s.winpath(os.path.join(root, "data"))
        try:
            rc = subprocess.run(app_cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=12).returncode
        except subprocess.TimeoutExpired:
            rc = None
        s.check(len(pids) == 1 and rc == 0, "i8 a start by hand beside a frozen wall ends with 0 (rc=%s, frozen %s)" % (rc, pids))
        wait_for(lambda: log_of(root).count("event=app.started") == 2, 40)
        time.sleep(5)
        log = log_of(root)
        s.check("event=app.failed reason=hang" in log and log.count("event=app.started") == 2 and wall.poll() is None,
                "i8 the launcher kills the frozen wall and starts it again")
        stop(wall)

    print("%d failure(s)" % len(s.FAILS))
    return 1 if s.FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
