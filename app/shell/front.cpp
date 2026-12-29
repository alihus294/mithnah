#include "shell/front.h"

#ifdef _WIN32
#include <windows.h>

#include <initializer_list>
#endif

namespace mithnah::shell::front {

namespace {

class Attached {
public:
    explicit Attached(Calls& calls) : calls_(calls), on_(calls.attach()) {}
    ~Attached() {
        if (on_) calls_.detach();
    }
    Attached(const Attached&) = delete;
    Attached& operator=(const Attached&) = delete;
    explicit operator bool() const { return on_; }

private:
    Calls& calls_;
    const bool on_;
};

Obstacle askAttached(Calls& calls) {
    if (!calls.holderAnswers()) return Obstacle::NoAnswer;
    const Attached attached(calls);
    if (!attached) return Obstacle::AttachRefused;   // a program with higher rights, for instance
    calls.ask();
    return Obstacle::None;
}

Order raise(Calls& calls) {
    // Raised first, whatever comes after: the front does not bring the order with it. Attached to the other thread, the wall is the active window of the
    // shared queue already, so Windows hands it the keyboard and leaves it under the window that was open (Windows 10, Notepad).
    const bool raised = calls.setTopmost(true);
    // Once more if it fails: a wall that stayed topmost would cover the Task Manager.
    const bool lowered = calls.setTopmost(false) || calls.setTopmost(false);
    return !raised ? Order::NotRaised : lowered ? Order::Raised : Order::StillTopmost;
}

/// From a window that has just answered.
Report raiseAndAsk(Calls& calls) {
    const Order order = raise(calls);
    const Way refused = order != Order::NotRaised ? Way::Raised : Way::Failed;
    {
        const Attached attached(calls);
        if (!attached) return {refused, Obstacle::AttachRefused, order};
        calls.ask();
    }
    if (calls.holder() == Holder::Wall) return {Way::Attached, Obstacle::None, order};
    return {refused, Obstacle::NotGiven, order};
}

}  // namespace

Report takeFrontOnce(Calls& calls) {
    const Order order = raise(calls);

    Obstacle obstacle = Obstacle::None;
    // Twice at most, at once: the front may have gone to another window between the look and the request, which was then made beside the wrong thread.
    for (int tries = 0; tries < 2; ++tries) {
        const Holder before = calls.holder();
        if (before == Holder::Wall) return {Way::Already, obstacle, order};
        obstacle = Obstacle::None;
        if (before == Holder::Nobody) calls.ask();
        else obstacle = askAttached(calls);
        const bool replaced = obstacle == Obstacle::NoAnswer && !calls.sameHolder();   // asked before holder(), which looks anew
        // Read after the detach: what counts is what stays.
        if (calls.holder() == Holder::Wall) {
            if (obstacle != Obstacle::None) return {Way::Already, obstacle, order};   // never asked: Windows gave it by itself meanwhile
            return {before == Holder::Nobody ? Way::Direct : Way::Attached, Obstacle::None, order};
        }
        // It hangs or has higher rights: asking the same window again changes nothing. Another window may have taken its place while it did not answer.
        if (replaced) continue;
        if (obstacle != Obstacle::None) break;
        obstacle = Obstacle::NotGiven;
    }
    return {order != Order::NotRaised ? Way::Raised : Way::Failed, obstacle, order};
}

void SlowStart::begin(const Report& first, std::int64_t nowMs) {
    waiting_ = first.obstacle == Obstacle::NoAnswer && first.way != Way::Already;
    sinceMs_ = nowMs;
}

std::optional<Report> SlowStart::tryAgain(Calls& calls, std::int64_t nowMs) {
    if (!waiting_) return std::nullopt;
    const auto end = [this](Way way, Obstacle obstacle, Order order) {
        waiting_ = false;
        return Report{way, obstacle, order};
    };
    const Again front = calls.again();
    if (front == Again::Wall) return end(Way::Already, Obstacle::NoAnswer, Order::Raised);
    if (front == Again::Other) return end(Way::Raised, Obstacle::OtherWindow, Order::Raised);
    // Looked at once more after the answer: a window that a person opened while it was waited for keeps the front.
    if (front == Again::Same && calls.holderAnswers() && calls.sameHolder()) {
        waiting_ = false;
        return raiseAndAsk(calls);
    }
    if (nowMs - sinceMs_ >= kForMs) return end(Way::Raised, Obstacle::NoAnswer, Order::Raised);
    return std::nullopt;
}

std::optional<Report> AfterScreens::look(Calls& calls, std::int64_t nowMs) {
    if (!sinceMs_) return std::nullopt;
    if (nowMs - *sinceMs_ >= kForMs || times_ >= kTimes) {
        sinceMs_.reset();
        return lowered_ ? Report{Way::Raised, Obstacle::NotGiven, Order::Raised} : refused_;
    }
    const Bar bar = calls.bar();
    if (bar == Bar::Away) {
        const bool tell = lowered_ && !toldGone_;
        lowered_ = false;
        if (!tell) return std::nullopt;
        toldGone_ = true;
        return Report{Way::Already, Obstacle::None, Order::Raised};
    }
    calls.lowerBar();
    lowered_ = true;
    if (bar == Bar::Over || !calls.holderAnswers() || !calls.sameHolder()) return std::nullopt;
    const Report report = raiseAndAsk(calls);
    refused_ = report.way == Way::Attached ? std::nullopt : std::optional<Report>(report);
    if (refused_) return std::nullopt;
    lowered_ = false;
    ++times_;
    return report;
}

Watch::Do Watch::look(Sight sight, std::int64_t nowMs) {
    if (sight != Sight::Hidden) hidden_ = 0;
    if (sight == Sight::Wall) {
        shown_ = 0;
        if (!wallSinceMs_) wallSinceMs_ = nowMs;
        return Do::Nothing;
    }
    if (wallSinceMs_ && nowMs - *wallSinceMs_ >= kSettledMs) tries_ = 0;
    wallSinceMs_.reset();
    if (sight == Sight::None) return Do::Nothing;
    if (sight == Sight::Shown) return ++shown_ == kShownLooks ? Do::Tell : Do::Nothing;
    if (++hidden_ < kHiddenLooks || tries_ >= kTries) return Do::Nothing;
    hidden_ = 0;
    ++tries_;
    return Do::Take;
}

std::string logLine(const Report& report) {
    std::string line = "event=wall.front way=";
    switch (report.way) {
    case Way::Already: line += "already"; break;
    case Way::Direct: line += "direct"; break;
    case Way::Attached: line += "attached"; break;
    case Way::Raised: line += "raised"; break;
    case Way::Failed: line += "failed"; break;
    }
    switch (report.obstacle) {
    case Obstacle::None: break;
    case Obstacle::NoAnswer: line += " obstacle=no_answer"; break;
    case Obstacle::AttachRefused: line += " obstacle=attach_refused"; break;
    case Obstacle::NotGiven: line += " obstacle=not_given"; break;
    case Obstacle::OtherWindow: line += " obstacle=other_window"; break;
    }
    switch (report.order) {
    case Order::Raised: break;
    case Order::NotRaised: line += " order=not_raised"; break;
    case Order::StillTopmost: line += " order=still_topmost"; break;
    }
    return line;
}

#ifdef _WIN32

namespace {

/// Windows 8 and later keep windows that count as visible and are not drawn (the closed Start menu). Qt has loaded dwmapi.dll; Windows 7 knows no such state.
bool cloaked(HWND window) {
    using Get = HRESULT(WINAPI*)(HWND, DWORD, PVOID, DWORD);
    static const Get get = [] {
        const HMODULE dwm = GetModuleHandleW(L"dwmapi.dll");
        return dwm ? reinterpret_cast<Get>(reinterpret_cast<void*>(GetProcAddress(dwm, "DwmGetWindowAttribute"))) : nullptr;
    }();
    constexpr DWORD kCloaked = 14;   // DWMWA_CLOAKED, not in the headers of Windows 7
    DWORD value = 0;
    return get && SUCCEEDED(get(window, kCloaked, &value, sizeof value)) && value != 0;
}

bool hasClass(HWND window, std::initializer_list<const wchar_t*> names) {
    wchar_t name[32] = L"";
    GetClassNameW(window, name, 32);
    for (const wchar_t* other : names)
        if (lstrcmpW(name, other) == 0) return true;
    return false;
}

/// Parts of Windows itself in which nobody works: the taskbar, its Start button (a window of its own on Windows 7) and the floating language bar.
bool partOfTaskbar(HWND window) {
    if (hasClass(window, {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"CiceroUIWndFrame"})) return true;
    const HWND bar = hasClass(window, {L"Button"}) ? FindWindowW(L"Shell_TrayWnd", nullptr) : nullptr;
    return bar && GetWindowThreadProcessId(window, nullptr) == GetWindowThreadProcessId(bar, nullptr);
}

/// A window that can be seen stands over the wall. The menu of an icon beside the clock is often one, while the program's hidden window has the front.
/// `raising`: only what raising `wall` would hide, windows of other threads that are not topmost themselves.
bool covered(HWND wall, HWND other, bool raising = false) {
    RECT mine{};
    GetWindowRect(wall, &mine);
    HWND above = wall;
    for (int n = 0; n < 1000 && (above = GetWindow(above, GW_HWNDPREV)) != nullptr; ++n) {   // bounded: the order can change under the walk
        RECT rect{}, common{};
        if (above == other) continue;
        if (!IsWindowVisible(above) || IsIconic(above) || (GetWindowLongW(above, GWL_EXSTYLE) & WS_EX_TRANSPARENT)) continue;
        if (!GetWindowRect(above, &rect) || !IntersectRect(&common, &mine, &rect) || cloaked(above) || partOfTaskbar(above)) continue;
        if (raising && ((GetWindowLongW(above, GWL_EXSTYLE) & WS_EX_TOPMOST) || GetWindowThreadProcessId(above, nullptr) == GetCurrentThreadId())) continue;
        return true;
    }
    return false;
}

/// `front` is the desktop, wholly behind the wall: it gets the front after the last window over the wall was closed (Windows 10). Only the desktop: the open
/// Start menu can be seen and stands lower than the wall in this order (Windows 10).
bool desktopBehind(HWND wall, HWND desk, HWND front) {
    if (!hasClass(front, {L"Progman", L"WorkerW"})) return false;
    RECT mine{}, rect{}, common{};
    if (!GetWindowRect(wall, &mine) || !GetWindowRect(front, &rect)) return false;
    RECT second{}, both{};
    if (desk && GetWindowRect(desk, &second) && UnionRect(&both, &mine, &second)) mine = both;   // the desktop is one window over all the screens
    if (!IntersectRect(&common, &mine, &rect) || !EqualRect(&common, &rect)) return false;
    HWND below = wall;
    for (int n = 0; n < 1000 && (below = GetWindow(below, GW_HWNDNEXT)) != nullptr; ++n)
        if (below == front) return true;
    return false;
}

bool showsMenu(DWORD thread) {
    GUITHREADINFO info{};
    info.cbSize = sizeof info;
    return !GetGUIThreadInfo(thread, &info) || (info.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE)) || info.hwndCapture;
}

constexpr UINT kAnswerMs = 250;

class WindowsCalls : public Calls {
public:
    explicit WindowsCalls(HWND wall, HWND desk = nullptr, HWND silent = nullptr) : wall_(wall), desk_(desk), silent_(silent) {}

