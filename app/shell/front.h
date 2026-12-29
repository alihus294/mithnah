// The wall takes the front when it starts full screen, and while it runs only from a window nobody can see, or for a while from the taskbar of a screen that has
// just come (AfterScreens). Qt-free; does nothing on other platforms. After the app ended, Windows refuses the front to
// the app the launcher starts again: neither of the two is in front, so the taskbar or an open window stays over the wall and the keyboard goes there.
// Any other window a person can see over the running wall keeps the front. A hidden one does not (Watch): Windows gives the front to windows that are not shown too
// (Copilot, started at logon), and the wall then looks right while no key reaches it. No key is ever sent, and the wall never stays topmost.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace mithnah::shell::front {

enum class Holder {
    Wall,        ///< the wall has the front already
    Nobody,      ///< no window has it, or one of the wall's own thread: there is no thread to attach to
    OtherThread  ///< another program's window, the taskbar or the desktop
};

/// Who has the front while the wall asks again after a slow start (SlowStart).
enum class Again {
    Wall,     ///< the wall, or another window of its own thread
    Nobody,   ///< no window has it for the moment
    Same,     ///< the window that did not answer at the start; or the taskbar or the desktop, with no menu open and no window over the wall
    Other     ///< any other window: a person opened it
};

/// What the taskbar of a screen that has just come does (AfterScreens). All of it was seen on Windows 10.
enum class Bar {
    Away,     ///< it is behind the program's windows, or its menu is open: nothing is touched then
    Beside,   ///< it stands over the worshippers' screen while a person uses a window of another program: the bar is put behind the wall, and nothing else is touched
    Over,     ///< it stands over them, and the front is the program's own
    HasFront  ///< it has the front; or no window has it and the bar stands over them: no key reaches the program
};

/// The Windows calls takeFrontOnce(), SlowStart and AfterScreens order. Unit tests replace them.
class Calls {
public:
    virtual ~Calls() = default;
    virtual Holder holder() = 0;
    /// The thread of the window that has the front answers a message: attached to one that hangs, the wall would hang with it.
    virtual bool holderAnswers() = 0;
    /// The window holder() saw last still has the front.
    virtual bool sameHolder() = 0;
    virtual bool attach() = 0;
    virtual void detach() = 0;
    /// Asks for the front and the keyboard. Whether Windows gave them, holder() says.
    virtual void ask() = 0;
    virtual bool setTopmost(bool on) = 0;
    /// As holder(), for SlowStart: remembers the window it saw too.
    virtual Again again() = 0;
    /// For AfterScreens, of the taskbar of a second screen or the one before the worshippers. holderAnswers(), sameHolder() and attach() then speak of what it saw.
    virtual Bar bar() = 0;
    /// Puts the taskbar bar() saw behind the wall; no other window moves and the front stays where it is.
    virtual void lowerBar() = 0;
};

enum class Way {
    Already,   ///< the wall had the front, or got it from Windows without being given it by a request of ours
    Direct,
    Attached,
    Raised,
    Failed
};
enum class Obstacle { None, NoAnswer, AttachRefused, NotGiven, OtherWindow };   ///< OtherWindow: only from SlowStart
enum class Order { Raised, NotRaised, StillTopmost };

struct Report {
    Way way = Way::Failed;
    Obstacle obstacle = Obstacle::None;   ///< why the front was not taken (Raised, Failed), or what stood in the way before it came by itself (Already)
    Order order = Order::Raised;          ///< said in the log on every path when it is not the plain one: a wall in front can still lie under a window
};

/// The order of decisions. The wall is first raised above every window that is not itself topmost, once and on every path; then it
/// asks for the front. Whoever attached is detached again.
Report takeFrontOnce(Calls& calls);

/// On an overloaded machine the window in front does not answer in time at the start (Obstacle::NoAnswer): asked once only, the taskbar stayed over the wall
/// and no key ever reached it, for Watch leaves a window that is shown alone. So the start's request, and no other, is made again once a second for a while,
/// as long as nobody opened another window.
class SlowStart {
public:
    static constexpr std::int64_t kEveryMs = 1000;
    static constexpr std::int64_t kForMs = 20 * 1000;

