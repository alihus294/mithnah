#!/usr/bin/env python3
"""Acceptance run of the real product (PHASE7-ORDERS.md "Done" table, rulings 23, 115, 116, 120, 124-126): the real installer, the real launcher.exe and
the real mithnah.exe, on the Windows CI runner. Every step ends as pass, fail or WAITS FOR COMMIT 3 (it needs a switch the app does not have yet);
a waiting step never passes and never hides: it is listed in acceptance.md / acceptance.json and annotated, and `--require-all` turns it into a failure
(the final SHA's run).

    python tests/acceptance/acceptance.py --installer Mithnah-setup.exe --fake-app launcher_fake_app.exe --stopper launcher_stop_helper.exe \\
        --out out-acc --only install,ten-minutes   [--minutes 10] [--require-all]

Steps (--only takes a comma list; the CI job runs each as its own workflow step so one failure hides nothing):
  install        silent install WITHOUT /FIREWALL into the default folder (the product's own path); the install record says no rule
  mup-check      ruling 23: a full package of the INSTALLED tree is checked against it by tools/ci/mup_tool.py (and a one-byte change is refused)
  ten-minutes    installer + launcher + real app for --minutes: 0 kills, 0 restarts, splash hidden, healthy; and, while it runs:
  phone          pairing by CODE (ruling 116: read from the file the app writes under the test switch), method Auto shows five prayer cells and
                 events, city search answers, one command changes the wall
  city-weak      ruling 126: the first city search under the weak-PC cap; how long the UI thread was blocked
  kill-hang      the healthy app killed and hung (all threads suspended): the launcher restarts it each time; five failures in a row, its splash up in
                 every wait (ruling 829); then the technician's way out: the Task Manager over the splash, launcher.exe ended, nothing comes back
  splash-cases   ruling 850: another program's window beside the splash: (a) always on top when the healthy app is killed; (b) in front since before the
                 launcher started, with an app that never gets healthy. Checked: the splash is up, the launcher goes on, a splash shown again does not
                 take the foreground. What covers what is recorded only (ruling 849)
  front          after the app ends (killed, or gone with the restart code 76) the restarted wall stands in front, whole, over the taskbar and over a window
                 that was open, and F3 works without a click; a window opened over the running wall stays there; the splash fits the screen after a
                 change of resolution
  mid-apply      the launcher killed at three points of an apply (build, swap, trial): the next start completes or rolls back, app\\ is complete
  unarmed        a staged update that was never armed is not applied by a launcher restart
  bad-version    a version that never reports healthy rolls back by itself, is marked bad and is not applied again
  usb-full       a full package from a USB-style folder, applied with the real app, config intact          (waits for commit 3)
  feed-delta     a delta package from a local feed, applied with the real app, config intact               (waits for commit 3)
  no-firewall    ruling 120: a run without the firewall rule shows no dialog (screenshot), nothing listens beyond 127.0.0.1
  screens        Windows screenshots of the wall and its screens for the VIS review
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import traceback
from collections import Counter
from datetime import datetime

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "tests", "integration", "launcher"))
sys.path.insert(0, os.path.join(REPO, "tests", "integration", "app"))
sys.path.insert(0, os.path.join(REPO, "launcher", "splash"))
import run_scenarios as s  # noqa: E402
import run_installed as ri  # noqa: E402
import make_splash  # noqa: E402
import launcher_log as ll  # noqa: E402  (the launcher's event names, by its own table)
from lib import feed as feedlib, hooks, install_info, osx, pairing_ui, phone, report, seed, simtime  # noqa: E402
from lib import citycheck  # noqa: E402
from lib.citycheck import Probe, judge_window, longest_gap_ms, search_cities_retrying, stamps_ms  # noqa: E402,F401

SIZE = ["--size", "1920x1080"]
SHOT_SIZE = ["--size", "1280x720"]       # the screens stage: full-size window shots (ruling 157)
CLICK_SIZE = ["--size", "1024x576"]       # the stages that click (opening the pairing screen) need the whole window on a 1024x768 runner desktop
ALL_STEPS = ["install", "mup-check", "ten-minutes", "city-weak", "kill-hang", "splash-cases", "front", "mid-apply", "unarmed", "bad-version", "usb-full", "feed-delta",
             "no-firewall", "screens"]


# ---- helpers ---------------------------------------------------------------------------------------------------------------------------
class Ctx:
    pass


def poll(cond, seconds, step=0.01):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        try:
            if cond():
                return True
        except OSError:
            pass
        time.sleep(step)
    try:
        return bool(cond())
    except OSError:
        return False


def launcher_cmd(ctx, inst, data, extra, fast=False):
    cmd = ([ctx.wine_bin] if ctx.wine else []) + [os.path.join(inst, "launcher.exe"), "--launcher-data-dir=" + s.winpath(data)]
    if fast:
        cmd.append("--launcher-backoff-scale=10")
    return cmd + list(extra)


def start_launcher(ctx, inst, data, extra, fast=False):
    return subprocess.Popen(launcher_cmd(ctx, inst, data, extra, fast), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def stop_launcher(ctx, proc):
    """The installer's own stop request (the launcher ends the app and returns 0). Returns the launcher's exit code, None when it had to be killed."""
    if ctx.stopper:
        return ri.stop(proc)
    if osx.IS_WINDOWS:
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


def log_of(inst):
    return s.read(os.path.join(inst, "update", "launcher.log"))


def read_kv(path):
    out = {}
    try:
        with open(path, encoding="utf-8") as f:
            for line in f.read().splitlines():
                if "=" in line:
                    k, v = line.split("=", 1)
                    out[k.strip()] = v.strip()
    except OSError:
        pass
    return out


def journal_phase(root):
    m = re.search(r"^phase (\w+)", s.read(os.path.join(root, "update", "journal.txt")), re.M)
    return m.group(1) if m else None


def real_tree(ctx):
    """The real app's files (name -> bytes): the installed app\\ (or --app-dir). Under --wine without one: a synthetic tree of fake-app files and filler."""
    if ctx.app_dir:
        return ri.load_tree(ctx.app_dir)
    files = s.version_files("2.0.0", run_ms="3000", arm="0")
    for i in range(24):
        files["res/filler%02d.bin" % i] = os.urandom(1 << 20)
    return files


def build_of(stage):
    """'shipped' or 'acceptance': which build of the same SHA runs the stage (contract.json `builds`, ruling 135)."""
    return "acceptance" if stage in hooks.load_contract()["builds"]["acceptance"] else "shipped"


def prepare_build(ctx, stage):
    """Points ctx.inst at the tree the stage runs on. Shipped stages: the installed product. Acceptance stages: a COPY of that tree whose app\\mithnah.exe is
    the acceptance build's (everything else is byte-identical, which the windows job proves). Returns None, or the reason the stage cannot run."""
    ctx.inst = ctx.inst_shipped
    ctx.tree = "shipped"
    if build_of(stage) == "shipped":
        return None
    if not ctx.acc_exe:
        if ctx.wine:
            ctx.tree = "stand-in (Wine logic run)"
            return None
        return "this stage runs on the ACCEPTANCE build of the same SHA (ruling 135): pass --acceptance-exe"
    if not os.path.exists(os.path.join(ctx.inst_shipped, "launcher.exe")):
        return None            # nothing installed: the stage's own installed_ok() says so
    dst = os.path.join(ctx.work, "inst-acceptance")
    shutil.rmtree(dst, ignore_errors=True)
    shutil.copytree(ctx.inst_shipped, dst)
    shutil.copyfile(ctx.acc_exe, os.path.join(dst, "app", "mithnah.exe"))
    ctx.inst = dst
    ctx.tree = "acceptance build (a copy of the installed tree, only app\\mithnah.exe replaced)"
    return None


def refresh(ctx, app_dir=""):
    """What the app on disk can do and which version it is, looked at again before every step."""
    ctx.app_dir = app_dir or (os.path.join(ctx.inst, "app") if not ctx.wine else "")
    exe = os.path.join(ctx.inst, "app", "mithnah.exe")
    if not os.path.exists(exe) and app_dir:
        exe = os.path.join(app_dir, "mithnah.exe")
    ctx.caps = hooks.Capabilities(exe if os.path.exists(exe) else "")
    parts = (osx.installed_version(ctx.inst) or "1.0.0").split(".")
    ctx.version_new = ".".join(parts[:2] + [str(int(parts[2]) + 1)]) if len(parts) == 3 and parts[2].isdigit() else "9.9.9"


def installed_ok(ctx, st):
    if not os.path.exists(os.path.join(ctx.inst, "launcher.exe")):
        st.check(False, "the installed product is there (%s): run the install step first" % ctx.inst)
        return False
    return True


# ---- steps -----------------------------------------------------------------------------------------------------------------------------
def step_install(ctx, st):
    if not osx.IS_WINDOWS or ctx.wine:
        return st.skip("needs the real Windows installer run; use --install-dir to point the other steps at an existing tree")
    st.check(os.path.exists(ctx.installer), "the installer exists (%s)" % ctx.installer)
    rc = subprocess.run([ctx.installer, "/S"], timeout=300).returncode
    st.check(rc == 0, "silent install without /FIREWALL: exit code 0 (rc=%s)" % rc)
    for rel in ("launcher.exe", "app\\mithnah.exe", "uninstall.exe", "install-info.ini"):
        st.check(os.path.exists(os.path.join(ctx.inst, rel)), "installed: " + rel)
    info = read_kv(os.path.join(ctx.inst, "install-info.ini"))
    st.check(info.get("firewall") == "skipped", "install-info.ini firewall=skipped: this install has no firewall rule (got %r)" % info.get("firewall"))
    st.data["version"] = osx.installed_version(ctx.inst)


def copy_without_reserved(src, dst):
    """Copies the installed app\\ tree to `dst` WITHOUT the launcher's reserved files (a package may never carry them: the launcher writes .mithnah-tree itself).
    Which files are reserved is decided by the rule the app and mkupdate share (tools/update/mup.py check_path = core/update/path_rules.cpp
    validatePackagePath), not by a list here. Everything else is kept byte for byte. Returns the reserved relative paths found."""
    sys.path.insert(0, os.path.join(REPO, "tools", "update"))
    import mup
    shutil.rmtree(dst, ignore_errors=True)
    reserved = []
    for d, _dirs, files in os.walk(src):
        for f in files:
            full = os.path.join(d, f)
            rel = os.path.relpath(full, src).replace(os.sep, "/")
            if mup.check_path(rel) == "reserved launcher file name":
                reserved.append(rel)
                continue
            os.makedirs(os.path.dirname(os.path.join(dst, *rel.split("/"))), exist_ok=True)
            shutil.copyfile(full, os.path.join(dst, *rel.split("/")))
    os.makedirs(dst, exist_ok=True)
    return reserved


def mup_tree_copy(ctx, st, installed_app):
    """The tree a package is built from and compared with in mup-check: the installed tree without the launcher's reserved files."""
    dst = os.path.join(ctx.work, "mup-tree")
    reserved = copy_without_reserved(installed_app, dst)
    st.check(reserved == [".mithnah-tree"], "the installed tree holds exactly one launcher-reserved file, left out of the package (found %s)" % reserved)
    st.check(os.path.isdir(dst), "the rest of the installed tree is copied for the package")
    return dst if os.path.isdir(dst) else None


def step_mup_check(ctx, st):
    if ctx.wine:
        return st.skip("the stand-in tree under Wine is not a real staged tree (the windows job runs this on the real one)")
    if not installed_ok(ctx, st):
        return
    app = mup_tree_copy(ctx, st, os.path.join(ctx.inst, "app"))
    if app is None:
        return
    key_dir = tempfile.mkdtemp(prefix="acc-key-")
    try:
        kg = subprocess.run([sys.executable, "-I", os.path.join(REPO, "tools", "update", "keygen.py"), "--out-dir", key_dir, "--name", "acc-throwaway"],
                            capture_output=True, text=True)
        st.check(kg.returncode == 0, "throwaway signing key made (outside the work tree)")
        pkg = os.path.join(ctx.out, "installed-full.mup")
        ver = ctx.version_new
        r = subprocess.run([sys.executable, os.path.join(REPO, "tools", "update", "mkupdate.py"), "full", "--app-dir", app, "--version", ver, "--out", pkg,
                            "--key", os.path.join(key_dir, "acc-throwaway.key")], capture_output=True, text=True)
        st.check(r.returncode == 0, "mkupdate full of the installed tree (version %s) %s" % (ver, (r.stderr or r.stdout)[-300:] if r.returncode else ""))
        r = subprocess.run([sys.executable, os.path.join(REPO, "tools", "ci", "mup_tool.py"), "check", pkg, app], capture_output=True, text=True)
        st.check(r.returncode == 0, "mup_tool check: the package rebuilds exactly the installed tree (rc=%s) %s" % (r.returncode, r.stdout[-200:]))
        copy = os.path.join(ctx.work, "mup-tamper")
        shutil.rmtree(copy, ignore_errors=True)
        shutil.copytree(app, copy)
        with open(os.path.join(copy, "mithnah.exe"), "ab") as f:
            f.write(b"x")
        r = subprocess.run([sys.executable, os.path.join(REPO, "tools", "ci", "mup_tool.py"), "check", pkg, copy], capture_output=True, text=True)
        st.check(r.returncode == 1, "a one-byte change is refused (rc=%s)" % r.returncode)
        shutil.rmtree(copy, ignore_errors=True)
    finally:
        shutil.rmtree(key_dir, ignore_errors=True)


def wall_window(ctx, extra_pid=None):
    """(hwnd, client rect) of the wall's window (Windows)."""
    pids = set(ri.wall_pids(ctx.inst)) | ({extra_pid} if extra_pid else set())
    for pid, _title, hwnd in osx.visible_windows():
        if pid in pids:
            r = osx.client_rect(hwnd)
            if r and r[2] > 300:
                return hwnd, r
    return None, None


