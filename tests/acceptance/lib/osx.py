"""The few operating-system things the acceptance and soak scripts need, for native Windows (CI) and, for the logic tests of the scripts only, Wine on Linux
(`wine=True`: the same questions answered with signals and pgrep, as tests/integration/app/run_installed.py does). Windows-only parts use ctypes and
PowerShell; they run for the first time on the Windows runner."""
import os
import subprocess
import sys
import time

IS_WINDOWS = os.name == "nt"


def run(cmd, timeout=120):
    return subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)


def kill_tree(pid, wine=False, pattern=None):
    """End a process and everything it started, at once (a power cut as far as the launcher can tell)."""
    if wine:
        if pattern:
            subprocess.run(["pkill", "-9", "-f", pattern])
        return
    subprocess.run(["taskkill", "/F", "/T", "/PID", str(pid)], capture_output=True)


def kill_pid(pid, wine=False):
    if wine:
        import signal
        os.kill(pid, signal.SIGKILL)
    else:
        subprocess.run(["taskkill", "/F", "/PID", str(pid)], capture_output=True)


def powershell(script, timeout=120):
    exe = "powershell" if IS_WINDOWS else "pwsh"
    return run([exe, "-NoProfile", "-NonInteractive", "-Command", script], timeout)


def desktop_screenshot(path):
    """The whole virtual desktop as a PNG (the same capture as tools/ci/footprint.ps1). Returns True when a file was written."""
    if not IS_WINDOWS:
        return False
    ps = ("Add-Type -AssemblyName System.Windows.Forms, System.Drawing; "
          "$b = [System.Windows.Forms.SystemInformation]::VirtualScreen; $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height; "
          "$g = [System.Drawing.Graphics]::FromImage($bmp); $g.CopyFromScreen($b.Left, $b.Top, 0, 0, $bmp.Size); "
          "$bmp.Save('%s', [System.Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $bmp.Dispose()" % path.replace("'", "''"))
    try:
        powershell(ps)
    except Exception:
        return False
    return os.path.exists(path) and os.path.getsize(path) > 2000


def visible_windows():
    """[(pid, title, hwnd)] of every visible top-level window on this desktop (Windows only)."""
    if not IS_WINDOWS:
        return []
    import ctypes
    from ctypes import wintypes
    user32 = ctypes.windll.user32
    out = []
    proto = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

    def cb(hwnd, _):
        if user32.IsWindowVisible(hwnd):
            n = user32.GetWindowTextLengthW(hwnd)
            buf = ctypes.create_unicode_buffer(n + 1)
            user32.GetWindowTextW(hwnd, buf, n + 1)
            pid = wintypes.DWORD()
            user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
            out.append((pid.value, buf.value, hwnd))
        return True

    user32.EnumWindows(proto(cb), 0)
    return out


def listeners(pid=None):
    """[(address, port, pid)] of TCP sockets in LISTENING state (netstat -ano; Windows only)."""
    if not IS_WINDOWS:
        return []
    res = []
    for line in run(["netstat", "-ano", "-p", "tcp"]).stdout.splitlines():
        parts = line.split()
        if len(parts) >= 5 and parts[0] == "TCP" and parts[3] == "LISTENING":
            addr, _, port = parts[1].rpartition(":")
            if pid is None or int(parts[4]) == pid:
                res.append((addr.strip("[]"), int(port), int(parts[4])))
    return res


