"""Opens the pairing screen of the real wall (7-INT writes test-pairing.json only WHILE it is open, so the scripts open it first).

The way in is the floating menu, as an operator would. First by KEYS (ruling 168: F2 opens the menu, Up/Down move, Enter opens the entry; no pointer,
no window geometry, no focus tricks beyond the key going to the front window), then, when the keys did not bring the screen up, by clicks: the
"القائمة" button in the corner, then the row "إقران الجوال". The selection of the menu is kept between openings (it starts at the first row and
is never reset), so the keys first press Up as many times as there are rows (it stops at the first row) and then Down to the entry. Click positions
follow from the layout code (app/shell/floating_menu.cpp, app/theme/tokens.cpp: one design unit u = min(W / 1920, H / 1080), clamped to 0.4..3):

  button: x = 24u, y = H - 96u - 24u, 280u x 96u
  panel:  x = 24u, 680u wide, rows of 110u, 12u padding, bottom = H - 24u - 110u; the rows are the projector's button (ruling 902) and the overlays that exist, in this order:
          projector, settings, library, favourites, tracker, pairing, help, quit   (pairing is row 5 of 8; row 4 of 7 when favourites is not registered)

A window must be fully on the screen for the clicks to land: the callers start the app with --size 1024x576 (a runner desktop is 1024x768).
"""
import os
import time


def unit(w, h):
    return max(0.4, min(3.0, min(w / 1920.0, h / 1080.0)))


def menu_click_points(w, h, rows=8, row=5):
    """((button_x, button_y), (row_x, row_y)) in window-client coordinates."""
    u = unit(w, h)
    button = (24 * u + 140 * u, h - 96 * u - 24 * u + 48 * u)
    row_h, pad = 110 * u, 12 * u
    panel_h = row_h * rows + 2 * pad
    top = h - panel_h - 24 * u - 110 * u
    return button, (24 * u + 340 * u, top + pad + row * row_h + row_h / 2)


LAYOUTS = ((8, 5), (7, 4))     # (rows shown, index of the pairing row)


def key_sequence(rows, row, clear=3):
    """The key names that open entry `row` of a menu with `rows` entries: Escape x clear (closes a screen an earlier step left open: F2 is ignored
    while any other screen is open), F2, Up x rows (to the first row; a menu opens on its first row anyway), Down x row, Enter."""
    return ["Escape"] * clear + ["F2"] + ["Up"] * rows + ["Down"] * row + ["Return"]


def open_row_by_keys(press, rows, row, pause=0.35):
    """press(name) sends one key ("F2", "Up", "Down", "Return") to the wall's window."""
    seq = key_sequence(rows, row)
    for name in seq:
        press(name)
        time.sleep(1.0 if name == "F2" else pause)


def open_row_by_clicks(client_rect, click, rows, row):
    x0, y0, w, h = client_rect
    (bx, by), (rx, ry) = menu_click_points(w, h, rows, row)
    click(x0 + bx, y0 + by)
    time.sleep(1.0)
    click(x0 + rx, y0 + ry)


def open_pairing(client_rect, click, pairing_file, escape, wait_s=8.0, press=None):
    """Tries each known layout of the menu until `pairing_file` appears: first by keys (when `press` is given), then by clicks.
    client_rect = (x, y, w, h) on the screen; click(x, y); press(name); escape() closes an overlay. Returns the layout that worked, or None."""
    methods = (["keys"] if press else []) + ["clicks"]
    for method in methods:
        for rows, row in LAYOUTS:
            try:
                os.remove(pairing_file)
            except OSError:
                pass
            if method == "keys":
                open_row_by_keys(press, rows, row)
            else:
                open_row_by_clicks(client_rect, click, rows, row)
            end = time.monotonic() + wait_s
            while time.monotonic() < end:
                if os.path.exists(pairing_file):
                    return (rows, row)
                time.sleep(0.25)
            escape()
            time.sleep(0.5)
            escape()
            time.sleep(0.5)
    return None


def open_pairing_x11(pid, pairing_file, timeout=60.0):
    """Linux (Xvfb + xdotool): finds the window of `pid`, then open_pairing(). Returns the layout or None."""
    from . import osx
    end = time.monotonic() + timeout
    rect = None
    while time.monotonic() < end and not rect:
        rect = osx.x11_window_rect(pid)
        time.sleep(0.5)
    if not rect:
        print("pairing screen: no visible window of pid %s after %.0f s (%s)" % (pid, timeout, osx.x11_diagnostics(pid)))
        return None
    ids = osx.x11_window_ids(pid)
    osx.x11_focus(rect, ids[-1] if ids else None)
    time.sleep(1.0)
    got = open_pairing(rect, osx.x11_click, pairing_file, osx.x11_escape, press=osx.x11_key)
    if got is None:
        print("pairing screen: keys and clicks opened nothing; window %s; %s" % (rect, osx.x11_diagnostics(pid)))
    return got