    Holder holder() override {
        front_ = GetForegroundWindow();
        if (front_ == wall_) return Holder::Wall;
        thread_ = front_ ? GetWindowThreadProcessId(front_, nullptr) : 0;
        return thread_ == 0 || thread_ == GetCurrentThreadId() ? Holder::Nobody : Holder::OtherThread;
    }

    bool holderAnswers() override {
        DWORD_PTR ignored = 0;
        const bool answers = SendMessageTimeoutW(front_ ? front_ : bar_, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, kAnswerMs, &ignored) != 0;
        if (!answers) silent_ = front_;
        return answers;
    }
    HWND silent() const { return silent_; }

    Again again() override {
        const Holder now = holder();
        if (now == Holder::Wall) return Again::Wall;
        if (now == Holder::Nobody) return thread_ == 0 ? Again::Nobody : Again::Wall;
        if (IsIconic(wall_) || !IsWindowEnabled(wall_) || cloaked(wall_)) return Again::Other;   // a person put it away
        if (front_ == silent_) return Again::Same;
        const bool windowsOwn = partOfTaskbar(front_) || hasClass(front_, {L"Progman", L"WorkerW"});
        return windowsOwn && !showsMenu(thread_) && !covered(wall_, desk_) && !(desk_ && covered(desk_, wall_)) ? Again::Same : Again::Other;
    }