def process_counters(pid):
    """{'ws_mb', 'private_mb', 'gdi', 'user'} of a process (Windows only; None when it cannot be opened)."""
    if not IS_WINDOWS:
        return None
    import ctypes
    from ctypes import wintypes

    class PMC(ctypes.Structure):
        _fields_ = [("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD), ("PeakWorkingSetSize", ctypes.c_size_t), ("WorkingSetSize", ctypes.c_size_t),
                    ("QuotaPeakPagedPoolUsage", ctypes.c_size_t), ("QuotaPagedPoolUsage", ctypes.c_size_t),
                    ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t), ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
                    ("PagefileUsage", ctypes.c_size_t), ("PeakPagefileUsage", ctypes.c_size_t), ("PrivateUsage", ctypes.c_size_t)]

    k32, user32 = ctypes.windll.kernel32, ctypes.windll.user32
    k32.OpenProcess.restype = wintypes.HANDLE
    h = k32.OpenProcess(0x1000 | 0x0400, False, pid)   # QUERY_LIMITED_INFORMATION | QUERY_INFORMATION
    if not h:
        return None
    try:
        pmc = PMC()
        pmc.cb = ctypes.sizeof(PMC)
        if not ctypes.windll.psapi.GetProcessMemoryInfo(h, ctypes.byref(pmc), pmc.cb):
            return None
        return {"ws_mb": round(pmc.WorkingSetSize / 1048576, 2), "private_mb": round(pmc.PrivateUsage / 1048576, 2),
                "gdi": user32.GetGuiResources(h, 0), "user": user32.GetGuiResources(h, 1)}
    finally:
        k32.CloseHandle(h)


VK_NAMES = {"F2": 0x71, "Up": 0x26, "Down": 0x28, "Return": 0x0D, "Escape": 0x1B}


def press_named_key(hwnd, name):
    """press_key by key name (the names pairing_ui uses)."""
    return press_key(hwnd, VK_NAMES[name])


def press_key(hwnd, vk):
    """Bring a window to the front and press one virtual key (keybd_event). Best effort: a CI desktop may refuse the focus change."""
    if not IS_WINDOWS:
        return False
    import ctypes
    user32 = ctypes.windll.user32
    if user32.GetForegroundWindow() != hwnd:   # a lone ALT tap on a window with a caption opens its system menu and swallows the next key: only when needed
        user32.ShowWindow(hwnd, 5)
        user32.keybd_event(0x12, 0, 0, 0)          # a tap of ALT lets SetForegroundWindow through
        user32.keybd_event(0x12, 0, 2, 0)
        user32.SetForegroundWindow(hwnd)
        time.sleep(0.3)
    user32.keybd_event(vk, 0, 0, 0)
    time.sleep(0.05)
    user32.keybd_event(vk, 0, 2, 0)
    return True


def press_chord(*vks):
    """Press keys together, for whatever window is in front (Windows only): 0x11, 0x10, 0x1B is Ctrl+Shift+Esc."""
    if not IS_WINDOWS:
        return False
    import ctypes
    for vk in vks:
        ctypes.windll.user32.keybd_event(vk, 0, 0, 0)
        time.sleep(0.03)
    for vk in reversed(vks):
        ctypes.windll.user32.keybd_event(vk, 0, 2, 0)
    return True


def _pid_of_window(hwnd):
    import ctypes
    from ctypes import wintypes
    pid = wintypes.DWORD()
    ctypes.windll.user32.GetWindowThreadProcessId(wintypes.HWND(hwnd), ctypes.byref(pid))
    return pid.value


def _pid_and_exe(hwnd):
    import ctypes
    from ctypes import wintypes
    k32 = ctypes.windll.kernel32
    pid = _pid_of_window(hwnd) if hwnd else 0
    k32.OpenProcess.restype = wintypes.HANDLE
    h = k32.OpenProcess(0x1000, False, pid) if pid else None   # PROCESS_QUERY_LIMITED_INFORMATION
    if not h:
        return pid, ""
    try:
        buf, n = ctypes.create_unicode_buffer(1024), wintypes.DWORD(1024)
        ok = k32.QueryFullProcessImageNameW(wintypes.HANDLE(h), 0, buf, ctypes.byref(n))
        return pid, buf.value.rsplit("\\", 1)[-1].lower() if ok else ""
    finally:
        k32.CloseHandle(wintypes.HANDLE(h))


def foreground():
    """(pid, exe file name in lower case) of the window in front; (0, "") when there is none (Windows only)."""
    if not IS_WINDOWS:
        return 0, ""
    import ctypes
    from ctypes import wintypes
    ctypes.windll.user32.GetForegroundWindow.restype = wintypes.HWND
    return _pid_and_exe(ctypes.windll.user32.GetForegroundWindow())


