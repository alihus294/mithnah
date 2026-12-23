// The wall takes the front once, when it starts full screen (Qt-free; does nothing on other platforms). After the app ended, Windows refuses the front to
// the app the launcher starts again: neither of the two is in front, so the taskbar or an open window stays over the wall and the keyboard goes there.
// Called once, never by a timer: a window opened over the running wall keeps the front. No key is ever sent, and the wall never stays topmost.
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

/// takeFrontOnce() for this window (an HWND) of the calling thread, the main thread. Nothing on other platforms.
std::optional<Report> takeFront(std::uintptr_t window);

}  // namespace mithnah::shell::front
