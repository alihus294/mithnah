#!/usr/bin/env python3
"""Soak A (PHASE7-ORDERS.md "Done"): the real app, on a virtual X display, through 2 simulated years on an accelerated clock; memory flat.

    xvfb-run python3 tests/soak/soak_a.py --app build/app/mithnah --out out-soak [--years 2] [--speed 50000]

Runs on the ACCEPTANCE build of the SAME SHA (ruling 135: --test-clock-speed exists only there). The app's test switches (tests/acceptance/contract.json:
--test-hooks and --test-clock-speed) make its ONE time source run `speed` simulated seconds per real second. Without them this script says WAITS FOR COMMIT 3 and exits 3 (never 0): nothing was proven.
The app runs under Xvfb (not offscreen): the pairing screen is opened with xdotool, because the app writes its pairing file only while that screen is open.
Judged: the process is still alive after the simulated span; the phone dashboard's own clock (serverTimeUtcMs) moved by the simulated span (+-1 day);
resident memory grew by at most --rss-growth-mb (default 10) between the median of the first 10% of samples after a 5% warm-up and the median of the last
10%; the paired phone's connection was re-opened at most 3 times over the span (the script answers the wall's pings, so a drop is a finding); the day rollover
and the weekly restart exit codes (75/76) are NOT followed here (the app runs without a launcher: `--test-hooks` must then keep it running, which is part of
what this proves). The app's own logs are not read for crash lines.
"""
import argparse
import json
import os
import statistics
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "acceptance"))
from lib import hooks, pairing_ui, phone, seed  # noqa: E402


def rss_mb(pid):
    try:
        with open("/proc/%d/status" % pid) as f:
            for line in f:
                if line.startswith("VmRSS:"):
                    return int(line.split()[1]) / 1024.0
    except OSError:
        return None
    return None


MAX_RECONNECTS = 3