def screen_size():
    """(width, height) of the primary screen (Windows only)."""
    import ctypes
    return ctypes.windll.user32.GetSystemMetrics(0), ctypes.windll.user32.GetSystemMetrics(1)


def shown_at(x, y):
    """(pid, exe file name in lower case) of the window seen at a point of the screen; (0, "") when there is none (Windows only)."""
    if not IS_WINDOWS:
        return 0, ""
    import ctypes
    from ctypes import wintypes
    user32 = ctypes.windll.user32
    user32.WindowFromPoint.restype = wintypes.HWND
    user32.WindowFromPoint.argtypes = [wintypes.POINT]
    return _pid_and_exe(user32.WindowFromPoint(wintypes.POINT(x, y)))


def windows_above(pid):
    """["exe/class [x,y wxh]", ...] of the windows a person sees above the topmost visible window of `pid`, the highest first (Windows only). None when
    `pid` shows no window. Cloaked ones (Windows' own suspended apps) are left out: they are "visible" and not seen."""
    if not IS_WINDOWS:
        return None
    import ctypes
    from ctypes import wintypes
    user32 = ctypes.windll.user32
    for f in (user32.GetTopWindow, user32.GetWindow):
        f.restype = wintypes.HWND
    user32.GetTopWindow.argtypes, user32.GetWindow.argtypes = [wintypes.HWND], [wintypes.HWND, wintypes.UINT]
    out, hwnd = [], user32.GetTopWindow(None)
    while hwnd:
        if user32.IsWindowVisible(wintypes.HWND(hwnd)):
            owner, exe = _pid_and_exe(hwnd)
            if owner == pid:
                return out
            r, cloaked, name = wintypes.RECT(), wintypes.DWORD(), ctypes.create_unicode_buffer(128)
            user32.GetWindowRect(wintypes.HWND(hwnd), ctypes.byref(r))
            try:
                ctypes.windll.dwmapi.DwmGetWindowAttribute(wintypes.HWND(hwnd), 14, ctypes.byref(cloaked), 4)
            except OSError:
                pass
            if not cloaked.value and r.right > r.left and r.bottom > r.top and not user32.IsIconic(wintypes.HWND(hwnd)):
                user32.GetClassNameW(wintypes.HWND(hwnd), name, 128)
                out.append("%s/%s [%d,%d %dx%d]" % (exe or "?", name.value, r.left, r.top, r.right - r.left, r.bottom - r.top))
        hwnd = user32.GetWindow(hwnd, 2)
    return None


def place_window(hwnd, rect, topmost):
    """Put a window of any process at (x, y, w, h), above the other windows; `topmost`: always on top from now on (Windows only)."""
    if not IS_WINDOWS:
        return False
    import ctypes
    from ctypes import wintypes
    move = ctypes.windll.user32.SetWindowPos
    move.argtypes = [wintypes.HWND, wintypes.HWND] + [ctypes.c_int] * 4 + [wintypes.UINT]
    ok = move(hwnd, -1, *rect, 0x0040)   # HWND_TOPMOST, SWP_SHOWWINDOW
    return bool(ok and (topmost or move(hwnd, -2, *rect, 0x0040)))   # HWND_NOTOPMOST: above the ordinary windows, no longer always on top


def is_topmost(hwnd):
    """The window is always on top (WS_EX_TOPMOST; Windows only)."""
    if not IS_WINDOWS:
        return False
    import ctypes
    from ctypes import wintypes
    return bool(ctypes.windll.user32.GetWindowLongW(wintypes.HWND(hwnd), -20) & 0x8)


