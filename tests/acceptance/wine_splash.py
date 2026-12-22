#!/usr/bin/env python3
"""tools/ci/wine_ten_minutes.sh: the screen of its Xvfb as a PNG, and what that PNG shows. A picture under WINE: it says nothing about real Windows 7.

    python3 -I tests/acceptance/wine_splash.py --tree <launcher.exe> <launcher_fake_app.exe> <work folder>      makes the installation to run, prints it
    python3 -I tests/acceptance/wine_splash.py <Xvfb screen file> <out.png>      exit 0: the splash is on it; 1: it is not, or there is no picture
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import acceptance  # noqa: E402
from lib import xwd  # noqa: E402


def describe_splash(png):
    """What the pixels show, not what was meant to be there: the splash is its background in the corners and its gold somewhere."""
    w, h, rows = acceptance.make_splash.read_png(png)
    corners = [rows[0][0], rows[0][w - 1], rows[h - 1][0], rows[h - 1][w - 1]]
    splash = all(c == acceptance.make_splash.BG for c in corners) and any(acceptance.make_splash.FG in row for row in rows)
    return "%s (%dx%d); the words below the minaret: %s" % ("the splash" if splash else "NOT the splash", w, h, acceptance.words_on_the_splash(png))


def crash_tree(launcher, fake_app, work):
    """The installation of case (b) of splash-cases: the launcher over a fake app that ends as a crash at every start."""
    s = acceptance.s
    s.ARGS = argparse.Namespace(launcher=launcher, fake_app=fake_app, work=work)
    return s.fresh_install("splash-wine", s.version_files("1.0.0", mode="crash"), "1.0.0")


def main(screen, png):
    try:
        xwd.to_png(screen, png)
        said = describe_splash(png)
    except (OSError, ValueError) as e:
        said = "no picture: %s" % e
    print("WINE, NOT WINDOWS 7: %s shows %s" % (os.path.basename(png), said))
    return 0 if said.startswith("the splash") else 1


if __name__ == "__main__":
    if sys.argv[1] == "--tree":
        print(crash_tree(*sys.argv[2:5]))
    else:
        sys.exit(main(*sys.argv[1:3]))
