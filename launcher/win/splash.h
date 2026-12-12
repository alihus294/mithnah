// The instant splash: a borderless full-screen window that shows the pre-rendered picture (splash_image.inc) centred on its
// background colour. Painted synchronously on show() before the launcher does anything slow (journal recovery, hashing, app start).
// Not topmost: the app's own full-screen window covers it as soon as it appears.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace mithnah::launcher::win {

class Splash {
public:
    bool create(HINSTANCE instance);
    void show();
    void hide();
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
    void paint(HDC dc);
    void writeTiming() const;

    HWND hwnd_ = nullptr;
    HBRUSH background_ = nullptr;
    std::vector<std::uint32_t> pixels_;  // BGRA, top-down
    std::wstring timingFile_;
    std::int64_t mainEntryMs_ = -1;
    std::int64_t createdMs_ = -1;
    std::int64_t paintedMs_ = -1;
    bool painted_ = false;
    bool visible_ = false;
};

}  // namespace mithnah::launcher::win
