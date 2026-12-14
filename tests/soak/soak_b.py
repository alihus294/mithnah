#!/usr/bin/env python3
"""Soak B (PHASE7-ORDERS.md "Done"): the INSTALLED product (the SHIPPED build: ruling 135) on Windows for 5 real hours with scripted phone commands and a slideshow.

    python tests/soak/soak_b.py --installer Mithnah-setup.exe --out out-soak [--hours 5] [--baseline-minutes 30]

Passes when, after the first 30 minutes (the baseline window is minutes 30-35):
  * the app's working set grew by at most 5 MB (median of the last 10 samples against the median of the baseline window);
  * its GDI and USER handle counts are flat (the same two medians, at most 5 more);
  * the launcher.log shows ONE start of the app, 0 kills and 0 restarts, and the launcher is still running at the end;
  * every phone command was answered.
The phone part needs the app's test switch (ruling 116); without it the run still measures the installed product alone and says
WAITS FOR COMMIT 3 for the phone commands: the step is then not a pass of the Done row.
One line per minute goes to soak-b.csv as it happens, so a cut-off run still leaves its curve.
"""
import argparse
import csv
import json
import os
import statistics
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ACC = os.path.join(HERE, "..", "acceptance")
sys.path.insert(0, ACC)
sys.path.insert(0, os.path.join(HERE, "..", "integration", "launcher"))
sys.path.insert(0, os.path.join(HERE, "..", "integration", "app"))
import run_scenarios as s  # noqa: E402
import run_installed as ri  # noqa: E402
from lib import hooks, install_info, osx, pairing_ui, phone, seed  # noqa: E402


def read(p):
    return s.read(p)


