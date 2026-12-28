// The wall takes the front when it starts full screen, and while it runs only from a window nobody can see (Qt-free; does nothing on other platforms). After the app ended, Windows refuses the front to
// the app the launcher starts again: neither of the two is in front, so the taskbar or an open window stays over the wall and the keyboard goes there.
// A window a person can see over the running wall keeps the front. A hidden one does not (Watch): Windows gives the front to windows that are not shown too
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

/// The Windows calls takeFrontOnce() orders. Unit tests replace them.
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
};

enum class Way {
    Already,   ///< the wall had the front, or got it from Windows without being given it by a request of ours
    Direct,
    Attached,
    Raised,
    Failed
};
enum class Obstacle { None, NoAnswer, AttachRefused, NotGiven };
enum class Order { Raised, NotRaised, StillTopmost };

struct Report {
    Way way = Way::Failed;
    Obstacle obstacle = Obstacle::None;   ///< why the front was not taken (Raised, Failed), or what stood in the way before it came by itself (Already)
    Order order = Order::Raised;          ///< said in the log on every path when it is not the plain one: a wall in front can still lie under a window
};

/// The order of decisions. The wall is first raised above every window that is not itself topmost, once and on every path; then it
/// asks for the front. Whoever attached is detached again.
Report takeFrontOnce(Calls& calls);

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

/// takeFrontOnce() for this window (an HWND) of the calling thread, the main thread. Nothing on other platforms.
std::optional<Report> takeFront(std::uintptr_t window);

}  // namespace mithnah::shell::front
