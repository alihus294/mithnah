#!/usr/bin/env python3
"""Playwright (the real phone page) against the REAL app binary on Linux (wave 4, ruling 115).

    xvfb-run -a python3 tests/acceptance/e2e-app/run_e2e_app.py --app build/app/mithnah [--e2e-node-modules tests/e2e/node_modules]

The SHIPPED build (ruling 135) is started on a virtual display with --test-hooks (tests/acceptance/contract.json), which makes it write its pairing code and
port to a file in its data folder (ruling 116) while the pairing screen is open: the script opens that screen with xdotool first, by keys F2 + arrows + Enter (ruling 168), clicks only as a fallback, then reads the
file and runs specs/real-app.spec.mjs with E2E_APP_URL / E2E_APP_CODE set.
Exit codes: 0 passed, 1 failed, 3 WAITS FOR COMMIT 3 (the app has no such switch yet: never reported as a pass; the CI step shows it as a warning).
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
from lib import hooks, pairing_ui, seed  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--app", required=True)
    ap.add_argument("--e2e-node-modules", default=os.path.join(HERE, "..", "..", "e2e", "node_modules"))
    ap.add_argument("--out", default="out-e2e-app")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    caps = hooks.Capabilities(a.app)
    if not caps.has("test_hooks"):
        msg = "WAITS FOR COMMIT 3: the app has no switch %s" % ", ".join("--" + n for n in caps.missing("test_hooks"))
        print(msg)
        if os.environ.get("GITHUB_ACTIONS"):
            print("::warning title=e2e-app::" + msg)
        summary = os.environ.get("GITHUB_STEP_SUMMARY")
        if summary:
            with open(summary, "a", encoding="utf-8") as f:
                f.write("### e2e-app (Playwright against the real app)\n\n**%s**\n" % msg)
        return 3
    link = os.path.join(HERE, "node_modules")
    if not os.path.exists(link):
        if not os.path.isdir(a.e2e_node_modules):
            print("no node_modules for Playwright at %s (run `npm ci` in tests/e2e)" % a.e2e_node_modules)
            return 1
        os.symlink(os.path.abspath(a.e2e_node_modules), link)
    data = tempfile.mkdtemp(prefix="e2e-app-")
    seed.write(data)
    env = dict(os.environ)
    # A build tree has no <folder of the exe>/content (only the staged tree does): without zone rules the app has no time source, and the phone server
    # (which needs one) never starts, so no pairing file is ever written even though the screen opens (CI 49101500530). The source tree's content/
    # holds the same data/ and tz/ the stage copies.
    env.setdefault("MITHNAH_CONTENT_DIR", os.path.abspath(os.path.join(HERE, "..", "..", "..", "content")))
    print("content dir for the app: %s" % env["MITHNAH_CONTENT_DIR"])
    if not env.get("DISPLAY"):
        print("no DISPLAY: run this under xvfb-run (the pairing screen is opened with xdotool)")
        return 1
    from lib import osx
    if not osx.wait_for_display():
        print("the X display %s did not come up within 60 s" % env["DISPLAY"])
        return 1
    proc = subprocess.Popen([a.app, "--data-dir", data, "--size", "1024x576"] + caps.test_args(), env=env, stdout=open(os.path.join(a.out, "app.log"), "w"),
                            stderr=subprocess.STDOUT)
    try:
        pf = caps.pairing_file(data)
        if not pairing_ui.open_pairing_x11(proc.pid, pf):
            print("the pairing screen could not be opened with xdotool (app alive: %s)" % (proc.poll() is None))
            shot = shutil.which("import")          # ImageMagick: what the virtual screen shows (a screen the keys never reached, a screen that opened without the file)
            if shot:
                subprocess.run([shot, "-window", "root", os.path.join(a.out, "screen-at-failure.png")], env=env, timeout=30)
            try:
                with open(os.path.join(a.out, "app.log"), encoding="utf-8", errors="replace") as f:
                    print("app.log (tail):\n" + "".join(f.readlines()[-30:]))
            except OSError:
                pass
            return 1
        end = time.monotonic() + 60
        info = None
        while time.monotonic() < end and info is None:
            if proc.poll() is not None:
                print("the app ended before it wrote its pairing file (rc=%s)" % proc.returncode)
                return 1
            try:
                with open(pf, encoding="utf-8") as f:
                    info = json.load(f)
            except (OSError, ValueError):
                time.sleep(0.25)
        if info is None:
            print("no pairing file %s within 60 s" % pf)
            return 1
        env.update(E2E_APP_URL="http://%s:%d/" % (info.get("host", "127.0.0.1"), info["port"]), E2E_APP_CODE=str(info["code"]))
        npx = shutil.which("npx") or "npx"
        rc = subprocess.run([npx, "playwright", "test", "-c", os.path.join(HERE, "playwright.config.mjs")], cwd=HERE, env=env).returncode
        return 0 if rc == 0 else 1
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=20)
        except subprocess.TimeoutExpired:
            proc.kill()
        shutil.rmtree(data, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
