/* Control program for the cold-splash measurement (PHASE7-RULINGS-1 ruling 3). A MEASURING TOOL: it is built by CI next to the build
 * tree and is NEVER staged, packed into an installer or shipped (tools/ci/coldstart.ps1 refuses a control exe inside the staged tree).
 *
 * What it is: the smallest honest "static Win32 program that shows one window". wWinMain, one full-screen popup window painted with a
 * solid fill, no Qt, no C++ runtime, no DLL beyond what a window needs (kernel32, user32, gdi32). It is built with the same MinGW 8.1,
 * the same static flags and the same Windows 7 floor as launcher.exe (tools/ci/build_control.ps1), so the difference between launcher.exe
 * and this exe, measured in the same purge legs, is what OUR launcher costs beyond "any static exe that opens a window".
 *
 * Timing-file contract (identical to the launcher's; documented at the top of tools/ci/coldstart.ps1): when started with
 *   --launcher-splash-timing=<file>          (or env MITHNAH_SPLASH_TIMING=<file>)
 * it appends one `key=value` per line, every value in whole ms from the creation of THIS process (GetProcessTimes, so loader time counts):
 *   main_entry_ms=       first statement of wWinMain
 *   window_created_ms=   CreateWindowExW returned
 *   splash_painted_ms=   first WM_PAINT finished and GDI flushed
 * It accepts --launcher-splash-only (and every other argument, ignored) and always exits 0 right after the first paint, or 2 when it
 * never painted. Nothing else is written anywhere.
 */
#include <windows.h>
#include <wchar.h>

static LONGLONG ms_since_process_start(void) {
    FILETIME created, exited, kernel, user, now;
    ULARGE_INTEGER a, b;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return -1;
    GetSystemTimeAsFileTime(&now);
    a.LowPart = created.dwLowDateTime;
    a.HighPart = created.dwHighDateTime;
    b.LowPart = now.dwLowDateTime;
    b.HighPart = now.dwHighDateTime;
    return b.QuadPart > a.QuadPart ? (LONGLONG)((b.QuadPart - a.QuadPart) / 10000) : 0;
}

static LONGLONG g_main_entry = -1, g_window_created = -1, g_painted = -1;
static HBRUSH g_brush;
static WCHAR g_timing[MAX_PATH * 2];

/* A phase that did not happen (-1) is not written: a missing line means "not reached", never "0 ms". */
static int put_line(char* at, const char* key, LONGLONG v) {
    return v < 0 ? 0 : wsprintfA(at, "%s=%ld\r\n", key, (long)v);
}

static void write_timing(void) {
    HANDLE h;
    char text[160];
    DWORD written = 0;
    int n = 0;
    if (!g_timing[0]) return;
    h = CreateFileW(g_timing, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    n += put_line(text + n, "main_entry_ms", g_main_entry);
    n += put_line(text + n, "window_created_ms", g_window_created);
    n += put_line(text + n, "splash_painted_ms", g_painted);
    if (n > 0) WriteFile(h, text, (DWORD)n, &written, NULL);
    CloseHandle(h);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    (void)wp;
    (void)lp;
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        RECT rc;
        HDC dc = BeginPaint(hwnd, &ps);
        GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, g_brush);
        if (g_painted < 0) {
            GdiFlush();
            g_painted = ms_since_process_start();
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CLOSE:
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* Value of "--launcher-splash-timing=<file>" in the command line, copied to out; false when absent. The measurement passes the whole argument quoted,
 * "--launcher-splash-timing=C:\path with space\f.txt" (quote BEFORE the flag), and a hand-typed call may quote only the value (--x="C:\a b\f"):
 * a value that sits in quotes runs to the closing quote, an unquoted one to the next space. */
static BOOL timing_arg(const WCHAR* cmd, WCHAR* out, size_t cap) {
    static const WCHAR key[] = L"--launcher-splash-timing=";
    const WCHAR* p = wcsstr(cmd, key);
    size_t n = 0;
    BOOL quoted;
    if (!p) return FALSE;
    quoted = (p > cmd && p[-1] == L'"'); /* the quote in front of the flag: the whole argument is quoted */
    p += wcslen(key);
    if (*p == L'"') { /* --flag="value" */
        quoted = TRUE;
        ++p;
    }
    while (*p && n + 1 < cap && (quoted ? *p != L'"' : *p != L' ')) out[n++] = *p++;
    out[n] = 0;
    return n > 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE prev, PWSTR args, int show) {
    WNDCLASSW wc;
    HWND hwnd;
    MSG msg;
    (void)prev;
    (void)args;
    (void)show;
    g_main_entry = ms_since_process_start();
    if (!timing_arg(GetCommandLineW(), g_timing, sizeof g_timing / sizeof g_timing[0]))
        if (!GetEnvironmentVariableW(L"MITHNAH_SPLASH_TIMING", g_timing, sizeof g_timing / sizeof g_timing[0])) g_timing[0] = 0;

    g_brush = CreateSolidBrush(RGB(0x0b, 0x1f, 0x2a));
    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = instance;
    wc.lpszClassName = L"MithnahSplashControl";
    wc.hbrBackground = NULL;
    if (!RegisterClassW(&wc)) return 2;
    hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"splash control", WS_POPUP, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                           GetSystemMetrics(SM_CYSCREEN), NULL, NULL, instance, NULL);
    if (!hwnd) return 2;
    g_window_created = ms_since_process_start();
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd); /* synchronous WM_PAINT, like the launcher's splash */
    while (g_painted < 0 && PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    write_timing();
    return g_painted >= 0 ? 0 : 2;
}