    /// The result of the start's request.
    void begin(const Report& first, std::int64_t nowMs);
    bool waiting() const { return waiting_; }
    /// One more try, one wait for an answer at most. The end result, once; none: it is asked again. The wall is raised only when the other one has answered.
    std::optional<Report> tryAgain(Calls& calls, std::int64_t nowMs);

private:
    bool waiting_ = false;
    std::int64_t sinceMs_ = 0;
};

/// When a screen comes, Windows makes a taskbar for it and can give the front to that taskbar itself; the program's own request is then refused, the bar stays over the
/// worshippers' screen, and Watch leaves it as a window that is shown (Windows 10). So for a while after a second screen came the windows are raised over that taskbar and
/// the front is taken from it, and from nothing else: the Start menu and any window a person opened keep it, and Windows' first taskbar on the operator's screen. When the operator's screen has the second one
/// (the screens turned round, or the projector is Windows' first), that one is not left alone: there too it stayed over the program (Windows 10).
class AfterScreens {
public:
    static constexpr std::int64_t kForMs = 20 * 1000;
    static constexpr int kTimes = 3;   ///< taken this often and it has it again: a person clicks it, and is left to it

    void begin(std::int64_t nowMs) {
        sinceMs_ = nowMs;
        times_ = 0;
        refused_.reset();
        toldOver_ = false;
    }
    void stop() { sinceMs_.reset(); }
    bool waiting() const { return sinceMs_.has_value(); }
    /// One look a second; a request that Windows refuses is made again at the next. The result, each time the front was taken; at the end the last refusal,
    /// when nothing was taken after it; and once Way::Already, when the bar only stood over the windows.
    std::optional<Report> look(Calls& calls, std::int64_t nowMs);

private:
    std::optional<std::int64_t> sinceMs_;
    std::optional<Report> refused_;
    int times_ = 0;
    bool toldOver_ = false;
};

/// "event=wall.front way=attached": names only, nothing about the other window.
std::string logLine(const Report& report);

/// What the wall sees of the window in front while it runs.
enum class Sight {
    Wall,    ///< the wall, or another window of its own thread
    None,    ///< no window (the lock screen, a question of Windows), or the wall is minimised, is on another virtual desktop or waits for its own file dialog
    Shown,   ///< a window that can be seen; or a hidden one while another window stands over the wall (a menu, a window somebody works in)
    Hidden   ///< a window that is not shown, is minimised or is the desktop behind the wall, and nothing stands over the wall
};

/// When a running wall takes the front back. Asked with one look a second from the moment the wall loses the front.
class Watch {
public:
    static constexpr std::int64_t kLookMs = 1000;
    static constexpr int kHiddenLooks = 3;                    ///< a program that is opening can have the front for a moment before its window is shown
    static constexpr int kShownLooks = 10;                    ///< a window that is shown had the front this long: said once in the log
    static constexpr int kTries = 3;                          ///< a program that takes the front again and again is not fought for ever
    static constexpr std::int64_t kSettledMs = 60 * 1000;     ///< the wall kept the front this long: the tries count anew

    enum class Do { Nothing, Take, Tell };

    /// Take: ask for the front now. Tell: a shown window keeps it, write one line. Sight::Wall is told once as the wall gets the front.
    Do look(Sight sight, std::int64_t nowMs);

private:
    int hidden_ = 0;
    int shown_ = 0;
    int tries_ = 0;
    std::optional<std::int64_t> wallSinceMs_;
};

/// For the wall's window (an HWND) in the calling thread, the main thread. Sight::Wall on other platforms. `desk`: the operator's window on the other screen
/// (ruling 902), 0 for none. A window that stands over it counts as one over the wall, and the desktop is behind the two together.
Sight sight(std::uintptr_t window, std::uintptr_t desk = 0);

/// takeFrontOnce() for this window (an HWND) of the calling thread, the main thread. Nothing on other platforms. `silent` gets the window that did not answer.
std::optional<Report> takeFront(std::uintptr_t window, std::uintptr_t* silent = nullptr);

/// SlowStart::tryAgain() for this window; `silent` as takeFront() gave it, `desk` as in sight().
std::optional<Report> takeFrontAgain(SlowStart& slow, std::uintptr_t window, std::uintptr_t desk, std::uintptr_t silent, std::int64_t nowMs);

/// AfterScreens::look() for this window; `desk` as in sight().
std::optional<Report> takeFrontAfterScreens(AfterScreens& after, std::uintptr_t window, std::uintptr_t desk, std::int64_t nowMs);

}  // namespace mithnah::shell::front