def made_active(pid):
    """Whether a visible window of the process is the active window of its own thread, which it is once it was shown or lifted the activating way, also when
    Windows refused it the foreground. None: no visible window, or not readable (Windows only)."""
    hwnd = next((hwnd for owner, _, hwnd in visible_windows() if owner == pid), None)
    if not hwnd:
        return None
    import ctypes
    from ctypes import wintypes

    class GuiThreadInfo(ctypes.Structure):
        _fields_ = [("cbSize", wintypes.DWORD), ("flags", wintypes.DWORD)] + \
                   [(name, wintypes.HWND) for name in ("hwndActive", "hwndFocus", "hwndCapture", "hwndMenuOwner", "hwndMoveSize", "hwndCaret")] + [("rcCaret", wintypes.RECT)]
    info = GuiThreadInfo(cbSize=ctypes.sizeof(GuiThreadInfo))
    thread = ctypes.windll.user32.GetWindowThreadProcessId(wintypes.HWND(hwnd), None)
    if not thread or not ctypes.windll.user32.GetGUIThreadInfo(thread, ctypes.byref(info)):
        return None
    return info.hwndActive == hwnd


def end_process(pid, code):
    """End one process at once with this exit code, and wait until it is gone (Windows only). No helper process: one could take the foreground."""
    if not IS_WINDOWS:
        return False
    import ctypes
    from ctypes import wintypes
    k32 = ctypes.windll.kernel32
    k32.OpenProcess.restype = wintypes.HANDLE
    h = wintypes.HANDLE(k32.OpenProcess(0x0001 | 0x00100000, False, pid))   # PROCESS_TERMINATE | SYNCHRONIZE
    if not h:
        return False
    try:
        return bool(k32.TerminateProcess(h, code)) and k32.WaitForSingleObject(h, 10000) == 0
    finally:
        k32.CloseHandle(h)


def foreground_lock(ms=None):
    """How long after a person's input Windows refuses the foreground to a program that is not in front (ForegroundLockTimeout, milliseconds); with `ms`: set
    it first, for this session only. None: not readable (Windows only)."""
    if not IS_WINDOWS:
        return None
    import ctypes
    from ctypes import wintypes
    ask = ctypes.windll.user32.SystemParametersInfoW
    ask.argtypes = [wintypes.UINT, wintypes.UINT, ctypes.c_void_p, wintypes.UINT]
    if ms is not None:
        ask(0x2001, 0, ctypes.c_void_p(ms), 0)   # SPI_SETFOREGROUNDLOCKTIMEOUT: the value itself stands in the pointer
    value = wintypes.DWORD()
    return value.value if ask(0x2000, 0, ctypes.byref(value), 0) else None


def _devmode():
    import ctypes
    from ctypes import wintypes

    class DevMode(ctypes.Structure):   # DEVMODEW, the display's half of its unions
        _fields_ = [("dmDeviceName", wintypes.WCHAR * 32), ("dmSpecVersion", wintypes.WORD), ("dmDriverVersion", wintypes.WORD), ("dmSize", wintypes.WORD),
                    ("dmDriverExtra", wintypes.WORD), ("dmFields", wintypes.DWORD), ("dmPositionX", wintypes.LONG), ("dmPositionY", wintypes.LONG),
                    ("dmDisplayOrientation", wintypes.DWORD), ("dmDisplayFixedOutput", wintypes.DWORD), ("dmColor", ctypes.c_short), ("dmDuplex", ctypes.c_short),
                    ("dmYResolution", ctypes.c_short), ("dmTTOption", ctypes.c_short), ("dmCollate", ctypes.c_short), ("dmFormName", wintypes.WCHAR * 32),
                    ("dmLogPixels", wintypes.WORD), ("dmBitsPerPel", wintypes.DWORD), ("dmPelsWidth", wintypes.DWORD), ("dmPelsHeight", wintypes.DWORD),
                    ("dmDisplayFlags", wintypes.DWORD), ("dmDisplayFrequency", wintypes.DWORD), ("dmRest", wintypes.DWORD * 8)]
    mode = DevMode()
    mode.dmSize = ctypes.sizeof(DevMode)
    return mode


def screen_modes():
    """The (width, height) pairs the display offers, smallest first (Windows only)."""
    if not IS_WINDOWS:
        return []
    import ctypes
    out, n, mode = set(), 0, _devmode()
    while ctypes.windll.user32.EnumDisplaySettingsW(None, n, ctypes.byref(mode)):
        out.add((mode.dmPelsWidth, mode.dmPelsHeight))
        n += 1
    return sorted(out)