    Bar bar() override {
        const Holder now = holder();
        if (IsIconic(wall_) || !IsWindowEnabled(wall_) || cloaked(wall_)) return Bar::Away;
        const bool used = covered(wall_, desk_, true) || (desk_ && covered(desk_, wall_, true));   // the display settings, for instance, with their question
        if (!used && now == Holder::OtherThread && ofNewScreen(front_)) {
            bar_ = front_;
            return !showsMenu(thread_) ? Bar::HasFront : Bar::Away;
        }
        if (used || now == Holder::OtherThread) {
            bar_ = barOver(wall_);
            return bar_ && !showsMenu(GetWindowThreadProcessId(bar_, nullptr)) ? Bar::Over : Bar::Away;
        }
        bar_ = barOver(wall_);
        if (!bar_ && desk_) bar_ = barOver(desk_);
        if (!bar_) return Bar::Away;
        if (front_) return Bar::Over;
        thread_ = GetWindowThreadProcessId(bar_, nullptr);
        return showsMenu(thread_) ? Bar::Away : Bar::HasFront;
    }

    void lowerBar() override {   // not waited for: it is another program's window, and that program may hang
        SetWindowPos(bar_, wall_, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS);
    }

    bool sameHolder() override { return GetForegroundWindow() == front_; }