def open_pairing_screen(ctx, st, pf, timeout=60, wait_s=8.0):
    """The pairing file exists only while the pairing screen is open (7-INT): open it through the floating menu, as an operator would."""
    if not (osx.IS_WINDOWS and not ctx.wine):
        return os.path.exists(pf)
    t_start = time.monotonic()
    end = t_start + timeout
    hwnd = rect = None
    while time.monotonic() < end and not rect:
        hwnd, rect = wall_window(ctx)
        time.sleep(0.5)
    t_window = time.monotonic() - t_start
    if not rect:
        osx.desktop_screenshot(os.path.join(ctx.shots, "pairing-no-window.png"))
        st.check(False, "the wall's window was found to open the pairing screen (waited %.0f s; windows: %s)" % (t_window, [(p, t) for p, t, _ in osx.visible_windows()][:12]))
        return False
    osx.bring_to_front(hwnd)
    t_open = time.monotonic()
    layout = pairing_ui.open_pairing(rect, osx.click, pf, lambda: osx.press_key(hwnd, 0x1B), wait_s=wait_s, press=lambda k: osx.press_named_key(hwnd, k))
    took = time.monotonic() - t_open
    if layout is None:
        osx.desktop_screenshot(os.path.join(ctx.shots, "pairing-not-opened.png"))
    st.check(layout is not None, "the pairing screen was opened through the floating menu, keys first (window %dx%d, menu layout %s)" % (rect[2], rect[3], layout))
    st.note("pairing screen: window found after %.1f s, the menu keys (then clicks) to the pairing file took %.1f s (waits of %.0f s per menu layout)" % (t_window, took, wait_s))
    st.data["pairing_open_s"] = round(took, 1)
    return layout is not None


def pair_phone(ctx, st, data, timeout=60, open_wait=8.0):
    """Opens the pairing screen, learns the code from the pairing file (ruling 116; 7-INT writes it only while that screen is open) and pairs.
    Returns a Phone, or None after st.waits() / a failed check."""
    if not ctx.caps.has("test_hooks"):
        st.waits(str(hooks.Waits(ctx.caps.missing("test_hooks"), "pairing by code needs the test switch (ruling 116)")))
        return None
    pf = ctx.caps.pairing_file(data)
    if not open_pairing_screen(ctx, st, pf, timeout, open_wait) and not os.path.exists(pf):
        return None
    info = {}
    for _ in range(20):
        try:
            with open(pf, encoding="utf-8") as f:
                info = json.load(f)
            break
        except (OSError, ValueError):
            time.sleep(0.2)
    if "code" not in info:
        st.check(False, "the pairing file %s holds a code (got %s)" % (pf, info))
        return None
    ph = phone.Phone(info.get("host", "127.0.0.1"), info["port"])
    ph.pair_by_code(info["code"])
    st.check(ph.device_token is not None, "paired by the code read from the pairing file")
    return ph


def phone_checks(ctx, st, data):
    ph = pair_phone(ctx, st, data)
    if ph is None:
        return
    try:
        snap = ph.snapshot or {}
        d = snap.get("dashboard", {})
        cells = phone.five_prayer_cells(snap)
        st.check(d.get("method", {}).get("id") == "Auto", "method Auto (got %r)" % d.get("method"))
        st.check(len(cells) == 5, "five prayer cells with a time each (%s)" % ", ".join(cells))
        st.check(isinstance(d.get("eventsToday"), list) and isinstance(d.get("upcoming"), list), "events are listed (today %d, upcoming %d)" %
                 (len(d.get("eventsToday") or []), len(d.get("upcoming") or [])))
        t0 = time.monotonic()
        r, busy = search_cities_retrying(ph, "القطيف", 10)   # the list is read in the background since the pairing: the first tap may be told to wait
        items = r.get("payload", {}).get("items", []) if r.get("type") == "location.cities" else []
        st.check(len(items) > 0, "city search answers (%d result(s), %.0f ms, %d busy answer(s) first)" % (len(items), (time.monotonic() - t0) * 1000, len(busy)))
        # one command that changes the wall: the announcement, then the wall's own dashboard says so
        text = "اختبار القبول %d" % int(time.time())
        r = ph.request("announcement.set", {"text": text, "enabled": True})
        st.check(r.get("type") == "ack", "announcement.set answered with ack (%s)" % r.get("type"))
        ph.drain(0.5)
        snap2 = ph.refresh() or {}
        got = snap2.get("dashboard", {}).get("announcement", {})
        st.check(got.get("text") == text and got.get("enabled") is True, "the wall's dashboard shows the new announcement")
        ph.request("announcement.set", {"text": "", "enabled": False})
    finally:
        ph.close()


def step_ten_minutes(ctx, st):
    if not installed_ok(ctx, st):
        return
    minutes = ctx.minutes
    data = os.path.join(ctx.work, "ten-data")
    shutil.rmtree(data, ignore_errors=True)
    seed.write(data)
    tick = os.path.join(data, "tick.csv")
    extra = CLICK_SIZE + ["--tick-log", s.winpath(tick)] + ctx.caps.test_args()
    install_info.set_firewall(ctx.inst, "ok")   # ruling 136: what the installer writes when its firewall step succeeded (run_installed.py does the same)
    st.note("install-info.ini firewall=ok written for this run (ruling 136); the no-firewall stage runs without it")
    base_len = len(log_of(ctx.inst))          # launcher.log keeps the history of earlier steps: only what this run adds counts
    base_started = 0
    t0 = time.monotonic()
    proc = start_launcher(ctx, ctx.inst, data, extra)
    splash_seen = splash_gone = None
    phone_done = False
    phone_step = ctx.report.begin("phone", "Phone: pairing by code, method Auto, five cells, events, city search, one command")
    app_started_at = None
    sample_end = t0 + minutes * 60
    next_sample = t0
    try:
        while time.monotonic() < sample_end:
            now = time.monotonic()
            if proc.poll() is not None:
                st.check(False, "the launcher is still running after %.0f s (it ended with %s)" % (now - t0, proc.returncode))
                break
            if app_started_at is None and ll.app_starts(log_of(ctx.inst)[base_len:]) > base_started:
                app_started_at = now
            if osx.IS_WINDOWS and not ctx.wine and splash_gone is None:
                mine = [w for w in osx.visible_windows() if w[0] == proc.pid]
                if mine and splash_seen is None:
                    splash_seen = now
                if splash_seen is not None and not mine:
                    splash_gone = now
            if not phone_done and not ctx.skip_phone and now - t0 >= min(60, minutes * 18):
                phone_done = True
                try:
                    phone_checks(ctx, phone_step, data)
                except Exception as e:   # a protocol or socket error is a failed check, not a crash of the run
                    phone_step.check(False, "phone steps ran without an error (%s: %s)" % (type(e).__name__, e))
            if now >= next_sample:
                next_sample = now + 30
                log = log_of(ctx.inst)[base_len:]
                if ll.shows_kill_or_restart(log):
                    st.note("launcher.log shows a failure at %.0f s" % (now - t0))
                    break
            time.sleep(0.25)
    finally:
        rc = stop_launcher(ctx, proc)
    if ctx.skip_phone:
        phone_step.skip("not driven here (--skip-phone: under Wine nobody clicks the pairing screen open; the Windows job runs it)")
    elif not phone_done:
        phone_step.check(False, "the phone steps ran (the run ended before the 60 s mark)")
    ctx.report.end(phone_step)
    log = log_of(ctx.inst)[base_len:]
    st.check(rc == 0, "the stop request ended the launcher with 0 (rc=%s)" % rc)
    st.check(ll.app_starts(log) - base_started == 1, "the app was started once (starts: %d)" % (ll.app_starts(log) - base_started))
    st.check(not ll.shows_kill_or_restart(log) and not ll.shows_start_failure(log),
             "0 kills and 0 restarts in launcher.log over %.0f minutes" % minutes)
    if osx.IS_WINDOWS and not ctx.wine:
        st.check(splash_seen is not None, "the splash was seen")
        gone_after = (splash_gone - app_started_at) if (splash_gone and app_started_at) else None
        st.check(gone_after is not None and gone_after <= 14, "the splash was hidden by the healthy signal: gone %s s after the app started (the 15 s fallback comes later)" %
                 ("%.1f" % gone_after if gone_after is not None else "never"))
        st.data["splash_hidden_s_after_start"] = gone_after
    else:
        st.note("splash and healthy are only observable on real Windows")
    ex = read_kv(tick + ".exit")
    st.data["tick_exit"] = ex
    st.note("tick log: %s" % ex)
    if ctx.wine and not ctx.app_dir_arg:
        st.note("stand-in tree under Wine: the fake app writes no tick log, so its .startup/.exit files are not checked")
    else:
        st.check(bool(ex), "the app wrote its .exit file (a clean quit)")
        st.check(os.path.exists(tick + ".startup"), "the app wrote its .startup file (first paint reached)")


APP_PORTS = tuple(range(3100, 3110))   # the app's own range: RemoteServer tries 3100 and the next nine when a port is taken


def _cold_connections(host, port, token, seconds):
    """Two connections of the paired device, each authenticated with auth.resume (the app was just restarted, so its server may need a moment, and it may
    come back on another port of its own range 3100-3109 when the old one was still taken). The old port is tried first. Both connections use one port."""
    ports = [port] + [p for p in APP_PORTS if p != port]
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        for p in ports:
            if time.monotonic() >= end:
                break
            opened = []
            try:
                for _ in range(2):
                    ph = phone.Phone(host, p)
                    opened.append(ph)
                    ph.resume(token)
                return opened
            except (OSError, phone.PhoneError):
                for ph in opened:
                    ph.close()
        time.sleep(0.5)
    return None


CITY_LIST_READY = re.compile(r"^(\S+)\s.*event=city\.list result=ready ms=(\d+) cpu_ms=(-?\d+)")


def city_list_reads(data_dir):
    """What the wall logged about reading its city list: [(utc stamp, ms, cpu_ms)] oldest first, from every mithnah*.log under `data_dir`. `ms` is
    the read's own wall-clock time on its worker thread, `cpu_ms` its CPU time (-1: the platform could not say)."""
    out = []
    for root, _dirs, files in os.walk(data_dir):
        for name in files:
            if not (name.startswith("mithnah") and name.endswith(".log")):
                continue
            try:
                with open(os.path.join(root, name), encoding="utf-8", errors="replace") as f:
                    for line in f:
                        m = CITY_LIST_READY.match(line)
                        if m:
                            out.append((m.group(1), int(m.group(2)), int(m.group(3))))
            except OSError:
                pass
    return sorted(out)


def _cold_search_pass(host, port, token, perf=time.perf_counter, connect_s=120, probe_kwargs=None, min_window_s=0.0):
    """The app has just been (re)started: the phone and the probe come back with auth.resume and the city search goes out at once, nothing in the list
    yet. Returns None when the connections did not come back, else a dict: first_sent_ok, items (the search's result list), search_ms, busy (the
    retryAfterSec of every Busy), busy_at (the first Busy's time or None), probe, w0, w1, s0 (all perf_counter)."""
    conns = _cold_connections(host, port, token, connect_s)
    if conns is None:
        return None
    phone2, probe_ph2 = conns
    probe2 = Probe(probe_ph2, **(probe_kwargs or {}))
    probe2.start()
    first_sent_ok = probe2.first_sent.wait(10)
    s0 = perf()
    busy_at = []
    rc, busyc = search_cities_retrying(phone2, "القطيف", 10, on_busy=lambda t, sec: busy_at.append(t))
    rs_end = perf()
    w0 = probe2.first_sent_at if probe2.first_sent_at is not None else s0
    if perf() - w0 < min_window_s:      # a search answered at once still leaves a window long enough to judge
        time.sleep(min_window_s - (perf() - w0))
    w1 = perf()
    probe2.stop()
    probe2.join(timeout=15)
    probe_ph2.close()
    phone2.close()
    items = rc.get("payload", {}).get("items", []) if rc.get("type") == "location.cities" else []
    return {"first_sent_ok": first_sent_ok, "items": items, "search_ms": round((rs_end - s0) * 1000), "busy": busyc, "busy_at": busy_at[0] if busy_at else None,
            "probe": probe2, "w0": w0, "w1": w1, "s0": s0}


def _cold_data(r, j):
    """The artifact of one cold pass."""
    probe, w0 = r["probe"], r["w0"]
    return {"city_search_ms": r["search_ms"], "busy_shown": len(r["busy"]), "busy_retry_after_sec": r["busy"], "probe_interval_ms": round(probe.interval * 1000),
            "probe_error": probe.error, "window": j, "stamps_ms_after_window_start": stamps_ms(probe.stamps, w0),
            "window_ms": [0, round((r["w1"] - w0) * 1000)], "search_sent_at_ms": round((r["s0"] - w0) * 1000)}


def _report_window(st, label, probe, w0, w1, first_busy_at, gate):
    """Judges one probe window and puts it in the report. `gate`: a hard check (a pass that is not measured fails and says so), else notes only.
    Returns the judged dict."""
    j = judge_window(probe.stamps, w0, w1, probe.error, first_busy_at)
    if j["measured"]:
        text = "%s: the longest silence of the wall's UI thread was about %d ms (%d answered probes in a %d ms window; limit %d ms)" % (
            label, j["gap_ms"], j["answers"], j["window_ms"], citycheck.MAX_GAP_MS)
        if gate:
            st.check(j["gap_ms"] <= citycheck.MAX_GAP_MS, text)
        else:
            st.note(text)
    else:
        text = "%s: NOT MEASURED, %s" % (label, j["reason"])
        if gate:
            st.check(False, text)
        else:
            st.note(text)
    return j


