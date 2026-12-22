#include "launcher/win/splash.h"

#include <new>

#include "launcher/win/util.h"

namespace mithnah::launcher::win {

namespace {
#include "launcher/win/splash_image.inc"
#include "launcher/win/splash_words.inc"

constexpr int kLevels = static_cast<int>(sizeof kSplashPalette / 3);

// Pixels one to one as ever; on a large screen every pixel becomes scale x scale.
void blit(HDC dc, int x, int y, int scale, int w, int h, const void* bits, const BITMAPINFO* info) {
    if (scale == 1) {
        SetDIBitsToDevice(dc, x, y, static_cast<DWORD>(w), static_cast<DWORD>(h), 0, 0, 0, static_cast<UINT>(h), bits, info, DIB_RGB_COLORS);
        return;
    }
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchDIBits(dc, x, y, w * scale, h * scale, 0, 0, w, h, bits, info, DIB_RGB_COLORS, SRCCOPY);
}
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

void Splash::fitScreen() {
    const int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    RECT rc;
    if (GetWindowRect(hwnd_, &rc) && rc.left == 0 && rc.top == 0 && rc.right == w && rc.bottom == h) return;
    SetWindowPos(hwnd_, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
}

void Splash::show() {
    if (!hwnd_ || visible_) return;
    visible_ = true;
    fitScreen();
    if (shownBefore_) {
        // Not SW_SHOW: Windows refuses the front to a process that is not in front, puts the splash below the window that is, and still makes it the active
        // window of this thread; a click on an active window brings it forward without asking (no WM_MOUSEACTIVATE).
        const UINT keep = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
        if (!SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, keep | SWP_SHOWWINDOW)) ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        // Once more if it fails: a splash that stayed topmost would cover the Task Manager.
        if (!SetWindowPos(hwnd_, HWND_NOTOPMOST, 0, 0, 0, 0, keep)) SetWindowPos(hwnd_, HWND_NOTOPMOST, 0, 0, 0, 0, keep);
    } else {
        ShowWindow(hwnd_, SW_SHOW);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateWindow(hwnd_);  // synchronous WM_PAINT
    // From now on a click leaves the front to the window that has it. WM_MOUSEACTIVATE alone does not: it keeps the splash down, but the technician's
    // window loses the keyboard.
    if (!shownBefore_) SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
    shownBefore_ = true;
}

void Splash::hide() {
    if (!hwnd_ || !visible_) return;
    visible_ = false;
    ShowWindow(hwnd_, SW_HIDE);
}

void Splash::setText(SplashText text) {
    const StripData* strip = text == SplashText::Retry ? &kSplashRetry : &kSplashWait;
    if (strip == strip_) return;
    strip_ = strip;
    stripRows_.clear();
    try {
        std::vector<std::uint8_t> levels;
        if (decodeStrip(*strip, &levels)) {
            const std::size_t w = static_cast<std::size_t>(strip->width), row = (w + 3) / 4 * 4;
            stripRows_.assign(row * static_cast<std::size_t>(strip->height), 0);
            for (std::size_t y = 0; y < static_cast<std::size_t>(strip->height); ++y)
                for (std::size_t x = 0; x < w; ++x) stripRows_[y * row + x] = levels[y * w + x];
        }
    } catch (const std::bad_alloc&) {
        stripRows_.clear();  // no words: never a reason for the launcher to end
    }
    if (!hwnd_) return;
    // Everything below the picture: the old text may be the larger one.
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const SplashLayout at = layoutSplash(rc.right, rc.bottom, kSplashWidth, kSplashHeight, 0, 0);
    rc.top = at.pictureY + kSplashHeight * at.scale;
    InvalidateRect(hwnd_, &rc, FALSE);
    UpdateWindow(hwnd_);  // synchronous; nothing while the window is hidden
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
    const SplashLayout at = layoutSplash(rc.right, rc.bottom, kSplashWidth, kSplashHeight, 0, 0);
    blit(dc, at.pictureX, at.pictureY, at.scale, kSplashWidth, kSplashHeight, pixels_.data(), &bi);
    paintText(dc, rc.right, rc.bottom);
    if (!painted_) {
        GdiFlush();
        paintedMs_ = msSinceProcessStart();
        painted_ = true;
        writeTiming();
    }
}

void Splash::paintText(HDC dc, int screenW, int screenH) const {
    if (!strip_ || stripRows_.empty()) return;
    const SplashLayout at = layoutSplash(screenW, screenH, kSplashWidth, kSplashHeight, strip_->width, strip_->height);
    if (!at.stripFits) return;
    struct {
        BITMAPINFOHEADER header;
        RGBQUAD colours[kLevels];
    } bi = {};
    bi.header.biSize = sizeof(BITMAPINFOHEADER);
    bi.header.biWidth = strip_->width;
    bi.header.biHeight = -strip_->height;  // top-down
    bi.header.biPlanes = 1;
    bi.header.biBitCount = 8;
    bi.header.biCompression = BI_RGB;
    bi.header.biClrUsed = kLevels;
    for (int i = 0; i < kLevels; ++i) {
        bi.colours[i].rgbRed = kSplashPalette[i * 3];
        bi.colours[i].rgbGreen = kSplashPalette[i * 3 + 1];
        bi.colours[i].rgbBlue = kSplashPalette[i * 3 + 2];
    }
    blit(dc, at.stripX, at.stripY, at.scale, strip_->width, strip_->height, stripRows_.data(), reinterpret_cast<const BITMAPINFO*>(&bi));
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
    case WM_DISPLAYCHANGE:
        if (self && self->visible_) {   // hidden: show() reads the size
            self->fitScreen();
            InvalidateRect(hwnd, nullptr, FALSE);
            UpdateWindow(hwnd);
        }
        break;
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