def set_screen_mode(size):
    """Change the screen's resolution for this session. True when Windows took it (Windows only)."""
    if not IS_WINDOWS:
        return False
    import ctypes
    mode = _devmode()
    mode.dmPelsWidth, mode.dmPelsHeight = size
    mode.dmFields = 0x80000 | 0x100000   # DM_PELSWIDTH | DM_PELSHEIGHT
    return ctypes.windll.user32.ChangeDisplaySettingsW(ctypes.byref(mode), 0) == 0


def window_rect(pid):
    """(x, y, w, h) of the first visible window of the process, None when it shows none (Windows only)."""
    hwnd = next((hwnd for owner, _, hwnd in visible_windows() if owner == pid), None)
    if not hwnd:
        return None
    import ctypes
    from ctypes import wintypes
    r = wintypes.RECT()
    if not ctypes.windll.user32.GetWindowRect(wintypes.HWND(hwnd), ctypes.byref(r)):
        return None
    return (r.left, r.top, r.right - r.left, r.bottom - r.top)


def pids_of(exe):
    """Process ids of every process of that exe file name (Windows only)."""
    if not IS_WINDOWS:
        return []
    out = run(["tasklist", "/FI", "IMAGENAME eq " + exe, "/FO", "CSV", "/NH"]).stdout
    return [int(cells[1]) for cells in (line.split('","') for line in out.splitlines()) if len(cells) > 1 and cells[1].isdigit()]


def children_of(pid):
    """Process ids whose parent is `pid` (Windows: CIM)."""
    if not IS_WINDOWS:
        return []
    r = powershell("Get-CimInstance Win32_Process -Filter 'ParentProcessId=%d' | ForEach-Object { $_.ProcessId }" % pid)
    return [int(x) for x in r.stdout.split()]


def installed_version(install_dir):
    try:
        with open(os.path.join(install_dir, "app", ".mithnah-tree"), encoding="utf-8") as f:
            return f.read().splitlines()[1].split(" ", 1)[1]
    except (OSError, IndexError):
        return None


def client_rect(hwnd):
    """(x, y, w, h) of a window's client area on the screen (Windows only; None elsewhere)."""
    if not IS_WINDOWS:
        return None
    import ctypes
    from ctypes import wintypes
    user32 = ctypes.windll.user32
    r = wintypes.RECT()
    if not user32.GetClientRect(hwnd, ctypes.byref(r)):
        return None
    p = wintypes.POINT(0, 0)
    user32.ClientToScreen(hwnd, ctypes.byref(p))
    return (p.x, p.y, r.right - r.left, r.bottom - r.top)


def click(x, y):
    """A left click at screen coordinates (Windows only)."""
    if not IS_WINDOWS:
        return False
    import ctypes
    user32 = ctypes.windll.user32
    user32.SetCursorPos(int(x), int(y))
    time.sleep(0.15)
    user32.mouse_event(0x0002, 0, 0, 0, 0)    # left down
    time.sleep(0.05)
    user32.mouse_event(0x0004, 0, 0, 0, 0)    # left up
    return True


def bring_to_front(hwnd):
    if not IS_WINDOWS:
        return False
    import ctypes
    user32 = ctypes.windll.user32
    user32.ShowWindow(hwnd, 5)
    user32.keybd_event(0x12, 0, 0, 0)
    user32.keybd_event(0x12, 0, 2, 0)
    user32.SetForegroundWindow(hwnd)
    time.sleep(0.3)
    return True


def x11_window_rect(pid):
    """(x, y, w, h) of the first visible window of `pid` on the X display (xdotool); None when there is none."""
    r = subprocess.run(["xdotool", "search", "--onlyvisible", "--pid", str(pid)], capture_output=True, text=True)
    ids = r.stdout.split()
    if not ids:
        return None
    g = subprocess.run(["xdotool", "getwindowgeometry", "--shell", ids[-1]], capture_output=True, text=True).stdout
    kv = dict(line.split("=", 1) for line in g.splitlines() if "=" in line)
    return (int(kv["X"]), int(kv["Y"]), int(kv["WIDTH"]), int(kv["HEIGHT"]))