def _reads_text(reads):
    """city_list_reads lines as one sentence for a note."""
    if not reads:
        return "(no 'event=city.list result=ready' line in the wall's log)"
    return "; ".join("%d ms wall clock%s" % (ms, "" if cpu < 0 else ", %d ms CPU" % cpu) for _stamp, ms, cpu in reads)


def _judge_uncapped(r, reads, clocks):
    """The uncapped cold pass: `r` from _cold_search_pass, `reads` the wall's logged reads of this run (city_list_reads), `clocks` one (epoch, perf) pair
    from citycheck.sync_clocks(). The read is the last logged one; its end is its log stamp and its length the logged ms (citycheck.place_read)."""
    probe = r["probe"]
    if reads:
        stamp, ms, _cpu = reads[-1]
        start, end = citycheck.place_read(stamp, ms, clocks[0], clocks[1])
    else:
        ms, start, end = None, 0.0, 0.0
    return citycheck.judge_read(probe.stamps, probe.intervals, r["w0"], r["w1"], ms, start, end, probe.error, r["busy_at"])


def _check_uncapped(st, j):
    """The hard checks of the uncapped cold pass (ruling 506). Not measured fails, and says why."""
    if not st.check(j["measured"], "uncapped cold pass: measured (%s)" % (j["reason"] or "%d probe(s) sent inside the read of %d ms, %d answers in %d ms" % (
            j["probes_inside_read"], j["read_ms"], j["answers"], j["window_ms"]))):
        return
    st.check(not j["slow"], "uncapped cold pass: every probe sent inside the read (%d, the slowest answered in %s ms) was answered within %d ms%s" % (
        j["probes_inside_read"], j["max_latency_ms"], citycheck.READ_ANSWER_MS, "" if not j["slow"] else "; late: %s" % j["slow"]))
    st.check(j["gap_ms"] <= citycheck.MAX_GAP_MS, "uncapped cold pass: the longest silence of the wall's UI thread was about %d ms in a %d ms window (limit %d ms)" % (
        j["gap_ms"], j["window_ms"], citycheck.MAX_GAP_MS))


def step_city_weak(ctx, st):
    if not (osx.IS_WINDOWS and not ctx.wine):
        return st.skip("needs the Windows Job Object cap of tools/ci/capped-run.ps1 (real Windows only)")
    if not installed_ok(ctx, st):
        return
    if not ctx.caps.has("test_hooks"):
        return st.waits(str(hooks.Waits(ctx.caps.missing("test_hooks"), "the city search is sent by a paired phone (ruling 116)")))
    install_info.set_firewall(ctx.inst, "ok")   # ruling 136
    data = os.path.join(ctx.work, "weak-data")
    shutil.rmtree(data, ignore_errors=True)
    seed.write(data)
    stop_file, pid_file = os.path.join(ctx.work, "weak.stop"), os.path.join(ctx.work, "weak.pid")
    tick = os.path.join(data, "tick.csv")
    argline = subprocess.list2cmdline(["--launcher-data-dir=" + data] + CLICK_SIZE + ["--tick-log", tick] + ctx.caps.test_args())

    def launch(uncapped=False):
        for p in (stop_file, pid_file, tick + ".startup", tick + ".exit"):
            if os.path.exists(p):
                os.remove(p)
        # uncapped: the same job, one core and 512 MB, but no hard CPU cap (-CpuPercentOfOneCore 0)
        return subprocess.Popen(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", os.path.join(REPO, "tools", "ci", "capped-run.ps1"),
                                 "-Exe", os.path.join(ctx.inst, "launcher.exe"), "-ArgumentLine", argline, "-StopFile", stop_file, "-PidFile", pid_file]
                                + (["-CpuPercentOfOneCore", "0"] if uncapped else []))

    def shut_down(proc):
        open(stop_file, "w").close()
        try:
            proc.wait(timeout=60)
        except subprocess.TimeoutExpired:
            proc.kill()
        subprocess.run(["taskkill", "/F", "/IM", "mithnah.exe"], capture_output=True)
        subprocess.run(["taskkill", "/F", "/IM", "launcher.exe"], capture_output=True)

    perf = time.perf_counter   # Windows' time.monotonic() ticks every 15.6 ms
    ps = launch()
    try:
        st.check(poll(lambda: os.path.exists(pid_file), 60, 0.25), "the launcher runs inside the cap (one core, 10% of it, 512 MB)")
        if not os.path.exists(pid_file):
            return
        st.check(poll(lambda: os.path.exists(tick + ".startup"), 120, 0.5), "the app reached its first paint under the cap")
        time.sleep(5)
        ph = pair_phone(ctx, st, data, timeout=120, open_wait=60.0)     # under the cap every click takes its time: wait up to a minute per menu layout
        if ph is None:
            return
        host, port, token = ph.host, ph.port, ph.device_token
        pair_done = perf()

        # ---- normal pass (ruling 470): pairing, then the first search a second later
        probe_ph = phone.Phone(host, port)               # a second connection of the same device: it measures how long the wall's thread is busy
        probe_ph.resume(token)
        probe = Probe(probe_ph)
        probe.start()
        st.check(probe.first_sent.wait(10), "the probe on its own connection started asking (at most 8 a second)")
        time.sleep(1.0)
        t0 = perf()
        busy_at = []
        r, busy = search_cities_retrying(ph, "القطيف", 10, on_busy=lambda t, sec: busy_at.append(t))
        t1 = perf()
        time.sleep(0.5)
        t2 = perf()
        r2, busy2 = search_cities_retrying(ph, "القطيف", 10)    # the same search again, the list now in memory
        t3 = perf()
        time.sleep(1.0)
        probe.stop()
        probe.join(timeout=15)
        items = r.get("payload", {}).get("items", []) if r.get("type") == "location.cities" else []
        warm_items = r2.get("payload", {}).get("items", []) if r2.get("type") == "location.cities" else []
        search_ms, warm_ms = round((t1 - t0) * 1000), round((t3 - t2) * 1000)
        j1 = judge_window(probe.stamps, t0, t1, probe.error, busy_at[0] if busy_at else None)
        j2 = judge_window(probe.stamps, t2, t3, probe.error)
        st.data["city_normal"] = {"city_search_ms": search_ms, "warm_search_ms": warm_ms, "busy_shown": len(busy), "busy_retry_after_sec": busy,
                                  "probe_interval_ms": round(probe.interval * 1000), "probe_error": probe.error, "first_search": j1, "warm_search": j2,
                                  "window_first_ms": [0, search_ms], "window_warm_ms": [round((t2 - t0) * 1000), round((t3 - t0) * 1000)],
                                  "stamps_ms_after_first_search_sent": stamps_ms(probe.stamps, t0)}
        st.check(len(items) > 0, "the first city search under the cap answered (%d result(s)) in %d ms" % (len(items), search_ms))
        st.check(search_ms <= 3000, "the first city search (pairing, then the search a second later; Busy retries included) took at most 3000 ms (%d ms)" % search_ms)
        st.note("a Busy was %s in the normal flow (pairing, then a search %.1f s later): %d busy answer(s), retryAfterSec %s"
                % ("SHOWN" if busy else "never shown", t0 - pair_done, len(busy), busy))
        st.check(len(warm_items) > 0 and not busy2, "the second city search answered at once (%d result(s), %d busy answer(s))" % (len(warm_items), len(busy2)))
        st.check(warm_ms <= 250, "a warm city search (34,277 rows, under the cap) took at most 250 ms from send to its own reply (%d ms; the limit is not raised)" % warm_ms)
        for label, j in (("first city search", j1), ("warm city search", j2)):   # notes, not gates (ruling 470)
            if j["measured"]:
                st.note("normal pass, %s: the wall's UI thread was silent at most %d ms (%d answered probes in %d ms)" % (label, j["gap_ms"], j["answers"], j["window_ms"]))
            else:
                st.note("normal pass, %s: NOT MEASURED, %s" % (label, j["reason"]))
        probe_ph.close()
        ph.close()

        # ---- cold pass (ruling 469): the app is stopped and started again, no pairing screen is opened, the phone and the probe come back with
        # auth.resume, and the search goes out at once with nothing in the list yet.
        # What this pass can and cannot say (ruling 505, CI run 50292183779 on f814995): under this cap the whole process stands still whenever its CPU
        # budget for the interval is spent, so the read of the list silenced the wall for 0.8 s here (798 ms; its CPU time is an estimate until the
        # city.list line of the wall's log is read), and a process of ours in the same job that burned 109 ms of CPU silenced the IDLE wall twice, for
        # 490 and 469 ms. With the cap removed the probe saw 0-1 ms. The probe's silence under the cap is therefore the cap's, not the UI thread's, and is
        # recorded as a note; no latency under about 1 s can be measured under this cap, by any step. (The 1078 ms of 1.0.0 was measured under the same
        # cap: that it was mostly this standstill is an inference, not measured on 1.0.0; what a real weak PC shows is unknown from CI.) The hard
        # limits here are the total time and the number of Busy answers. The UI thread itself is judged by the uncapped pass below.
        reads_before = len(city_list_reads(data))
        shut_down(ps)
        ps = launch()
        st.check(poll(lambda: os.path.exists(pid_file), 60, 0.25), "the launcher runs again inside the cap (cold pass)")
        st.check(poll(lambda: os.path.exists(tick + ".startup"), 120, 0.5), "the app reached its first paint again under the cap (cold pass)")
        r = _cold_search_pass(host, port, token, perf)
        if not st.check(r is not None, "the phone and the probe came back with auth.resume (cold pass)"):
            return
        st.check(r["first_sent_ok"], "the cold probe started asking")
        cold_items, cold_ms, busyc, probe2, w0, w1 = r["items"], r["search_ms"], r["busy"], r["probe"], r["w0"], r["w1"]
        jc = judge_window(probe2.stamps, w0, w1, probe2.error, r["busy_at"])
        st.data["city_cold"] = _cold_data(r, jc)
        reads = city_list_reads(data)[reads_before:]
        st.data["city_cold"]["city_list_read_logged"] = reads
        st.check(len(cold_items) > 0, "the cold city search answered with items (%d)" % len(cold_items))
        st.check(cold_ms <= 5000, "the cold city search (Busy retries included) took at most 5000 ms (%d ms)" % cold_ms)
        st.check(len(busyc) <= 2, "the cold city search was told Busy at most twice (%d time(s))" % len(busyc))
        st.note("cold pass: %d Busy answer(s), retryAfterSec %s, city search %d ms" % (len(busyc), busyc, cold_ms))
        st.note("cold pass (capped): the wall's log says the city list read took %s" % _reads_text(reads))
        jcap = _report_window(st, "cold pass (capped)", probe2, w0, w1, r["busy_at"], False)
        st.note("cold pass (capped): the probe's longest silence%s is the cap's standstill, not the UI thread's; recorded, not a gate (ruling 505; run 50292183779 on "
                "f814995 measured 798 ms here and 0-1 ms with the cap off)" % (" (%d ms)" % jcap["gap_ms"] if jcap["measured"] else ""))

        # ---- cold pass with no CPU cap (ruling 505/506): the same job (one core, 512 MB), the same restart and auth.resume and search at once, only the
        # hard CPU cap is gone. This is where the UI thread is judged: the read's own duration and time come from the wall's log, the probe asks every
        # 60 ms for the first 2.4 s, every probe sent inside the read must be answered within 20 ms, and no silence over 250 ms anywhere.
        reads_before = len(city_list_reads(data))
        shut_down(ps)
        ps = launch(True)
        st.check(poll(lambda: os.path.exists(pid_file), 60, 0.25), "the launcher runs again with no CPU cap (one core, 512 MB; uncapped cold pass)")
        st.check(poll(lambda: os.path.exists(tick + ".startup"), 90, 0.5), "the app reached its first paint again with no CPU cap (uncapped cold pass)")
        r = _cold_search_pass(host, port, token, perf, connect_s=60, min_window_s=1.0,
                              probe_kwargs={"fast_interval": citycheck.FAST_INTERVAL_S, "fast_s": citycheck.FAST_PHASE_S})
        if not st.check(r is not None, "the phone and the probe came back with auth.resume (uncapped cold pass)"):
            return
        clocks = citycheck.sync_clocks()
        reads = city_list_reads(data)[reads_before:]
        ju = _judge_uncapped(r, reads, clocks)
        st.data["city_cold_uncapped"] = _cold_data(r, ju)
        st.data["city_cold_uncapped"].update({"city_list_read_logged": reads, "judged": ju, "probe_intervals_ms": [round(x * 1000) for x in r["probe"].intervals]})
        st.check(len(r["items"]) > 0, "the uncapped cold city search answered with items (%d)" % len(r["items"]))
        st.note("uncapped cold pass: city search %d ms, %d Busy answer(s) %s; the wall's log says the city list read took %s"
                % (r["search_ms"], len(r["busy"]), r["busy"], _reads_text(reads)))
        _check_uncapped(st, ju)
    finally:
        shut_down(ps)


def backoff_of(log, failures, now):
    """(start, length) in seconds of the wait after failure number `failures` in a row, from the launcher's own line; or None. The stamp of the line is the
    PC's local time without a zone, and every zone is a whole number of quarter hours off: the line is read within seconds, so its age is what is left."""
    for line in reversed(ll.lines(log, "backoff")):
        m = re.search(r"^(\S+) .*\bms=(\d+) failures=%d$" % failures, line)
        if m:
            stamp = datetime.strptime(m.group(1) + "+0000", "%Y-%m-%dT%H:%M:%S.%f%z").timestamp()
            return now - ((now - stamp + 450) % 900 - 450), int(m.group(2)) / 1000.0
    return None