    bool attach() override {
        attachedTo_ = thread_;
        return AttachThreadInput(GetCurrentThreadId(), attachedTo_, TRUE) != 0;
    }
    void detach() override { AttachThreadInput(GetCurrentThreadId(), attachedTo_, FALSE); }

    void ask() override {
        SetForegroundWindow(wall_);
        SetFocus(wall_);
    }

    bool setTopmost(bool on) override {
        return SetWindowPos(wall_, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE) != 0;
    }

private:
    /// The taskbar of a second screen, or the one of the worshippers' screen.
    bool ofNewScreen(HWND window) const {
        if (!partOfTaskbar(window)) return false;
        return hasClass(window, {L"Shell_SecondaryTrayWnd"}) || MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) == MonitorFromWindow(wall_, MONITOR_DEFAULTTONEAREST);
    }

    /// Such a taskbar that can be seen over `mine`.
    HWND barOver(HWND mine) const {
        RECT own{};
        if (!GetWindowRect(mine, &own)) return nullptr;
        HWND above = mine;
        for (int n = 0; n < 1000 && (above = GetWindow(above, GW_HWNDPREV)) != nullptr; ++n) {   // bounded: the order can change under the walk
            RECT rect{}, common{};
            if (IsWindowVisible(above) && GetWindowRect(above, &rect) && IntersectRect(&common, &own, &rect) && !cloaked(above) && ofNewScreen(above)) return above;
        }
        return nullptr;
    }

    const HWND wall_;
    const HWND desk_;
    HWND bar_ = nullptr;
    HWND silent_;
    HWND front_ = nullptr;
    DWORD thread_ = 0;
    DWORD attachedTo_ = 0;
};

}  // namespace

Sight sight(std::uintptr_t window, std::uintptr_t second) {
    const HWND wall = reinterpret_cast<HWND>(window);
    const HWND desk = reinterpret_cast<HWND>(second);
    const HWND front = GetForegroundWindow();
    if (front == wall) return Sight::Wall;
    if (!front || IsIconic(wall) || !IsWindowEnabled(wall) || cloaked(wall)) return Sight::None;
    const DWORD thread = GetWindowThreadProcessId(front, nullptr);
    if (thread == GetCurrentThreadId()) return Sight::Wall;
    if (IsWindowVisible(front) && !IsIconic(front) && !desktopBehind(wall, desk, front)) return Sight::Shown;
    return showsMenu(thread) || covered(wall, desk) || (desk && covered(desk, wall)) ? Sight::Shown : Sight::Hidden;
}

std::optional<Report> takeFront(std::uintptr_t window, std::uintptr_t* silent) {
    WindowsCalls calls(reinterpret_cast<HWND>(window));
    const Report report = takeFrontOnce(calls);
    if (silent) *silent = reinterpret_cast<std::uintptr_t>(calls.silent());
    return report;
}

std::optional<Report> takeFrontAgain(SlowStart& slow, std::uintptr_t window, std::uintptr_t desk, std::uintptr_t silent, std::int64_t nowMs) {
    WindowsCalls calls(reinterpret_cast<HWND>(window), reinterpret_cast<HWND>(desk), reinterpret_cast<HWND>(silent));
    return slow.tryAgain(calls, nowMs);
}

std::optional<Report> takeFrontAfterScreens(AfterScreens& after, std::uintptr_t window, std::uintptr_t desk, std::int64_t nowMs) {
    WindowsCalls calls(reinterpret_cast<HWND>(window), reinterpret_cast<HWND>(desk));
    return after.look(calls, nowMs);
}

#else

Sight sight(std::uintptr_t, std::uintptr_t) { return Sight::Wall; }

std::optional<Report> takeFront(std::uintptr_t, std::uintptr_t*) { return std::nullopt; }

std::optional<Report> takeFrontAgain(SlowStart&, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::int64_t) { return std::nullopt; }

std::optional<Report> takeFrontAfterScreens(AfterScreens&, std::uintptr_t, std::uintptr_t, std::int64_t) { return std::nullopt; }

#endif

}  // namespace mithnah::shell::front
