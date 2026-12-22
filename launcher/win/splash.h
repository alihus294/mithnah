// The instant splash: a borderless full-screen window that shows the pre-rendered picture (splash_image.inc) centred on its
// background colour, and below it one of two texts, pictures too (splash_words.inc). Painted synchronously on show() before the launcher does
// anything slow (journal recovery, hashing, app start).
// Not topmost: the app's own full-screen window covers it as soon as it appears.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include "launcher/core/splash_words.h"

namespace mithnah::launcher::win {

class Splash {
public:
    bool create(HINSTANCE instance);
    /// Nothing while it is up. The first time (the start of the launcher) as any window. After hide(), in the waits, it comes above every window that is
    /// not topmost, once, without taking the focus and without staying above: a window opened later comes in front of it (ruling 849).
    /// It covers the screen as it is now, and follows a change of resolution while it is up, where it stands among the windows.
    void show();
    void hide();
    /// The words below the picture. None until the first call: the first paint is the picture alone, as fast as it can be. A text that cannot be read, or no
    /// memory for it, leaves the picture alone. Only repaints: the window does not move or come forward.
    void setText(SplashText text);
    /// Splash timing hook (README section 9): after the first paint, append the phases to this file. `mainEntryMs`: when wWinMain began.
    void setTimingFile(const std::wstring& path, std::int64_t mainEntryMs) {
        timingFile_ = path;
        mainEntryMs_ = mainEntryMs;
    }
    bool painted() const { return painted_; }
    /// Milliseconds from process creation to the end of the first paint, or -1 (not painted, or not measurable).
    std::int64_t paintedMs() const { return paintedMs_; }
    /// Dispatches pending window messages (call while waiting).
    static void pump();

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void fitScreen();
    void paint(HDC dc);
    void paintText(HDC dc, int screenW, int screenH) const;
    void writeTiming() const;

    HWND hwnd_ = nullptr;
    HBRUSH background_ = nullptr;
    std::vector<std::uint32_t> pixels_;  // BGRA, top-down
    const StripData* strip_ = nullptr;   // the text shown, or none yet
    std::vector<std::uint8_t> stripRows_;  // its levels as an 8-bit DIB, top-down, rows padded to 4 bytes; empty: not drawn
    std::wstring timingFile_;
    std::int64_t mainEntryMs_ = -1;
    std::int64_t createdMs_ = -1;
    std::int64_t paintedMs_ = -1;
    bool painted_ = false;
    bool shownBefore_ = false;
    bool visible_ = false;
};

}  // namespace mithnah::launcher::win