def keep_phone(ph, state, problems):
    """A phone page answers the wall's pings by itself; this script only reads its socket when it asks, so over a long span the wall would close the
    idle connection (local run: 'Broken pipe' after about 4 minutes). Reading here answers the pings and drops the pushes. A connection the wall closed
    anyway, or a stream that a frame cut short by the 0.5 s read left out of step (ValueError), is re-opened with the device token the pairing gave and
    counted in state["reconnects"]. Returns the (possibly new) phone, or False when it cannot be kept (a verdict line is added to `problems`)."""
    try:
        ph.drain(0.5)
        ph.pushes.clear()
        if ph.closed is None:
            return ph
    except (OSError, phone.PhoneError, ValueError):
        pass
    try:
        host, port, token = ph.host, ph.port, ph.device_token
        try:
            ph.close()
        except OSError:
            pass
        new = phone.Phone(host, port)
        new.resume(token)
        state["reconnects"] += 1
        print("the phone connection was lost or out of step: re-opened with the device token (re-open %d)" % state["reconnects"], flush=True)
        return new
    except Exception as e:  # noqa: BLE001
        problems.append("the paired phone could not be kept connected: %s" % e)
        return False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--app", required=True)
    ap.add_argument("--out", default="out-soak")
    ap.add_argument("--years", type=float, default=2.0)
    ap.add_argument("--speed", type=float, default=50000.0, help="simulated seconds per real second (2 years at 50000 take about 21 minutes)")
    ap.add_argument("--rss-growth-mb", type=float, default=10.0)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    caps = hooks.Capabilities(a.app)
    print("test switches in the app: %s" % json.dumps(caps.summary()))
    if not caps.has("test_hooks", "clock_speed"):
        print("WAITS FOR COMMIT 3: the app has no switch %s" % ", ".join("--" + n for n in caps.missing("test_hooks", "clock_speed")))
        return 3
    span = a.years * 365 * 86400
    real = span / a.speed
    data = os.path.join(a.out, "data")
    seed.write(data)
    # a real (virtual) display, not offscreen: 7-INT writes the pairing file only while the pairing screen is open, and that is opened by a click
    env = dict(os.environ)
    # A build tree has no <folder of the exe>/content (only the staged tree does): without zone rules the app shows "time data could not be loaded" and has no
    # time source, so the phone server (which needs one) never starts and no pairing file is ever written, whatever is clicked (soak run 49168510973;
    # the same cause as e2e-app). The source tree's content/ holds the same data/ and tz/ the stage copies.
    env.setdefault("MITHNAH_CONTENT_DIR", os.path.abspath(os.path.join(HERE, "..", "..", "content")))
    if not os.environ.get("DISPLAY"):
        print("no DISPLAY: run this under xvfb-run (the pairing screen is opened with xdotool)")
        return 1
    from lib import osx
    if not osx.wait_for_display():
        print("the X display %s did not come up within 60 s" % env["DISPLAY"])
        return 1
    proc = subprocess.Popen([a.app, "--data-dir", data, "--size", "1024x576"] + caps.test_args(("clock_speed", a.speed)), env=env,
                            stdout=open(os.path.join(a.out, "app.log"), "w"), stderr=subprocess.STDOUT)
    t0 = time.monotonic()
    samples, problems, ph, first_utc = [], [], None, None
    phone_state = {"reconnects": 0}
    pf = caps.pairing_file(data)
    opened = pairing_ui.open_pairing_x11(proc.pid, pf)
    if not opened:
        problems.append("the pairing screen could not be opened with xdotool (menu clicks)")
    csv_path = os.path.join(a.out, "soak-a.csv")
    with open(csv_path, "w") as fh:
        fh.write("real_s,rss_mb,simulated_days\n")
        while time.monotonic() - t0 < real:
            if proc.poll() is not None:
                problems.append("the app ended after %.0f s (rc=%s), %.1f simulated days" % (time.monotonic() - t0, proc.returncode, (time.monotonic() - t0) * a.speed / 86400))
                break
            if ph is None and os.path.exists(pf):
                try:
                    info = json.load(open(pf, encoding="utf-8"))
                    ph = phone.Phone(info.get("host", "127.0.0.1"), info["port"])
                    ph.pair_by_code(info["code"])
                    first_utc = ph.snapshot["dashboard"]["serverTimeUtcMs"]
                except Exception as e:
                    problems.append("phone pairing failed: %s" % e)
                    ph = False
            if ph:
                ph = keep_phone(ph, phone_state, problems)
            m = rss_mb(proc.pid)
            if m is not None:
                samples.append(m)
                fh.write("%.0f,%.1f,%.1f\n" % (time.monotonic() - t0, m, (time.monotonic() - t0) * a.speed / 86400))
                fh.flush()
            time.sleep(10)
    clock_moved = None
    if ph:
        try:
            ph = keep_phone(ph, phone_state, problems) or ph      # the last stretch since the loop's last read may have dropped it too
            snap = ph.refresh()
            clock_moved = (snap["dashboard"]["serverTimeUtcMs"] - first_utc) / 1000.0
        except Exception as e:
            problems.append("could not read the app's clock at the end: %s" % e)
        try:
            ph.close()
        except OSError:
            pass
    if phone_state["reconnects"] > MAX_RECONNECTS:
        problems.append("the paired phone's connection was re-opened %d times (limit %d)" % (phone_state["reconnects"], MAX_RECONNECTS))
    alive = proc.poll() is None
    if alive:
        proc.terminate()
        try:
            proc.wait(timeout=30)
        except subprocess.TimeoutExpired:
            proc.kill()
    out = {"years": a.years, "speed": a.speed, "real_seconds": round(time.monotonic() - t0), "alive_at_end": alive, "problems": problems, "samples": len(samples),
           "clock_moved_s": clock_moved, "phone_reconnects": phone_state["reconnects"]}
    verdict = []

    def check(ok, text):
        verdict.append((bool(ok), text))
        print(("PASS  " if ok else "FAIL  ") + text, flush=True)

    check(alive and not problems, "the app ran through the whole simulated span (%s)" % (problems or "no problem"))
    if clock_moved is not None:
        check(abs(clock_moved - span) < 86400, "the app's own clock moved by %.1f simulated days (wanted %.1f)" % (clock_moved / 86400, span / 86400))
    else:
        check(False, "the app's clock could be read through a paired phone")
    if ph or phone_state["reconnects"]:
        check(phone_state["reconnects"] <= MAX_RECONNECTS, "the paired phone's connection was re-opened %d time(s) over the span (limit %d)" % (phone_state["reconnects"], MAX_RECONNECTS))
    n = len(samples)
    if n >= 20:
        warm = int(n * 0.05)
        head = samples[warm:warm + max(3, int(n * 0.10))]
        tail = samples[-max(3, int(n * 0.10)):]
        grow = round(statistics.median(tail) - statistics.median(head), 2)
        out["rss_growth_mb"] = grow
        check(grow <= a.rss_growth_mb, "resident memory grew by %s MB (first 10%% median %.1f, last 10%% median %.1f; limit %s)" % (grow, statistics.median(head), statistics.median(tail), a.rss_growth_mb))
    else:
        check(False, "enough memory samples (%d)" % n)
    out["checks"] = [{"ok": o, "text": t} for o, t in verdict]
    with open(os.path.join(a.out, "soak-a.json"), "w", encoding="utf-8") as f:
        json.dump(out, f, indent=1)
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write("### Soak A (%.1f simulated years)\n\n" % a.years + "\n".join("- %s %s" % ("PASS" if o else "**FAIL**", t) for o, t in verdict) + "\n")
    return 0 if all(o for o, _ in verdict) else 1


if __name__ == "__main__":
    sys.exit(main())