class Commander:
    """The scripted phone: one cycle of commands about every minute."""

    def __init__(self, host, port, code):
        self.ph = phone.Phone(host, port)
        self.ph.pair_by_code(code)
        self.sent = 0
        self.errors = []
        self.i = 0
        r = self.ph.request("library.browse", {"kind": "dua", "offset": 0, "limit": 5})
        items = r.get("payload", {}).get("items", []) if r.get("type") == "library.result" else []
        self.deck = (items[0]["kind"], items[0]["id"]) if items else ("dua", "kumayl")

    def cmd(self, type_, payload=None):
        self.sent += 1
        try:
            r = self.ph.request(type_, payload or {}, timeout=20)
        except Exception as e:
            self.errors.append("%s: %s" % (type_, e))
            return None
        if r.get("type") == "error" and r["payload"].get("code") not in ("busy", "conflict"):
            self.errors.append("%s: %s" % (type_, r["payload"]))
        return r

    def cycle(self):
        self.i += 1
        c = self.cmd
        c("library.open", {"kind": self.deck[0], "id": self.deck[1]})
        for _ in range(5):
            c("slideshow.next")
            time.sleep(4)
        c("slideshow.blank", {"on": True})
        time.sleep(2)
        c("slideshow.blank", {"on": False})
        c("slideshow.close")
        c("tracker.open", {"rakahs": 4})
        c("tracker.next")
        c("tracker.close")
        c("announcement.set", {"text": "تجربة الثبات %d" % self.i, "enabled": True})
        c("announcement.set", {"text": "", "enabled": False})
        c("location.searchCities", {"query": "النجف", "limit": 5})
        c("state.get")
        self.ph.drain(0.2)

    def close(self):
        self.ph.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--installer", required=True)
    ap.add_argument("--out", default="out-soak")
    ap.add_argument("--hours", type=float, default=5.0)
    ap.add_argument("--baseline-minutes", type=float, default=30.0)
    ap.add_argument("--ws-growth-mb", type=float, default=5.0)
    ap.add_argument("--handle-growth", type=int, default=5)
    ap.add_argument("--fake-app", default="")
    ap.add_argument("--stopper", default="")
    a = ap.parse_args()
    if not osx.IS_WINDOWS:
        sys.exit("soak B runs on real Windows (the installed product)")
    # The launcher hands --launcher-data-dir to the app unchanged and starts the app in the INSTALL folder: a relative path then names a different folder
    # for the app than for this script (soak B on Y: the app ran in first-run onboarding in <install>\out-soak\b\data, nobody could pair).
    a.out = os.path.abspath(a.out)
    os.makedirs(a.out, exist_ok=True)
    inst = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "Mithnah")
    rc = subprocess.run([os.path.abspath(a.installer), "/S"], timeout=300).returncode
    if rc != 0:
        sys.exit("silent install failed (rc=%s)" % rc)
    s.ARGS = argparse.Namespace(wine=False, wine_bin="wine", stopper=a.stopper, fake_app=a.fake_app, launcher=os.path.join(inst, "launcher.exe"), work=a.out, app_dir="")
    caps = hooks.Capabilities(os.path.join(inst, "app", "mithnah.exe"))
    install_info.set_firewall(inst, "ok")      # ruling 136: what the installer writes when its firewall step succeeded; the acceptance job's no-firewall run covers the other case
    data = os.path.join(a.out, "data")
    if not os.path.isabs(data):
        sys.exit("soak B: the data folder must be an absolute path (the launcher passes it to the app, which starts in the install folder): %r" % data)
    seed.write(data)
    proc = subprocess.Popen([os.path.join(inst, "launcher.exe"), "--launcher-data-dir=" + data, "--size", "1024x576"] + caps.test_args(),
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t0 = time.monotonic()
    end = t0 + a.hours * 3600
    rows, problems, notes = [], [], []
    cmdr = None
    phone_state = "waits" if not caps.has("test_hooks") else "pending"
    if phone_state == "waits":
        notes.append(str(hooks.Waits(caps.missing("test_hooks"), "scripted phone commands need the test switch")))
        print("WAITS " + notes[-1], flush=True)
    csv_path = os.path.join(a.out, "soak-b.csv")
    with open(csv_path, "w", newline="") as fh:
        w = csv.writer(fh)
        w.writerow(["minute", "app_pid", "ws_mb", "private_mb", "gdi", "user", "phone_commands", "phone_errors"])
        next_cycle = t0 + 120
        minute = 0
        while time.monotonic() < end:
            time.sleep(max(0.0, t0 + minute * 60 - time.monotonic()))
            if proc.poll() is not None:
                problems.append("the launcher ended at minute %d (rc=%s)" % (minute, proc.returncode))
                break
            pids = ri.wall_pids(inst)
            c = osx.process_counters(pids[0]) if pids else None
            if c:
                rows.append((minute, c))
            w.writerow([minute, pids[0] if pids else "", c and c["ws_mb"], c and c["private_mb"], c and c["gdi"], c and c["user"],
                        cmdr.sent if cmdr else 0, len(cmdr.errors) if cmdr else 0])
            fh.flush()
            if phone_state == "pending" and minute >= 1:
                try:
                    pf = caps.pairing_file(data)
                    # 7-INT writes the pairing file only while the pairing screen is open: open it first (floating menu), then close it again
                    hwnd = rect = None
                    for pid, _t, h in osx.visible_windows():
                        if pid in set(ri.wall_pids(inst)):
                            hwnd, rect = h, osx.client_rect(h)
                    if not rect or not pairing_ui.open_pairing(rect, osx.click, pf, lambda: osx.press_key(hwnd, 0x1B),
                                                                                press=lambda k: osx.press_named_key(hwnd, k), wait_s=15.0):
                        raise RuntimeError("the pairing screen could not be opened (data folder %s)" % data)
                    info = json.load(open(pf, encoding="utf-8"))
                    cmdr = Commander(info.get("host", "127.0.0.1"), info["port"], info["code"])
                    osx.press_key(hwnd, 0x1B)       # the pairing screen is closed again: the wall shows its slideshow for the rest of the run
                    phone_state = "running"
                except Exception as e:
                    problems.append("pairing the scripted phone failed: %s" % e)
                    phone_state = "failed"
            if cmdr and time.monotonic() >= next_cycle and phone_state == "running":
                try:
                    cmdr.cycle()
                except Exception as e:
                    problems.append("a phone cycle broke at minute %d: %s" % (minute, e))
                    phone_state = "failed"
                next_cycle = time.monotonic() + 30
            minute += 1
    # the verdict
    log = read(os.path.join(inst, "update", "launcher.log"))
    alive = proc.poll() is None
    if cmdr:
        cmdr.close()
    rc = ri.stop(proc) if (alive and a.stopper) else None
    base = [c for m, c in rows if a.baseline_minutes <= m < a.baseline_minutes + 5]
    last = [c for m, c in rows][-10:]
    result = {"hours": a.hours, "samples": len(rows), "problems": problems, "notes": notes, "launcher_alive_at_end": alive, "stop_rc": rc,
              "app_starts": log.count("event=app.started"), "phone": phone_state, "phone_commands": cmdr.sent if cmdr else 0,
              "phone_errors": cmdr.errors[:20] if cmdr else []}
    verdict = []

    def check(ok, text):
        verdict.append((bool(ok), text))
        print(("PASS  " if ok else "FAIL  ") + text, flush=True)

    check(alive and not problems, "the launcher and the app ran for the whole time (%s)" % (problems or "no problem"))
    check(log.count("event=app.started") == 1 and "event=app.failed" not in log and "event=backoff" not in log, "0 kills and 0 restarts in launcher.log (starts: %d)" % log.count("event=app.started"))
    if base and last:
        med = lambda xs, k: statistics.median(x[k] for x in xs)
        for k, lim, unit in (("ws_mb", a.ws_growth_mb, "MB"), ("gdi", a.handle_growth, ""), ("user", a.handle_growth, "")):
            grow = round(med(last, k) - med(base, k), 2)
            result[k + "_growth"] = grow
            check(grow <= lim, "%s grew by %s%s after the first %d minutes (baseline median %s, last 10 samples median %s; limit %s)" %
                  (k, grow, unit, a.baseline_minutes, med(base, k), med(last, k), lim))
    else:
        check(False, "enough samples to judge growth (baseline window %d, last %d): the run was shorter than %d + 5 minutes" % (len(base), len(last), a.baseline_minutes))
    if phone_state == "running":
        check(cmdr is not None and not cmdr.errors, "every scripted phone command was answered (%d sent, %d error(s))" % (cmdr.sent, len(cmdr.errors)))
    else:
        print("WAITS the scripted phone commands: %s" % ("; ".join(notes) or phone_state), flush=True)
    result["checks"] = [{"ok": o, "text": t} for o, t in verdict]
    with open(os.path.join(a.out, "soak-b.json"), "w", encoding="utf-8") as f:
        json.dump(result, f, indent=1, ensure_ascii=False)
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write("### Soak B (%.1f h)\n\n" % a.hours + "\n".join("- %s %s" % ("PASS" if o else "**FAIL**", t) for o, t in verdict) +
                    ("\n- **WAITS FOR COMMIT 3** scripted phone commands: %s" % "; ".join(notes) if phone_state == "waits" else "") + "\n")
    return 0 if all(o for o, _ in verdict) and phone_state != "failed" else 1


if __name__ == "__main__":
    sys.exit(main())