def watch_wait(read_log, splash_up, failures, timeout, during=None, clock=time.time, sleep=time.sleep):
    """Watch the launcher's wait after failure number `failures`: -> (length in seconds, [was the splash up, ...]); (None, []) when it never came.
    Only a look inside the wait counts: the launcher puts the splash up before it starts the app, so one taken a moment late would prove nothing.
    `during` runs once, after the first look; the watch ends there when it returns True."""
    end = clock() + timeout
    wait = None
    while wait is None and clock() < end:
        wait = backoff_of(read_log(), failures, clock())
        if wait is None:
            sleep(0.05)
    if wait is None:
        return None, []
    seen = []
    while clock() < wait[0] + wait[1]:
        up = splash_up()
        if clock() >= wait[0] + wait[1]:
            break
        seen.append(up)
        if during and during():
            break
        during = None
        sleep(0.05)
    return wait[1], seen


def point_of(pid, size, shown_at):
    """A point of the screen at which a window of `pid` is seen, the corners first; None when something else covers all that is looked at."""
    xs, ys = ([int(n * k / 20) for k in (1, 19, 4, 16, 7, 13, 10)] for n in size)
    return next(((x, y) for x in xs for y in ys if shown_at(x, y)[0] == pid), None)


def check_click(st, click, in_front, manager, still_waiting, beside):
    """A click on the splash leaves the Task Manager in front: the foreground window, the one that has the keyboard, is still its own. Only a click inside
    the wait says anything: a next start puts the app in front of both, so a wait that ended meanwhile is said and fails."""
    if not beside:
        return st.check(False, "INCONCLUSIVE: no point of the splash is seen beside the Task Manager, nothing was clicked")
    if not still_waiting():
        return st.check(False, "INCONCLUSIVE: the wait ended before the click on the splash")
    click(*beside)
    time.sleep(0.5)
    pid, exe = in_front()
    if not still_waiting():
        return st.check(False, "INCONCLUSIVE: the wait ended during the click on the splash (in front: '%s')" % exe)
    return st.check(pid == manager, "a click on the splash beside the Task Manager, at %s, leaves it in front (in front: '%s')" % (beside, exe or "no window"))


def words_on_the_splash(screenshot, strips=make_splash.STRIPS):
    """What a screenshot of the splash (below 1440 lines: pixels one to one) shows where the words stand: the name of the strip it matches pixel for pixel
    ("wait", "retry"), "other" (something is there, but no strip), "none" (only the background), or "no strip" (the PNGs are not made yet)."""
    w, h, rows = make_splash.read_png(screenshot)
    top = (h - make_splash.H) // 2 + make_splash.H   # the picture's lower edge; its last lines are background
    strips = [(name, os.path.join(strips, "splash-strip-%s.png" % name)) for name in ("wait", "retry")]
    if not all(os.path.exists(path) for _, path in strips):
        return "no strip"
    below = rows[top:]
    for name, path in strips:
        sw, sh, strip = make_splash.read_png(path)
        left, gap = (w - sw) // 2, make_splash.GAP
        if left >= 0 and gap + sh <= len(below) and [row[left:left + sw] for row in below[gap:gap + sh]] == strip:   # whatever stands beside it (a taskbar)
            return name
    return "none" if all(pixel == make_splash.BG for row in below for pixel in row) else "other"


def check_words(st, screenshot, strips=make_splash.STRIPS):
    """The fourth wait is the first with the second text (ruling 831): pixel for pixel, nothing less passes. A person looks at the picture as well,
    whatever this says (ruling 832)."""
    shown = words_on_the_splash(screenshot, strips) if screenshot else "no screenshot"
    st.check(shown == "retry", "wait 4: the words below the minaret are the second text (the screenshot shows: %s)" % shown)
    if shown == "other":
        st.note("wait 4: something is there, but not pixel for pixel one of the two texts: open splash-wait-4.png")


def end_leftovers(ctx, managers_before, inst=None):
    """Whatever became of kill-hang: no Task Manager of its own and no wall of this installation (`inst`: of another one) stays behind for the next steps.
    `managers_before` None: the stage opens no Task Manager, so none is its to end. -> what was ended."""
    managers = [] if managers_before is None else [pid for pid in osx.pids_of("taskmgr.exe") if pid not in managers_before]
    left = [("taskmgr.exe", pid) for pid in managers] + [("mithnah.exe", pid) for pid in ri.wall_pids(inst or ctx.inst)]
    for _, pid in left:
        try:
            osx.kill_pid(pid, ctx.wine)
        except OSError:
            pass   # gone by itself
    return left


def launcher_window_up(pid):
    return any(w[0] == pid for w in osx.visible_windows())


def healthy_start(ctx, st, launcher, started, want):
    """The process ids of start number `want`, once it has sent its healthy signal: only then is the splash gone."""
    ok = poll(lambda: started() >= want and not launcher_window_up(launcher), 90, 0.25)
    pids = ri.wall_pids(ctx.inst)
    st.check(ok and started() == want and len(pids) == 1 and not launcher_window_up(launcher), "start %d: the app is healthy and the splash is gone (%s)" % (want, pids))
    st.note("start %d: in front is '%s'" % (want, osx.foreground()[1]))   # a note: whether the restarted app has the keyboard is not decided here
    return pids


def _counted(values, nothing):
    return ", ".join("%s (%d)" % (value or nothing, n) for value, n in Counter(values).most_common())


