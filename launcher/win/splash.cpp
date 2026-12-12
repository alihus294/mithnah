#include "launcher/win/splash.h"

#include <cstdio>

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
    wc.hCursor = nullptr;        // no mouse pointer over the wall
    if (!RegisterClassW(&wc)) return false;
    const int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"Mithnah", WS_POPUP, 0, 0, w, h, nullptr, nullptr, instance, this);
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
    if (paintedMs_ < 0) {
        GdiFlush();
        paintedMs_ = msSinceProcessStart();
        if (!timingFile_.empty()) {
            HANDLE h = CreateFileW(timingFile_.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                char line[64];
                const int n = std::snprintf(line, sizeof line, "splash_painted_ms=%lld\r\n", static_cast<long long>(paintedMs_));
                DWORD written = 0;
                if (n > 0) WriteFile(h, line, static_cast<DWORD>(n), &written, nullptr);
                CloseHandle(h);
            }
        }
    }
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
    case WM_CLOSE:
        return 0;  // Alt+F4 on the splash does nothing; the launcher decides when to go
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace mithnah::launcher::win