def x11_click(x, y):
    subprocess.run(["xdotool", "mousemove", str(int(x)), str(int(y)), "click", "1"])
    return True


def wait_for_display(timeout=60.0, runner=None):
    """Blocks until the X display in $DISPLAY accepts a connection (xdotool getdisplaygeometry exits 0). xvfb-run only sleeps a fixed 3 s before it
    starts its command; on a busy runner Xvfb is not up by then and the app dies with 'qt.qpa.xcb: could not connect to display' (CI run
    49168510916, ruling 221). Returns True when the display answered, False after `timeout` seconds."""
    run = runner or (lambda: subprocess.run(["xdotool", "getdisplaygeometry"], capture_output=True, text=True).returncode)
    end = time.monotonic() + timeout
    while True:
        try:
            if run() == 0:
                return True
        except OSError:
            pass
        if time.monotonic() >= end:
            return False
        time.sleep(0.5)


def x11_window_ids(pid):
    r = subprocess.run(["xdotool", "search", "--onlyvisible", "--pid", str(pid)], capture_output=True, text=True)
    return r.stdout.split()


def x11_focus(rect, wid=None):
    """No window manager runs under Xvfb: the keyboard goes to the window under the pointer (focus PointerRoot) unless a window is focused by hand.
    So the pointer is put in the middle of the window and the window gets the input focus."""
    x, y, w, h = rect
    subprocess.run(["xdotool", "mousemove", str(int(x + w / 2)), str(int(y + h / 2))])
    if wid:
        subprocess.run(["xdotool", "windowfocus", str(wid)])
    time.sleep(0.3)


def x11_diagnostics(pid):
    """One line of what the X display says, for a failure message."""
    def run(*a):
        r = subprocess.run(["xdotool"] + list(a), capture_output=True, text=True)
        return (r.stdout + r.stderr).strip().replace("\n", " | ")
    return "windows of pid %s: [%s]; focus: %s; pointer: %s" % (pid, run("search", "--pid", str(pid)), run("getwindowfocus"), run("getmouselocation"))


def x11_key(name):
    """One key (xdotool key name: F2, Up, Down, Return, Escape) to the focused window."""
    subprocess.run(["xdotool", "key", name])


def x11_escape():
    subprocess.run(["xdotool", "key", "Escape"])


def png_size(path):
    """(width, height) from a PNG's header, or None."""
    import struct
    try:
        with open(path, "rb") as f:
            head = f.read(24)
        if head[:8] != b"\x89PNG\r\n\x1a\n":
            return None
        return struct.unpack(">II", head[16:24])
    except OSError:
        return None


def window_screenshot(hwnd, path):
    """The whole window as a PNG, taken with PrintWindow(PW_RENDERFULLCONTENT): it is the window's own size even when the desktop is smaller (a runner
    desktop is 1024x768, a 1280x720 wall window is cropped by a desktop capture). Returns True when a file was written."""
    if not IS_WINDOWS:
        return False
    ps = ("Add-Type -AssemblyName System.Drawing; "
          "Add-Type -TypeDefinition 'using System; using System.Runtime.InteropServices; public class PW { "
          "[DllImport(\"user32.dll\")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f); "
          "[DllImport(\"user32.dll\")] public static extern bool GetWindowRect(IntPtr h, out RECT r); "
          "public struct RECT { public int L, T, R, B; } }'; "
          "$h = [IntPtr]%d; $r = New-Object PW+RECT; [void][PW]::GetWindowRect($h, [ref]$r); "
          "$w = $r.R - $r.L; $ht = $r.B - $r.T; $bmp = New-Object System.Drawing.Bitmap $w, $ht; "
          "$g = [System.Drawing.Graphics]::FromImage($bmp); $dc = $g.GetHdc(); [void][PW]::PrintWindow($h, $dc, 2); $g.ReleaseHdc($dc); "
          "$bmp.Save('%s', [System.Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $bmp.Dispose()" % (int(hwnd), path.replace("'", "''")))
    try:
        powershell(ps)
    except Exception:
        return False
    return os.path.exists(path) and os.path.getsize(path) > 2000