def check_wait(st, launcher, read_log, failures, timeout, during=None, recorded=""):
    """The wait after failure number `failures` of the launcher with process id `launcher`: its splash is up at each look, and in the first four waits it
    is what the middle of the screen shows. `recorded` (the letter of a case of splash-cases): the middle is only recorded, with who is in front and what
    is above the splash at every look. -> ([(pid, exe) in front], [osx.made_active of the splash]), for each look (empty without `recorded`)."""
    middle = []   # (pid, exe) seen in the middle of the screen, one for each look
    front = []    # (pid, exe) that has the foreground, one for each look
    active = []   # whether the splash was made active in its own thread, one for each look
    above = []    # what stood above the splash: at each look, or at the first that saw something else in the middle
    name = "%swait %d" % (recorded + ", " if recorded else "", failures)

    def look():
        w, h = osx.screen_size()
        middle.append(osx.shown_at(w // 2, h // 2))
        if recorded:
            front.append(osx.foreground())
            active.append(osx.made_active(launcher))
        if recorded or (middle[-1][0] != launcher and not above):
            above.append(osx.windows_above(launcher))
        return launcher_window_up(launcher)

    length, seen = watch_wait(read_log, look, failures, timeout, during)
    if recorded and not seen:
        st.check(False, "INCONCLUSIVE: %s: no look inside the wait (%s s)" % (name, length))
        return [], []
    st.check(seen and all(seen), "%s (%s s): a window of the launcher is up at each look (%d of %d)" % (name, length, sum(seen), len(seen)))
    del middle[len(seen):], front[len(seen):], active[len(seen):]   # a look that came too late
    ours = sum(pid == launcher for pid, _ in middle)
    st.note("%s: THE MIDDLE OF THE SCREEN SHOWS %s; this launcher's window at %d of %d looks" %
            (name, _counted((exe for _, exe in middle), "nothing known") or "nothing (no look)", ours, len(middle)))
    if recorded:
        del above[len(seen):]
        st.note("%s: in front is %s" % (name, _counted((exe or ("process %d" % pid if pid else "") for pid, exe in front), "no window")))
        st.note("%s: the splash is the active window of its own thread: %s" % (name, _counted(({True: "yes", False: "no"}.get(a) for a in active), "not readable")))
        st.note("%s: above the splash, the highest first: %s" % (name, _counted(("no splash seen" if a is None else "; ".join(a) for a in above), "nothing")))
    elif ours < len(middle) and above:
        st.note("%s: above the splash, the highest first: %s" % (name, "; ".join(above[0]) or "nothing" if above[0] is not None else "no splash seen"))
    if failures <= 4 and not recorded:   # in the fifth the technician's windows are in front on purpose
        st.check(middle and all(exe == "launcher.exe" and pid == launcher for pid, exe in middle), "%s: the middle of the screen shows launcher.exe at every look" % name)
    st.data[name.replace(", ", "_").replace(" ", "_")] = {"seconds": length, "looks": len(seen), "up": sum(seen), "in_middle": ours}
    return front, active


def step_kill_hang(ctx, st):
    if not installed_ok(ctx, st):
        return
    data = os.path.join(ctx.work, "kh-data")
    shutil.rmtree(data, ignore_errors=True)
    seed.write(data)
    log_base = len(log_of(ctx.inst))
    managers_before = osx.pids_of("taskmgr.exe")
    # on Windows the real waits: 1, 2, 5, 10, 30 s
    proc = start_launcher(ctx, ctx.inst, data, ["--launcher-hang-ms=15000", "--launcher-grace-ms=40000"] + SIZE, fast=ctx.wine)
    taken = []

    def log():
        return log_of(ctx.inst)[log_base:]

    def started():
        return ll.app_starts(log())

    def splash_up():
        return launcher_window_up(proc.pid)

    def healthy_app(want):
        return healthy_start(ctx, st, proc.pid, started, want)

    def checked_wait(failures, timeout, during=None):
        check_wait(st, proc.pid, log, failures, timeout, during)

    def kill_healthy(failures, during=None):
        pids = healthy_app(failures)
        killer = threading.Thread(target=lambda: [osx.kill_pid(pid) for pid in pids])   # beside the watch: taskkill takes its time, the first wait is 1 s
        killer.start()
        checked_wait(failures, 30, during)
        killer.join()

    def picture_of_the_wait():
        taken.append(osx.desktop_screenshot(os.path.join(ctx.shots, "splash-wait-4.png")))

    def in_fifth_wait():
        wait = backoff_of(log(), 5, time.time())
        return bool(wait) and time.time() < wait[0] + wait[1] and started() == 5 and proc.poll() is None

    def way_out():
        """What the guide (section 9) tells the technician: Ctrl+Shift+Esc, then end launcher.exe."""
        osx.press_chord(0x5B)
        time.sleep(1)
        st.note("the Windows key in the wait: in front is '%s' (splash-windows-key.png)" % osx.foreground()[1])
        osx.desktop_screenshot(os.path.join(ctx.shots, "splash-windows-key.png"))
        osx.press_chord(0x1B)
        osx.press_chord(0x11, 0x10, 0x1B)
        ok = poll(lambda: osx.foreground()[1] == "taskmgr.exe", 15, 0.25)
        manager, exe = osx.foreground()
        st.check(ok and splash_up() and started() == 5, "Ctrl+Shift+Esc in the wait: the Task Manager is in front of the splash (in front: '%s')" % exe)
        osx.desktop_screenshot(os.path.join(ctx.shots, "splash-task-manager.png"))
        beside = point_of(proc.pid, osx.screen_size(), osx.shown_at) if ok else None
        if ok:
            check_click(st, osx.click, osx.foreground, manager, in_fifth_wait, beside)
            st.note("after the click, above the splash, the highest first: %s" % "; ".join(osx.windows_above(proc.pid) or ["nothing"]))
        st.check(proc.poll() is None, "the launcher kept running throughout")
        osx.kill_pid(proc.pid)
        if ok:
            osx.kill_pid(manager)
        return True

    try:
        st.check(poll(lambda: started() >= 1 and ri.wall_pids(ctx.inst), 60, 0.25), "the app runs under the launcher")
        time.sleep(8)
        if ctx.wine:
            # Wine reports a killed process as exit code 0, which the launcher rightly reads as a clean quit; real Windows' taskkill /F gives 1
            st.note("the kill leg and the splash need real Windows (Wine reports a killed process as exit code 0); the hang leg runs here")
            pids, want = ri.wall_pids(ctx.inst), 2
            st.check(len(pids) == 1, "one app process to hang (%s)" % pids)
        else:
            kill_healthy(1)
            st.check(poll(lambda: started() >= 2, 90, 0.25) and ll.has(log(), "app.failed", " reason=crash"),
                     "killed: restarted (starts %d, reason=crash logged)" % started())
            pids, want = healthy_app(2), 3
        ri.freeze(pids)
        if not ctx.wine:
            checked_wait(2, 60)
        st.check(poll(lambda: started() >= want, 120, 0.5) and ll.has(log(), "app.failed", " reason=hang"),
                 "hung (every thread suspended): killed as hung and started again (starts %d)" % started())
        if ctx.wine:
            time.sleep(5)
            st.check(proc.poll() is None, "the launcher kept running throughout")
        else:
            kill_healthy(3)
            kill_healthy(4, picture_of_the_wait)
            check_words(st, os.path.join(ctx.shots, "splash-wait-4.png") if taken == [True] else None)
            kill_healthy(5, way_out)
            st.check(poll(lambda: proc.poll() is not None and not splash_up(), 10, 0.25), "launcher.exe ended by the technician: the splash is gone")
            over = backoff_of(log(), 5, time.time())
            time.sleep(max(0, over[0] + over[1] + 5 - time.time()) if over else 0)   # past the moment the launcher would have started it
            st.check(started() == 5 and not ri.wall_pids(ctx.inst), "and nothing comes back over the desktop (starts %d)" % started())
    finally:
        st.note("launcher.log tail: " + " | ".join(log_of(ctx.inst).splitlines()[-8:]))
        try:
            if proc.poll() is None:
                stop_launcher(ctx, proc)
        finally:
            left = end_leftovers(ctx, managers_before)
            if left:
                st.note("left over and ended: %s" % left)


class ForeignWindow:
    """Another program's window over the middle of the screen, half the screen wide and high, so that the splash is seen around it: Notepad, always on top
    or an ordinary window. close() belongs in a `finally`: later stages take screenshots."""

    def __init__(self, name, topmost):
        self.name, self.topmost, self.proc, self.hwnd = name, topmost, None, None

    def _middle(self):
        w, h = osx.screen_size()
        return osx.shown_at(w // 2, h // 2)

    def _window(self):
        self.hwnd = next((hwnd for pid, title, hwnd in osx.visible_windows() if pid == self.proc.pid and title), None)
        return self.hwnd

    def open(self, ctx):
        """Opened, put in its place and clicked, as a person would: the click gives it the foreground."""
        text = os.path.join(ctx.work, self.name + ".txt")
        with open(text, "w") as f:
            f.write("acceptance test: %s\n" % self.name)
        self.proc = subprocess.Popen([os.path.join(os.environ.get("SystemRoot", "C:\\Windows"), "System32", "notepad.exe"), text])
        if not poll(self._window, 30, 0.1):
            return
        w, h = osx.screen_size()
        osx.place_window(self.hwnd, (w // 4, h // 4, w // 2, h // 2), self.topmost)
        if poll(lambda: self._middle()[0] == self.proc.pid, 5, 0.1):
            osx.click(w // 2, h // 2)

    def check_ready(self, st, when, need_front):
        """The case is the case only if the window is there, of its kind, seen in the middle and (`need_front`) in front."""
        there = bool(self.proc and self.hwnd and self.proc.poll() is None)
        ok = there and poll(lambda: self._middle()[0] == self.proc.pid and osx.is_topmost(self.hwnd) == self.topmost and
                            (not need_front or osx.foreground()[0] == self.proc.pid), 5, 0.1)
        state = "%s; the middle shows '%s', in front is '%s'" % (("always on top" if osx.is_topmost(self.hwnd) else "an ordinary window") if there else "NOT THERE",
                                                                self._middle()[1], osx.foreground()[1])
        return st.check(ok, "%s%s: the foreign window is where the case needs it (%s)" % ("" if ok else "INCONCLUSIVE: ", when, state))

    def close(self, st):
        if not self.proc:
            return
        if self.proc.poll() is None:
            self.proc.kill()
        self.proc.wait(timeout=10)
        st.check(poll(lambda: not launcher_window_up(self.proc.pid), 10, 0.1), "the foreign window is closed")


def app_to_front(pid):
    """The app has the keyboard, as on a real wall; the always-on-top window stays above it all the same."""
    hwnd = next((hwnd for owner, title, hwnd in osx.visible_windows() if owner == pid and title), None)
    return bool(hwnd) and poll(lambda: osx.foreground()[0] == pid or (osx.bring_to_front(hwnd) and osx.foreground()[0] == pid), 5, 0.1)


def check_front_not_taken(st, launcher, failures, before, fronts, active, holder=None):
    """A splash that is shown AGAIN is not shown the activating way and leaves the foreground alone (ruling 849(a)). `active` is what tells: when the app
    dies Windows gives the front to another program at once and refuses it to the launcher, so a splash shown with SW_SHOW never has the front either, but it
    is active in its own thread (ruling 850; seen in runs 50618691876 and 50619549238). `before`: who had the front before the kill; `holder`: who must have."""
    name = "a, wait %d" % failures
    took = sum(pid == launcher for pid, _ in fronts)
    if not (took or any(active)) and (not fronts or None in active or not before[0] or before[0] == launcher or (holder and before[0] != holder)):
        return st.check(False, "INCONCLUSIVE: %s: whether the splash takes the foreground (in front before: '%s', %d looks, %d not readable)" %
                        (name, before[1] or "no window", len(fronts), active.count(None)))
    if before[0] == launcher:
        return st.check(False, "INCONCLUSIVE: %s: the splash had the foreground before the app was killed" % name)
    return st.check(not took and not any(active), "%s: the splash shown again does not take the foreground (it had it at %d, and was made active at %d, of %d looks; before: '%s')" %
                    (name, took, sum(a is True for a in active), len(fronts), before[1]))


def picture_in_wait(st, path, in_wait):
    taken = osx.desktop_screenshot(path)
    ok = taken and in_wait()   # the capture takes its time: a next start would be in the picture
    return st.check(ok, "%sthe picture %s was taken inside the wait%s" % ("" if ok else "INCONCLUSIVE: ", os.path.basename(path), "" if taken else " (no file)"))


def check_supervised(st, name, proc, read_log, failures):
    ok = poll(lambda: ll.app_starts(read_log()) >= failures + 1, 90, 0.1)
    log = read_log()
    crashes = sum(" reason=crash" in line for line in ll.lines(log, "app.failed"))
    return st.check(ok and crashes >= failures and proc.poll() is None, "%s: the launcher goes on: %d starts, %d ends seen as a crash (%d expected), launcher %s" %
                    (name, ll.app_starts(log), crashes, failures, "running" if proc.poll() is None else "ENDED"))


SPLASH_WAITS = 4   # the real waits 1, 2, 5, 10 s; the picture belongs in the last: a capture takes a second or more


def _splash_case(ctx, st, name, inst, data, extra, foreign, body):
    """One launcher of its own on `inst`, body(proc, log), and in any case no launcher, no foreign window and no app of it afterwards."""
    base, proc = len(log_of(inst)), None

    def log():
        return log_of(inst)[base:]

    def start():
        nonlocal proc
        proc = start_launcher(ctx, inst, data, extra + SIZE)
        return proc

    def in_last_wait():
        wait = backoff_of(log(), SPLASH_WAITS, time.time())
        return bool(wait) and time.time() < wait[0] + wait[1] and ll.app_starts(log()) == SPLASH_WAITS

    try:
        body(start, log, lambda path: picture_in_wait(st, os.path.join(ctx.shots, path), in_last_wait))
    except Exception as e:   # the other case still runs
        traceback.print_exc()
        st.check(False, "case %s ran to its end (%s: %s)" % (name, type(e).__name__, e))
    finally:
        st.note("%s: launcher.log tail: %s" % (name, " | ".join(log().splitlines()[-8:])))
        try:
            if proc and proc.poll() is None and stop_launcher(ctx, proc) is None:
                st.check(False, "%s: the launcher did not stop when asked and was ended" % name)
        except Exception as e:
            st.check(False, "%s: the launcher was stopped (%s: %s)" % (name, type(e).__name__, e))
        finally:
            try:
                if proc and proc.poll() is None:
                    proc.kill()
                foreign.close(st)
            finally:
                left = end_leftovers(ctx, None, inst)
                if left:
                    st.note("%s: left over and ended: %s" % (name, left))


def _case_topmost(ctx, st):
    """(a) An always-on-top window is open each time the healthy app is killed. The real app: Windows' own choice of the next foreground window belongs to it.
    At the first kill the foreign window has the foreground; at the others the app has it, as on a real wall."""
    foreign = ForeignWindow("foreign-window-always-on-top", True)
    data = os.path.join(ctx.work, "sc-data")
    shutil.rmtree(data, ignore_errors=True)
    seed.write(data)

    def body(start, log, picture):
        proc = start()
        for n in range(1, SPLASH_WAITS + 1):
            pids = healthy_start(ctx, st, proc.pid, lambda: ll.app_starts(log()), n)
            if n == 1:
                foreign.open(ctx)
            if len(pids) != 1 or not foreign.check_ready(st, "a, before kill %d" % n, need_front=n == 1):
                return   # said and failed above
            if n > 1:
                app_to_front(pids[0])   # what came of it is judged by check_front_not_taken
                if not foreign.check_ready(st, "a, with the app in front, before kill %d" % n, need_front=False):
                    return
            before = osx.foreground()
            killer = threading.Thread(target=osx.kill_pid, args=(pids[0],))   # beside the watch: taskkill takes its time, the first wait is 1 s
            killer.start()
            front, active = check_wait(st, proc.pid, log, n, 30, None if n < SPLASH_WAITS else lambda: picture("splash-case-a-topmost.png") and None, recorded="a")
            killer.join()
            check_front_not_taken(st, proc.pid, n, before, front, active, holder=pids[0] if n > 1 else None)
        check_supervised(st, "a", proc, log, SPLASH_WAITS)
        foreign.check_ready(st, "a, at the end", need_front=False)
    _splash_case(ctx, st, "a", ctx.inst, data, ["--launcher-hang-ms=15000", "--launcher-grace-ms=40000"], foreign, body)


def _case_front_from_boot(ctx, st):
    """(b) An ordinary window has the foreground before the launcher starts, and the app dies before it ever worked. The fake app's mode is `crash`: with
    `nohealthy` the app beats, so the launcher hides the splash 15 s later and there is no wait at all. So the splash of the boot stays up through every
    wait and is never shown again: nothing here is a re-show, and the foreground is recorded only (ruling 849(c) keeps the first show, which activates)."""
    foreign = ForeignWindow("foreign-window-in-front-from-boot", False)
    inst = ri.install("splash-case-b", s.version_files("1.0.0", mode="crash"), "1.0.0")

    def body(start, log, picture):
        foreign.open(ctx)
        if not foreign.check_ready(st, "b, before the launcher starts", need_front=True):
            return
        proc = start()
        up = poll(lambda: launcher_window_up(proc.pid), 30)
        front, above = osx.foreground(), osx.windows_above(proc.pid)
        st.check(up, "b: the splash is up at boot")
        st.note("b, at the boot show: in front is '%s'; above the splash, the highest first: %s" %
                (front[1] or "no window", "no splash seen" if above is None else "; ".join(above) or "nothing"))
        for n in range(1, SPLASH_WAITS + 1):
            check_wait(st, proc.pid, log, n, 30, None if n < SPLASH_WAITS else lambda: picture("splash-case-b-front-from-boot.png") and None, recorded="b")
        check_supervised(st, "b", proc, log, SPLASH_WAITS)
        there = foreign.proc.poll() is None and any(w[2] == foreign.hwnd for w in osx.visible_windows())
        st.check(there, "%sb, at the end: the foreign window was open throughout" % ("" if there else "INCONCLUSIVE: "))
    _splash_case(ctx, st, "b", inst, os.path.join(inst, "data"), [], foreign, body)


def step_splash_cases(ctx, st):
    if not osx.IS_WINDOWS or ctx.wine:
        return st.skip("the windows of other programs and the foreground need real Windows")
    if installed_ok(ctx, st):
        _case_topmost(ctx, st)
        _case_front_from_boot(ctx, st)


LOCK_MS = 200000        # Windows' own default of ForegroundLockTimeout, what a wall PC has; the CI runner may have another
VK_F3, VK_SHIFT = 0x72, 0x10
SCREEN_CHANGED = 0.25   # the settings cover far more of the screen than this; the clock and a cursor far less


def changed_share(before, after):
    """The share (0 to 1) of the pixels that differ between two pictures of the same screen; None when they cannot be compared."""
    try:
        (w, h, a), (w2, h2, b) = make_splash.read_png(before), make_splash.read_png(after)
    except (OSError, ValueError):
        return None
    if (w, h) != (w2, h2) or not w * h:
        return None
    return sum(p != q for ra, rb in zip(a, b) for p, q in zip(ra, rb)) / float(w * h)


def bottom_points(size):
    """Points of the lowest rows of the screen, where the taskbar stands."""
    w, h = size
    return [(w * i // 20, h - d) for d in (2, 20) for i in range(1, 20, 2)]


def front_lines(data):
    """What the wall wrote about taking the front, one line for each start (app/shell/front.h)."""
    try:
        with open(os.path.join(data, "logs", "mithnah.log"), encoding="utf-8", errors="replace") as f:
            return [line[line.index("event=wall.front"):].strip() for line in f if "event=wall.front" in line]
    except OSError:
        return []


def check_whole_in_front(st, name, app):
    """The wall `app` has the foreground and is what the lowest rows of the screen show. Reads only: nothing is pressed or clicked before."""
    in_front = poll(lambda: osx.foreground()[0] == app, 5, 0.1)
    exe = osx.foreground()[1] or "no window"
    st.note("%s: the wall is the active window of its own thread: %s" % (name, osx.made_active(app)))
    # The front is not the order: on Windows 10 a wall that had the keyboard stayed under an open Notepad.
    on_top = poll(lambda: osx.windows_above(app) == [], 5, 0.1)
    st.check(on_top, "%s: no window is left above the wall (above it, the highest first: %s)" % (name, "; ".join(osx.windows_above(app) or ["nothing"])))
    st.check(in_front, "%s: the wall has the foreground, nobody clicked (in front: '%s')" % (name, exe))
    seen = [osx.shown_at(x, y) for x, y in bottom_points(osx.screen_size())]
    ours = sum(pid == app for pid, _ in seen)
    return st.check(seen and ours == len(seen), "%s: the lowest rows of the screen are the wall's, no taskbar over them (%d of %d points; seen: %s)" %
                    (name, ours, len(seen), _counted((e for _, e in seen), "no window"))) and in_front


def check_f3(ctx, st, name, app):
    """F3, sent to whatever has the keyboard, opens the settings. When it does not, the same key after the wall was put in front must: else the check is blind."""
    n = {"n": 0}

    def picture():
        n["n"] += 1
        path = os.path.join(ctx.shots, "front-%s-%d.png" % (name.replace(" ", "-"), n["n"]))
        return path if osx.desktop_screenshot(path) else ""

    def press():
        before = picture()
        osx.press_chord(VK_F3)
        time.sleep(2.5)
        return changed_share(before, picture())
    share = press()
    if share is None:
        return st.check(False, "INCONCLUSIVE: %s: no two pictures of the screen to compare" % name)
    if share >= SCREEN_CHANGED:
        st.check(True, "%s: F3 opens the settings without a click (%d%% of the screen changed)" % (name, 100 * share))
    else:
        app_to_front(app)
        time.sleep(1)
        control = press()
        blind = control is None or control < SCREEN_CHANGED
        st.check(False, "%s%s: F3 opens the settings without a click (%.1f%% of the screen changed; after the wall was put in front by hand: %s)" %
                 ("INCONCLUSIVE: " if blind else "", name, 100 * share, "not comparable" if control is None else "%.1f%%" % (100 * control)))
        if blind:
            return False
    osx.press_chord(VK_F3)   # closes them again
    time.sleep(1)
    return share >= SCREEN_CHANGED


def other_mode(modes, now):
    """The resolution to change to: the largest one that is larger than now in both directions, else the largest that is smaller in both; None: there is none."""
    larger = [m for m in modes if m[0] > now[0] and m[1] > now[1] and m[0] <= 1920]
    smaller = [m for m in modes if m[0] < now[0] and m[1] < now[1] and m[0] >= 800]
    return max(larger) if larger else max(smaller) if smaller else None


def check_splash_fits(st, name, launcher, seconds):
    want = (0, 0) + tuple(osx.screen_size())
    seen = []

    def fits():
        rect = osx.window_rect(launcher)
        if rect and rect not in seen:
            seen.append(rect)
        return rect == want
    ok = poll(fits, seconds, 0.02)
    return st.check(ok, "%s%s: the splash covers the screen, %s (seen: %s)" % ("" if seen else "INCONCLUSIVE: ", name, want, seen or "no splash"))


def step_front(ctx, st):
    """The app runs full screen, as on a real wall (no --size), and a person's input came shortly before its end: Windows then refuses the foreground to a
    program that is not in front, for ForegroundLockTimeout. With no input before (kill-hang) or with that time at 0 the restarted app gets it anyway."""
    if not osx.IS_WINDOWS or ctx.wine:
        return st.skip("the foreground, the taskbar and the resolution need real Windows")
    if not installed_ok(ctx, st):
        return
    data = os.path.join(ctx.work, "front-data")
    shutil.rmtree(data, ignore_errors=True)
    seed.write(data)
    base, proc, foreign = len(log_of(ctx.inst)), None, None
    lock, size = osx.foreground_lock(), osx.screen_size()
    st.note("ForegroundLockTimeout of this machine: %s ms; screen %s; resolutions offered: %s" % (lock, size, osx.screen_modes()))
    starts = {"n": 0}

    def started():
        return ll.app_starts(log_of(ctx.inst)[base:])

    def healthy():
        starts["n"] += 1
        pids = healthy_start(ctx, st, proc.pid, started, starts["n"])
        return pids[0] if len(pids) == 1 else None

    def end(app, code, name):
        st.note("%s: in front before the end: '%s'" % (name, osx.foreground()[1]))
        return st.check(osx.end_process(app, code), "%s: the app was ended with code %d" % (name, code))

    def click_the_wall(app):
        """What a person does; the wall has the last input and the foreground, as before the kills on the Windows 11 PC."""
        app_to_front(app)
        osx.click(osx.screen_size()[0] // 2, 6)
        ok = poll(lambda: osx.foreground()[0] == app, 5, 0.1)
        return st.check(ok, "%sthe wall was clicked and is in front (in front: '%s')" % ("" if ok else "INCONCLUSIVE: ", osx.foreground()[1]))

    def after(name):
        app = healthy()
        if app:
            check_whole_in_front(st, name, app)
            check_f3(ctx, st, name, app)
            st.note("%s: what the app says of it: %s" % (name, "; ".join(front_lines(data)[-1:]) or "nothing"))
        return app

    def legs():
        nonlocal foreign
        app = healthy()
        if not app:
            return
        app_to_front(app)   # the right to change the setting belongs to whoever has just sent input
        if not st.check(osx.foreground_lock(LOCK_MS) == LOCK_MS, "ForegroundLockTimeout is Windows' default for this stage (%s ms)" % osx.foreground_lock()):
            return
        for name, code in (("after a kill", 1), ("after the restart code", 76)):
            if not click_the_wall(app) or not end(app, code, name):
                return
            app = after(name)
            if not app:
                return
            if code == 1:   # nothing takes it back a little later: the wall asks only once
                time.sleep(20)
                check_whole_in_front(st, name + ", 20 s later", app)
        foreign = ForeignWindow("foreign-window-over-the-wall", False)
        foreign.open(ctx)
        if not foreign.check_ready(st, "a window over the wall, before the kill", need_front=True) or not end(app, 1, "after a kill with a window in front"):
            return
        app = after("after a kill with a window in front")
        if not app:
            return
        foreign.close(st)
        foreign = ForeignWindow("foreign-window-over-the-running-wall", False)
        foreign.open(ctx)
        if foreign.check_ready(st, "a window opened over the running wall", need_front=True):
            time.sleep(20)
            foreign.check_ready(st, "20 s later the running wall has not taken the front back", need_front=True)
        foreign.close(st)
        foreign = None
        resolution(app)

    def resolution(app):
        mode = other_mode(osx.screen_modes(), size)
        if not st.check(mode and osx.set_screen_mode(mode) and poll(lambda: osx.screen_size() == mode, 10, 0.1),
                        "%sthe screen changes from %s to %s while the wall runs" % ("" if mode else "INCONCLUSIVE: no other resolution: ", size, mode)):
            return
        time.sleep(3)
        st.note("the wall after the change: %s" % (osx.window_rect(app),))
        if end(app, 1, "after the change of resolution"):
            check_splash_fits(st, "after the change of resolution, the splash that comes back", proc.pid, 1.0)
            osx.desktop_screenshot(os.path.join(ctx.shots, "front-splash-resolution.png"))
            app = healthy()
        if not app or not end(app, 1, "a second end"):   # the waits have grown to 5 s and more by the next one: long enough to change the screen in it
            return
        app = healthy()
        if not app or not end(app, 1, "before the change in the wait"):
            return
        up = poll(lambda: osx.window_rect(proc.pid) is not None, 5, 0.05)
        if st.check(up, "%sthe splash is up before the change in the wait" % ("" if up else "INCONCLUSIVE: ")) and \
                st.check(osx.set_screen_mode(size), "the screen changes back to %s in the wait" % (size,)):
            poll(lambda: osx.screen_size() == size, 5, 0.05)
            check_splash_fits(st, "a change while the splash is up", proc.pid, 2.0)

    try:
        proc = start_launcher(ctx, ctx.inst, data, ["--launcher-hang-ms=15000", "--launcher-grace-ms=40000"])
        legs()
    finally:
        st.note("launcher.log tail: " + " | ".join(log_of(ctx.inst)[base:].splitlines()[-12:]))
        try:
            if osx.screen_size() != size:
                st.check(osx.set_screen_mode(size) and poll(lambda: osx.screen_size() == size, 10, 0.1), "the screen is back at %s" % (size,))
            if lock is not None and osx.foreground_lock() != lock:
                osx.press_chord(VK_SHIFT)   # the right to change it belongs to whoever has just sent input
                now = osx.foreground_lock(lock)
                st.check(now == lock, "ForegroundLockTimeout is put back: %s ms (was %s)" % (now, lock))
        finally:
            try:
                if foreign:
                    foreign.close(st)
            finally:
                try:
                    if proc and proc.poll() is None:
                        stop_launcher(ctx, proc)
                finally:
                    left = end_leftovers(ctx, None)
                    if left:
                        st.note("left over and ended: %s" % left)


def _v1(ctx, **kw):
    return s.version_files("1.0.0", run_ms=kw.pop("run_ms", "800"), **kw)


def _terminal(root):
    return os.path.exists(os.path.join(root, "update", "last-result.txt")) and not os.path.exists(os.path.join(root, "update", "journal.txt"))


def step_mid_apply(ctx, st):
    real = real_tree(ctx)
    v1 = _v1(ctx)
    points = (("build", lambda root: journal_phase(root) == "build" and os.path.isdir(os.path.join(root, "app.new")) and
                                     any(fs for _, _, fs in os.walk(os.path.join(root, "app.new")))),
              ("swap", lambda root: journal_phase(root) == "swap"),
              ("trial", lambda root: journal_phase(root) == "trial" and ll.has(log_of(root), "app.started", " trial=1")))
    for name, cond in points:
        hit_root = None
        for attempt in range(1, 4):
            root = ri.install("k-%s-%d" % (name, attempt), v1, "1.0.0")
            if name == "swap":
                # a big old copy: deleting it is most of the swap, so the phase lasts long enough to be hit
                s.write_tree(os.path.join(root, "app.old"), real, "0.9.0")
            s.stage(root, real, "2.0.0")
            proc = s.run_launcher(root, SIZE, background=True)
            if poll(lambda: cond(root), 150, 0.003):
                osx.kill_tree(proc.pid, ctx.wine, pattern=os.path.basename(root))
                try:
                    proc.wait(timeout=30)
                except subprocess.TimeoutExpired:
                    proc.kill()
                hit_root = root
                break
            ri.stop(proc) if proc.poll() is None else None
            osx.kill_tree(proc.pid, ctx.wine, pattern=os.path.basename(root))
            st.note("kill point %s not hit in attempt %d (journal phase %s)" % (name, attempt, journal_phase(root)))
        if not st.check(hit_root is not None, "the launcher was killed at the %s point" % name):
            continue
        phase_at_kill = journal_phase(hit_root)
        proc2 = s.run_launcher(hit_root, SIZE, background=True)
        poll(lambda: _terminal(hit_root), 240, 0.5)
        time.sleep(4)
        ri.stop(proc2) if proc2.poll() is None else None
        app = os.path.join(hit_root, "app")
        done = s.tree_ok(app, real) and s.tree_version(app) == "2.0.0"
        back = s.tree_ok(app, v1)
        st.check(done or back, "%s: next start %s; app\\ is a complete tree (journal said %r at the kill)" %
                 (name, "completed the update" if done else "rolled back to 1.0.0" if back else "LEFT AN INCOMPLETE app\\", phase_at_kill))
        st.check(not os.path.exists(os.path.join(hit_root, "update", "journal.txt")), "%s: the journal is finished" % name)
        st.data[name] = "completed" if done else "rolled-back" if back else "broken"


def step_unarmed(ctx, st):
    real = real_tree(ctx)
    root = ri.install("unarmed", _v1(ctx, run_ms="60000", arm="0"), "1.0.0")
    s.stage(root, real, "2.0.0")
    for n in (1, 2):
        proc = s.run_launcher(root, SIZE, background=True)
        poll(lambda: len(s.runs(root)) >= n, 60, 0.25)
        time.sleep(3)
        ri.stop(proc)
        app = os.path.join(root, "app")
        st.check(s.tree_version(app) == "1.0.0" and not os.path.exists(os.path.join(root, "update", "armed")),
                 "restart %d: still 1.0.0, no arming marker (a launcher restart does not apply an update nobody armed)" % n)
        st.check(os.path.isdir(os.path.join(root, "update", "staging")), "restart %d: the update is still staged" % n)
    st.check(all("version=1.0.0" in r for r in s.runs(root)), "only 1.0.0 ever ran (%d start(s))" % len(s.runs(root)))


def step_bad_version(ctx, st):
    real = real_tree(ctx)
    never = {k: v for k, v in real.items() if not k.startswith("content/data/")}     # the real app starts, but never gets healthy (missing pack)
    if not ctx.app_dir:                                                                # synthetic tree: a fake app that never reports healthy
        never = s.version_files("2.0.0", mode="nohealthy", run_ms="60000")
    root = ri.install("bad", _v1(ctx), "1.0.0")
    s.stage(root, never, "2.0.0")
    proc = s.run_launcher(root, ["--launcher-trial-ms=30000"] + SIZE, background=True)
    result = os.path.join(root, "update", "last-result.txt")
    poll(lambda: "rolled-back" in s.read(result), 180, 0.5)
    text = s.read(result)
    st.check("result rolled-back" in text and "version 2.0.0" in text, "the version that never reported healthy rolled back by itself: %r" % text)
    time.sleep(3)
    ri.stop(proc) if proc.poll() is None else None
    app = os.path.join(root, "app")
    st.check(s.tree_version(app) == "1.0.0" and s.tree_ok(app, _v1(ctx)), "app\\ is the old version again, complete")
    bad = s.read(os.path.join(root, "update", "bad-versions.txt"))
    st.check("2.0.0" in bad, "2.0.0 is marked bad (%r)" % bad.strip())
    # staged again: the launcher must not apply it
    s.stage(root, never, "2.0.0")
    starts = len(s.runs(root))
    proc = s.run_launcher(root, ["--launcher-trial-ms=30000"] + SIZE, background=True)
    poll(lambda: len(s.runs(root)) > starts, 60, 0.25)
    time.sleep(6)
    ri.stop(proc) if proc.poll() is None else None
    log = log_of(root)
    st.check(s.tree_version(app) == "1.0.0" and ll.has(log, "update.rejected"), "staged again: rejected by the launcher, never applied (update.rejected logged)")
    # the app side (ruling 170, a real assert): the REAL app's update controller is offered the bad version by a signed feed and must not download or stage it;
    # the same feed then offers a good 2.0.1, which it must stage: that is the proof the controller really looked at the feed
    need = ("test_hooks", "update_feed", "update_pub")
    if not ctx.caps.has(*need):
        return st.waits(str(hooks.Waits(ctx.caps.missing(*need), "the app's update controller must be shown refusing a version marked bad: needs the acceptance build")))
    if not ctx.app_dir:
        return st.skip("the app-side check needs the real app (not the Wine stand-in tree)")
    _bad_version_not_staged_again(ctx, st, root, app)


def _find_mups(root, names):
    out = []
    for d, _dirs, files in os.walk(root):
        for f in files:
            if f.endswith(".mup") and any(n in f for n in names):
                out.append(os.path.join(d, f))
    return out


def _bad_version_not_staged_again(ctx, st, launcher_root, _fake_app):
    # The rollback part above runs the FAKE app (it never reports healthy on purpose); a fake app has no update controller and reads no feed,
    # so the app side needs its own install with the REAL tree, carrying the launcher's own record of the bad version from that part.
    root = ri.install("bad-app", real_tree(ctx), "1.0.0")
    os.makedirs(os.path.join(root, "update"), exist_ok=True)
    shutil.copyfile(os.path.join(launcher_root, "update", "bad-versions.txt"), os.path.join(root, "update", "bad-versions.txt"))
    app = os.path.join(root, "app")
    key = _throwaway_key(ctx)
    try:
        feed = os.path.join(ctx.work, "bad-feed")
        shutil.rmtree(feed, ignore_errors=True)
        os.makedirs(feed)
        mk = os.path.join(REPO, "tools", "update", "mkupdate.py")
        k = os.path.join(key, "acc.key")
        pkgs = {}
        for ver in ("2.0.0", "2.0.1"):
            tree = os.path.join(ctx.work, "bad-tree-" + ver)
            copy_without_reserved(app, tree)
            with open(os.path.join(tree, "acceptance-marker.txt"), "w") as f:
                f.write("acceptance %s\n" % ver)
            pkgs[ver] = os.path.join(feed, "full-%s.mup" % ver)
            subprocess.run([sys.executable, mk, "full", "--app-dir", tree, "--version", ver, "--out", pkgs[ver], "--key", k], check=True)
            shutil.rmtree(tree, ignore_errors=True)
        data = os.path.join(root, "data")
        seed.write(data)
        seed.write_time_store(data, int(time.time() * 1000) - 60000)
        extra = ctx.caps.test_args(("update_pub", os.path.join(key, "acc.pub")), ("update_feed", feed))

        def run_with_feed(full_ver, wait_s, until):
            feedlib.write_latest(os.path.join(feed, "latest.json"), pkgs[full_ver], None, k)
            proc = start_launcher(ctx, root, data, ["--launcher-no-restart"] + CLICK_SIZE + extra, fast=True)
            try:
                return poll(until, wait_s, 1.0)
            finally:
                ri.stop(proc)

        staged_dir = os.path.join(root, "update", "staging")
        shutil.rmtree(staged_dir, ignore_errors=True)       # what the launcher rejected earlier in this stage is not what the app staged
        # 1. only the bad version is offered: after the controller had time to check (the app checks as it starts) nothing is downloaded or staged
        run_with_feed("2.0.0", 60, lambda: bool(_find_mups(root, ["2.0.0"])) or os.path.isdir(staged_dir))
        st.check(not _find_mups(root, ["2.0.0"]) and not os.path.isdir(staged_dir),
                 "the app was offered 2.0.0 (marked bad) by a signed feed for 60 s and did not download or stage it (downloads %s, staging folder %s)" %
                 (_find_mups(root, ["2.0.0"]), os.path.isdir(staged_dir)))
        # 2. positive control: the same app, the same feed, a good 2.0.1: it is staged. Without this the check above would also pass for an app that never looked.
        got = run_with_feed("2.0.1", 180, lambda: os.path.isdir(staged_dir) or bool(_find_mups(root, ["2.0.1"])))
        st.check(got, "positive control: offered 2.0.1 by the same feed the app downloaded or staged it (so the app does read the feed)")
    finally:
        shutil.rmtree(key, ignore_errors=True)


def _new_tree_copy(ctx, name, version):
    """The installed tree minus the launcher's reserved files (a package cannot carry .mithnah-tree), plus a marker file: the tree of the next version."""
    dst = os.path.join(ctx.work, name)
    copy_without_reserved(os.path.join(ctx.inst, "app"), dst)
    with open(os.path.join(dst, "acceptance-marker.txt"), "w") as f:
        f.write("acceptance %s\n" % version)
    return dst


def _update_run(ctx, st, label, extra_args, expect_version, data):
    """Runs the installed launcher with the test switches; waits for the update to be confirmed; checks version and settings."""
    inst = ctx.inst
    cfg_before = open(os.path.join(data, "config.json"), "rb").read()
    proc = start_launcher(ctx, inst, data, SIZE + extra_args)
    result = os.path.join(inst, "update", "last-result.txt")
    try:
        ok = poll(lambda: "result confirmed" in s.read(result), 900, 1.0)
        st.check(ok, "%s: the update was applied and confirmed by the real app (last-result: %r)" % (label, s.read(result)[:120]))
        st.check(osx.installed_version(inst) == expect_version, "%s: the installed tree says %s (got %s)" % (label, expect_version, osx.installed_version(inst)))
        st.check(os.path.exists(os.path.join(inst, "app", "acceptance-marker.txt")), "%s: the new file is in app\\" % label)
    finally:
        stop_launcher(ctx, proc)
    cfg_after = open(os.path.join(data, "config.json"), "rb").read()
    st.check(json.loads(cfg_after).get("mosqueName") == json.loads(cfg_before).get("mosqueName") and json.loads(cfg_after).get("method") == "Auto",
             "%s: the settings are intact (mosque name and method unchanged)" % label)


def _update_prereq(ctx, st, *keys):
    need = ("test_hooks", "update_pub") + keys
    if not ctx.caps.has(*need):
        st.waits(str(hooks.Waits(ctx.caps.missing(*need), "the update controller and its test switches are 7-INT commit 3")))
        return False
    return installed_ok(ctx, st)


def _throwaway_key(ctx):
    d = tempfile.mkdtemp(prefix="acc-key-")
    subprocess.run([sys.executable, "-I", os.path.join(REPO, "tools", "update", "keygen.py"), "--out-dir", d, "--name", "acc"], check=True, capture_output=True)
    return d


USB_HOLD_S = 120          # how long the postponed case watches an update that must NOT be applied
USB_STAGE_WAIT_S = 300    # how long the app may take to answer the USB question and stage the package


def _wall_time_at(data, now_ms, target_ms):
    """The wall of this run thinks it is `target_ms` (UTC, forward of now by less than a day): a confirmed time store with that correction (lib/simtime.py)."""
    last_seen, correction = simtime.store_for(now_ms, target_ms)
    seed.write_time_store(data, last_seen, correction)


def _utc_text(ms):
    return time.strftime("%Y-%m-%d %H:%M UTC", time.gmtime(ms / 1000.0))


def _usb_postponed(ctx, st, extra, inst):
    """Ruling 224: the same package, the same USB stick, but the wall's time is INSIDE a prayer window (Dhuhr + 3 minutes). The operator's confirmation stages the
    package and the app must NOT apply it: no arming marker at any moment, no result file, the old version still installed, the launcher still running.
    The positive control comes first: the package really was staged (without it 'not applied' would also be true of an app that never saw the stick)."""
    data = os.path.join(ctx.work, "usb-window-data")
    shutil.rmtree(data, ignore_errors=True)
    seed.write(data)
    now_ms = int(time.time() * 1000)
    target = simtime.inside_window_target(now_ms, seed.config()["location"]["lng"])
    _wall_time_at(data, now_ms, target)
    st.note("postponed case: the wall's time set to %s (real time %s), Dhuhr + 3 minutes of the seeded city" % (_utc_text(target), _utc_text(now_ms)))
    old = osx.installed_version(inst)
    upd = os.path.join(inst, "update")
    armed = os.path.join(upd, "armed")
    result = os.path.join(upd, "last-result.txt")
    seen = {"armed": False}

    def watch():
        if os.path.exists(armed):
            seen["armed"] = True
        return os.path.isdir(os.path.join(upd, "staging"))

    shutil.rmtree(os.path.join(upd, "staging"), ignore_errors=True)      # the positive control must see THIS run's staging, not one the copy carried
    proc = start_launcher(ctx, inst, data, SIZE + extra)
    try:
        staged = poll(watch, USB_STAGE_WAIT_S, 0.25)
        st.check(staged, "inside a prayer window: the app took the USB package and staged it (positive control: update\\staging exists)")
        end = time.monotonic() + USB_HOLD_S
        while time.monotonic() < end and not seen["armed"] and proc.poll() is None:
            watch()
            time.sleep(0.25)
        st.check(not seen["armed"], "inside a prayer window: the app never armed the update (update\\armed did not appear in %d s)" % USB_HOLD_S)
        st.check("result confirmed" not in s.read(result) and osx.installed_version(inst) == old,
                 "inside a prayer window: the update is postponed, not applied (installed %s, last-result %r)" % (osx.installed_version(inst), s.read(result)[:80]))
        st.check(proc.poll() is None and os.path.isdir(os.path.join(upd, "staging")),
                 "inside a prayer window: the launcher still runs the wall and the update is still staged")
    finally:
        stop_launcher(ctx, proc)


def step_usb_full(ctx, st):
    """Two runs of the same USB package, each on its own copy of the installed tree. The first starts INSIDE a prayer window (the quiet-time policy postpones,
    for every trigger); the second starts at 08:00 Riyadh time, outside every window, and the update is applied. The wall's time is set with the time store
    (lib/simtime.py): the real clock of a runner is inside a window about 3.3 hours of every day (CI run 49179349352)."""
    if not _update_prereq(ctx, st, "usb_dir"):
        return
    key = _throwaway_key(ctx)
    try:
        tree = _new_tree_copy(ctx, "usb-new", ctx.version_new)
        usb = os.path.join(ctx.work, "usb-stick")
        shutil.rmtree(usb, ignore_errors=True)
        os.makedirs(usb)
        subprocess.run([sys.executable, os.path.join(REPO, "tools", "update", "mkupdate.py"), "full", "--app-dir", tree, "--version", ctx.version_new,
                        "--out", os.path.join(usb, "mithnah-%s-full.mup" % ctx.version_new), "--key", os.path.join(key, "acc.key")], check=True)
        extra = ctx.caps.test_args(("update_pub", os.path.join(key, "acc.pub")), ("usb_dir", usb))
        window_inst = os.path.join(ctx.work, "inst-usb-window")       # a copy of the stage's tree, taken before anything ran on it
        shutil.rmtree(window_inst, ignore_errors=True)
        shutil.copytree(ctx.inst, window_inst)
        try:
            _usb_postponed(ctx, st, extra, window_inst)
        finally:
            shutil.rmtree(window_inst, ignore_errors=True)
        data = os.path.join(ctx.work, "usb-data")
        shutil.rmtree(data, ignore_errors=True)
        seed.write(data)
        now_ms = int(time.time() * 1000)
        target = simtime.safe_target(now_ms)
        _wall_time_at(data, now_ms, target)
        st.note("applied case: the wall's time set to %s (real time %s), 08:00 in Riyadh, outside every prayer window" % (_utc_text(target), _utc_text(now_ms)))
        _update_run(ctx, st, "USB full package", extra, ctx.version_new, data)
    finally:
        shutil.rmtree(key, ignore_errors=True)


FEED_CLOCK_SPEED = 1000  # 48 simulated hours in under 3 real minutes; the 60 s tick still meets the 48 h grace if it misses the 90-minute window


def step_feed_delta(ctx, st):
    if not _update_prereq(ctx, st, "update_feed", "clock_speed"):
        return
    key = _throwaway_key(ctx)
    try:
        tree = _new_tree_copy(ctx, "feed-new", ctx.version_new)
        feed = os.path.join(ctx.work, "feed")
        shutil.rmtree(feed, ignore_errors=True)
        os.makedirs(feed)
        cur = osx.installed_version(ctx.inst)
        k = os.path.join(key, "acc.key")
        full = os.path.join(feed, "full.mup")
        delta = os.path.join(feed, "delta.mup")
        mk = os.path.join(REPO, "tools", "update", "mkupdate.py")
        subprocess.run([sys.executable, mk, "full", "--app-dir", tree, "--version", ctx.version_new, "--out", full, "--key", k], check=True)
        base = os.path.join(ctx.work, "feed-base")
        copy_without_reserved(os.path.join(ctx.inst, "app"), base)      # the base the delta is cut against: the installed tree as a package would describe it
        subprocess.run([sys.executable, mk, "delta", "--app-dir", tree, "--base-dir", base, "--base-version", cur, "--version", ctx.version_new,
                        "--out", delta, "--key", k], check=True)
        # the acceptance build's loopback feed serves the --test-update-feed folder at http://127.0.0.1/<file> and core/update refuses file:/// package URLs;
        # mkupdate `latest` only writes https URLs, so lib/feed.py writes the same document with the loopback URLs (equivalence is unit-tested)
        feedlib.write_latest(os.path.join(feed, "latest.json"), full, delta, k)
        st.check(os.path.getsize(delta) < os.path.getsize(full), "the delta is smaller than the full package (%d < %d bytes)" % (os.path.getsize(delta), os.path.getsize(full)))
        data = os.path.join(ctx.work, "feed-data")
        shutil.rmtree(data, ignore_errors=True)
        seed.write(data)
        # A package the app fetched by itself is armed only in the 02:00-03:30 window or after 48 h staged (core/update quiet_time, Scheduled
        # trigger), never at once like an operator's or a USB package. The acceptance clock (x FEED_CLOCK_SPEED) brings that moment within the wait.
        extra = ctx.caps.test_args(("update_pub", os.path.join(key, "acc.pub")), ("update_feed", feed), ("clock_speed", FEED_CLOCK_SPEED))
        _update_run(ctx, st, "delta package from a local feed", extra, ctx.version_new, data)
    finally:
        shutil.rmtree(key, ignore_errors=True)


def step_no_firewall(ctx, st):
    """Ruling 120 / 136: the ONE run without the firewall record. The installer's own value (skipped) is written back, the shipped exe is started WITHOUT the test
    switch, and there must be no phone server (no listening socket of the app) and no firewall prompt on the desktop."""
    if not (osx.IS_WINDOWS and not ctx.wine):
        return st.skip("needs the real Windows desktop (screenshot, firewall prompt)")
    if not installed_ok(ctx, st):
        return
    install_info.set_firewall(ctx.inst, "skipped")
    st.check(install_info.read_firewall(ctx.inst) == "skipped", "this run has the installer's own record: firewall=skipped (not ok)")
    rules = subprocess.run(["netsh", "advfirewall", "firewall", "show", "rule", "name=Mithnah remote (local network)"], capture_output=True, text=True).stdout
    st.check("Mithnah remote" not in rules, "no Mithnah firewall rule exists on this machine")
    data = os.path.join(ctx.work, "nofw-data")
    shutil.rmtree(data, ignore_errors=True)
    seed.write(data)
    proc = start_launcher(ctx, ctx.inst, data, CLICK_SIZE)       # NO test switch: a missing or non-ok record means no phone server
    try:
        time.sleep(30)
        shot = os.path.join(ctx.shots, "no-firewall-run.png")
        st.check(osx.desktop_screenshot(shot), "screenshot of the desktop taken (%s)" % os.path.basename(shot))
        titles = [t for _, t, _ in osx.visible_windows()]
        st.data["visible_windows"] = titles
        st.check(not any(re.search(r"Security Alert|Windows Defender Firewall|Firewall", t, re.I) for t in titles), "no firewall dialog is on the desktop (windows: %s)" % titles)
        pids = set(ri.wall_pids(ctx.inst)) | {proc.pid}
        lis = [l for l in osx.listeners() if l[2] in pids]
        st.check(not lis, "no phone server: the app has no listening socket (listeners of the app: %s)" % lis)
        st.data["listeners"] = lis
        # the dialog could not be seen on a runner whose firewall service never prompts: say so
        st.note("a GitHub runner may never show the prompt; the missing socket is the proof that nothing could trigger it")
    finally:
        stop_launcher(ctx, proc)


def step_screens(ctx, st):
    """Windows screenshots for VIS (ruling 157). The wall shots show the NORMAL wall: the seed is the machine's own zone (the wall reads Windows' clock fields as
    the config's zone; a seed zone that is not the machine's is 3 hours off on a UTC runner and warns about the date) and a confirmed time store. One extra
    wall shot (wall-clock-warning) shows the warning on purpose. The overlays are taken from the window itself at 1280x720, not from the desktop."""
    if not (osx.IS_WINDOWS and not ctx.wine):
        return st.skip("needs the real Windows desktop")
    if not installed_ok(ctx, st):
        return
    exe = os.path.join(ctx.inst, "app", "mithnah.exe")
    now_ms = int(time.time() * 1000)
    st.note("seed zone %s (the machine's own, Windows offset %+d s); time store confirmed, last seen one minute ago" % (seed.machine_zone(), time.localtime().tm_gmtoff or 0))

    def app_shot(name, size, data):
        out = os.path.join(ctx.shots, name)
        subprocess.run([exe, "--data-dir", data, "--size", size, "--screenshot", out, "--exit-after", "6"], timeout=90, capture_output=True)
        st.check(os.path.exists(out) and os.path.getsize(out) > 10000, "%s written by the app (%s)" % (name, osx.png_size(out)))

    # 1. the wall itself, from the app's own screenshot switch, at two sizes: the normal wall
    for size in ("1920x1080", "1280x720"):
        data = os.path.join(ctx.work, "shot-data-" + size)
        shutil.rmtree(data, ignore_errors=True)
        seed.write(data)
        seed.write_time_store(data, now_ms - 60000)
        app_shot("wall-%s.png" % size, size, data)
    # 1b. the same wall with the clock-date warning, on purpose: the time store says this PC has already shown a time a year from now
    data = os.path.join(ctx.work, "shot-data-warning")
    shutil.rmtree(data, ignore_errors=True)
    seed.write(data)
    seed.write_time_store(data, now_ms + 400 * 86400 * 1000)
    app_shot("wall-clock-warning-1280x720.png", "1280x720", data)
    # 2. first run (onboarding): an empty data folder
    data = os.path.join(ctx.work, "shot-first-run")
    shutil.rmtree(data, ignore_errors=True)
    os.makedirs(data)
    app_shot("first-run-1920x1080.png", "1920x1080", data)

    # 3. the overlays, by their keys, 1280x720, the window's own pixels
    VK = {"help": 0x70, "settings": 0x72, "library": 0x73, "tracker": 0x74}
    # The no-firewall stage (before this one in the same job) leaves the installer's own record, firewall=skipped: with it the pairing screen opens but the
    # app starts no phone server and writes no pairing file (CI 49101500530: the screen was on the wall, the file never came). Ruling 136: a run that
    # needs the server writes firewall=ok, like the installer does when its step succeeds.
    install_info.set_firewall(ctx.inst, "ok")

    def run_wall(data, label):
        proc = start_launcher(ctx, ctx.inst, data, SHOT_SIZE + ctx.caps.test_args())
        time.sleep(15)
        hwnd, rect = wall_window(ctx, proc.pid)
        if not rect:
            st.check(False, "the app's window was found for the %s shots" % label)
            stop_launcher(ctx, proc)
            return None, None, None
        osx.bring_to_front(hwnd)
        return proc, hwnd, rect

    def window_shot(hwnd, name):
        p = os.path.join(ctx.shots, name)
        ok = osx.window_screenshot(hwnd, p)
        size = osx.png_size(p) if ok else None
        st.check(bool(size) and size[0] >= 1280 and size[1] >= 720, "%s: the window's own pixels, at least 1280x720 (got %s)" % (name, size))
        if not ok or not size or size[0] < 1280:       # keep the desktop capture too, so the crop can be seen
            osx.desktop_screenshot(os.path.join(ctx.shots, name.replace(".png", "-desktop.png")))

    data = os.path.join(ctx.work, "shot-keys")
    shutil.rmtree(data, ignore_errors=True)
    seed.write(data)
    seed.write_time_store(data, now_ms - 60000)
    proc, hwnd, rect = run_wall(data, "overlay")
    layout = None
    if proc:
        try:
            for name, vk in VK.items():
                osx.press_key(hwnd, vk)
                time.sleep(2.5)
                window_shot(hwnd, "overlay-%s-1280x720.png" % name)
                osx.press_key(hwnd, vk)       # the same key closes it again
                time.sleep(1.0)
            # the pairing screen: through the floating menu, like an operator; it is open when the app writes its pairing file
            pf = ctx.caps.pairing_file(data)
            layout = pairing_ui.open_pairing(rect, osx.click, pf, lambda: osx.press_key(hwnd, 0x1B), wait_s=15.0, press=lambda k: osx.press_named_key(hwnd, k)) if ctx.caps.has("test_hooks") else None
            st.check(layout is not None, "the pairing screen opened for its screenshot (menu layout %s)" % (layout,))
            if layout is None:      # what the wall looked like (a screen an earlier step left open ignores F2 and the clicks)
                window_shot(hwnd, "pairing-not-opened-window.png")
            if layout is not None:
                time.sleep(1.0)
                window_shot(hwnd, "pairing-1280x720.png")
                osx.press_key(hwnd, 0x1B)
        finally:
            stop_launcher(ctx, proc)

    # 4. the PIN gate: a PIN is set (test value, written into secrets.json), then the settings screen and the pairing screen ask for it
    data = os.path.join(ctx.work, "shot-pin")
    shutil.rmtree(data, ignore_errors=True)
    seed.write(data)
    seed.write_time_store(data, now_ms - 60000)
    seed.write_pin(data)
    proc, hwnd, rect = run_wall(data, "PIN gate")
    if proc:
        try:
            osx.press_key(hwnd, VK["settings"])
            time.sleep(3.0)
            window_shot(hwnd, "pin-gate-settings-1280x720.png")
            osx.press_key(hwnd, 0x1B)
            time.sleep(1.0)
            rows, row = layout or pairing_ui.LAYOUTS[0]
            pairing_ui.open_row_by_keys(lambda k: osx.press_named_key(hwnd, k), rows, row)
            time.sleep(3.0)
            window_shot(hwnd, "pin-gate-pairing-1280x720.png")
            osx.press_key(hwnd, 0x1B)
        finally:
            stop_launcher(ctx, proc)


STEPS = {"install": step_install, "mup-check": step_mup_check, "ten-minutes": step_ten_minutes, "city-weak": step_city_weak, "kill-hang": step_kill_hang,
         "splash-cases": step_splash_cases, "front": step_front,
         "mid-apply": step_mid_apply, "unarmed": step_unarmed, "bad-version": step_bad_version, "usb-full": step_usb_full, "feed-delta": step_feed_delta,
         "no-firewall": step_no_firewall, "screens": step_screens}
TITLES = {"install": "Real installer, silent, no firewall switch", "mup-check": "mup_tool check on the installed tree (ruling 23)",
          "ten-minutes": "Installer + launcher + real app, 10 minutes, 0 kills, 0 restarts, splash hidden, healthy",
          "city-weak": "First city search under the weak-PC cap (ruling 126)", "kill-hang": "Kill and hang the app: restarted, the splash up in every wait, the Task Manager opens over it",
          "splash-cases": "Another program's window beside the splash (ruling 850): what is seen is recorded; the splash is up, the launcher goes on, the foreground is not taken",
          "front": "The restarted wall is in front, whole, with the keyboard, and the splash fits the screen after a change of resolution",
          "mid-apply": "Launcher killed at three points mid-apply", "unarmed": "Staged but unarmed update is not applied by a launcher restart",
          "bad-version": "A version that never reports healthy rolls back, is marked bad, is not applied again",
          "usb-full": "Full package from a USB-style folder, applied with the real app", "feed-delta": "Delta package from a local feed, applied with the real app",
          "no-firewall": "No firewall rule: no dialog (ruling 120)", "screens": "Windows screenshots for VIS"}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--installer", default="")
    ap.add_argument("--install-dir", default="", help="an existing install (default: %%LOCALAPPDATA%%\\Programs\\Mithnah, made by the install step)")
    ap.add_argument("--acceptance-exe", default="", help="app\\mithnah.exe of the ACCEPTANCE build of the same SHA (ruling 135): the stages marked acceptance in contract.json run on a copy of the installed tree with this exe")
    ap.add_argument("--app-dir", default="", help="the real app tree for the apply steps (default: <install>\\app)")
    ap.add_argument("--fake-app", required=True)
    ap.add_argument("--stopper", default="")
    ap.add_argument("--work", default="")
    ap.add_argument("--out", default="out-acc")
    ap.add_argument("--only", default=",".join(ALL_STEPS))
    ap.add_argument("--minutes", type=float, default=10)
    ap.add_argument("--require-all", action="store_true", default=os.environ.get("ACCEPTANCE_REQUIRE_ALL") == "1", help="a step that WAITS FOR COMMIT 3 fails the run (the final SHA)")
    ap.add_argument("--wine", action="store_true", help="logic test of the scripts under Wine on Linux (stand-in trees); Windows-only steps wait")
    ap.add_argument("--wine-bin", default="wine")
    ap.add_argument("--skip-phone", action="store_true", help="ten-minutes without the phone row (the Wine run of ruling 160 has nobody to open the pairing screen)")
    a = ap.parse_args()

    ctx = Ctx()
    ctx.wine, ctx.wine_bin, ctx.stopper, ctx.minutes = a.wine, a.wine_bin, a.stopper, a.minutes
    ctx.skip_phone = a.skip_phone
    ctx.installer = os.path.abspath(a.installer) if a.installer else ""
    ctx.acc_exe = os.path.abspath(a.acceptance_exe) if a.acceptance_exe else ""
    ctx.inst = os.path.abspath(a.install_dir) if a.install_dir else os.path.join(os.environ.get("LOCALAPPDATA", ""), "Programs", "Mithnah")
    ctx.inst_shipped = ctx.inst
    ctx.app_dir_arg = os.path.abspath(a.app_dir) if a.app_dir else ""
    ctx.app_dir = ctx.app_dir_arg or (os.path.join(ctx.inst, "app") if not a.wine else "")
    ctx.tree = "shipped"
    ctx.out = os.path.abspath(a.out)
    ctx.shots = os.path.join(ctx.out, "screenshots")
    os.makedirs(ctx.shots, exist_ok=True)
    ctx.work = os.path.abspath(a.work) if a.work else tempfile.mkdtemp(prefix="acceptance-")
    os.makedirs(ctx.work, exist_ok=True)
    ctx.report = report.Report(ctx.out)
    refresh(ctx, ctx.app_dir_arg)
    # run_installed / run_scenarios read their settings from one namespace
    s.ARGS = argparse.Namespace(launcher=os.path.join(ctx.inst, "launcher.exe"), fake_app=os.path.abspath(a.fake_app), stopper=os.path.abspath(a.stopper) if a.stopper else "",
                                wine=a.wine, wine_bin=a.wine_bin, work=ctx.work, app_dir=ctx.app_dir)

    wanted = [x for x in a.only.split(",") if x]
    for x in wanted:
        if x not in STEPS:
            sys.exit("unknown step %s (known: %s)" % (x, ", ".join(ALL_STEPS)))
    for name in wanted:
        why_not = prepare_build(ctx, name)
        refresh(ctx, ctx.app_dir_arg)     # the install step may just have made the app this run talks to
        s.ARGS.app_dir = ctx.app_dir
        print("build for %s: %s; test switches in its exe: %s" % (name, ctx.tree, json.dumps(ctx.caps.summary())))
        st = ctx.report.begin(name, TITLES[name])
        st.data["build"] = build_of(name)
        try:
            if why_not:
                st.skip(why_not)
            else:
                STEPS[name](ctx, st)
        except hooks.Waits as w:
            st.waits(str(w))
        except Exception as e:     # never silent: a crashing step is a failed step
            traceback.print_exc()
            st.check(False, "the step ran to its end (%s: %s)" % (type(e).__name__, e))
        ctx.report.end(st)
        if st.status in ("waits", "skip") and os.environ.get("GITHUB_ACTIONS"):
            print("::warning title=%s::%s - %s" % (name, "WAITS FOR COMMIT 3" if st.status == "waits" else "NOT RUN HERE", "; ".join(st.notes)[:300]))
    table = ctx.report.write()
    c = ctx.report.counts()
    print("\n" + table + "\n\n%d passed, %d failed, %d waiting for commit 3, %d not run here" % (c["pass"], c["fail"], c["waits"], c["skip"]))
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write("### Acceptance (%s)\n\n%s\n\n" % (",".join(wanted), table))
    fail = c["fail"] > 0 or (a.require_all and (c["waits"] > 0 or c["skip"] > 0))
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main())
