#include "launcher/win/splash.h"

#include "launcher/win/util.h"

namespace mithnah::launcher::win {

namespace {
#include "launcher/win/splash_image.inc"
}  // namespace

bool Splash::create(HINSTANCE instance) {
    pixels_.assign(static_cast<std::size_t>(kSplashWidth) * kSplashHeight, 0);
    std::size_t at = 0;
    for (std::size_t i = 0; i + 1 < sizeof kSplashRle; i += 2) {
        const unsigned idx = kSplashRle[i + 1] % (sizeof kSplashPalette / 3);
        const std::uint32_t bgra = (std::uint32_t(kSplashPalette[idx * 3]) << 16) | (std::uint32_t(kSplashPalette[idx * 3 + 1]) << 8) |
                                   std::uint32_t(kSplashPalette[idx * 3 + 2]);
        for (unsigned n = 0; n < kSplashRle[i] && at < pixels_.size(); ++n) pixels_[at++] = bgra;
    }
    background_ = CreateSolidBrush(RGB(kSplashBackground[0], kSplashBackground[1], kSplashBackground[2]));

    WNDCLASSW wc = {};
    wc.lpfnWndProc = &Splash::wndProc;
    wc.hInstance = instance;
    wc.lpszClassName = L"MithnahLauncherSplash";
    wc.hbrBackground = nullptr;  // painted in WM_PAINT, no flash of another colour
    wc.hCursor = nullptr;        // the splash sets no mouse pointer of its own
    if (!RegisterClassW(&wc)) return false;
    const int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"Mithnah", WS_POPUP, 0, 0, w, h, nullptr, nullptr, instance, this);
    if (hwnd_) createdMs_ = msSinceProcessStart();
    if (hwnd_) SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    return hwnd_ != nullptr;
}

void Splash::show() {
    if (!hwnd_ || visible_) return;
    visible_ = true;
    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);  // synchronous WM_PAINT
}

void Splash::hide() {
    if (!hwnd_ || !visible_) return;
    visible_ = false;
    ShowWindow(hwnd_, SW_HIDE);
}

void Splash::pump() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

void Splash::paint(HDC dc) {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    FillRect(dc, &rc, background_);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = kSplashWidth;
    bi.bmiHeader.biHeight = -kSplashHeight;  // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    const int x = (rc.right - kSplashWidth) / 2, y = (rc.bottom - kSplashHeight) / 2;
    SetDIBitsToDevice(dc, x, y, kSplashWidth, kSplashHeight, 0, 0, 0, kSplashHeight, pixels_.data(), &bi, DIB_RGB_COLORS);
    if (!painted_) {
        GdiFlush();
        paintedMs_ = msSinceProcessStart();
        painted_ = true;
        writeTiming();
    }
}

// The contract at the top of tools/ci/coldstart.ps1. Written only now, so that no file is opened before the splash is on the wall. A phase
// without a measurement has no line: never a placeholder.
void Splash::writeTiming() const {
    if (timingFile_.empty()) return;
    const struct {
        const char* key;
        std::int64_t ms;
    } phases[] = {{"main_entry_ms", mainEntryMs_}, {"window_created_ms", createdMs_}, {"splash_painted_ms", paintedMs_}};
    std::string text;
    for (const auto& p : phases)
        if (p.ms >= 0) text += std::string(p.key) + "=" + std::to_string(p.ms) + "\r\n";
    HANDLE h = CreateFileW(timingFile_.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(h);
}

LRESULT CALLBACK Splash::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Splash* self = reinterpret_cast<Splash*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_NCCREATE: {
        const CREATESTRUCTW* cs = reinterpret_cast<const CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        break;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        if (self) {
            self->hwnd_ = hwnd;
            self->paint(dc);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATEANDEAT;  // a click must not lift the splash over a technician's window
    case WM_CLOSE:
        return 0;  // Alt+F4 on the splash does nothing; the launcher decides when to go
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace mithnah::launcher::win
