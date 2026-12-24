// The steps of «ضبط التاريخ والوقت» without the screen (1.0.6, E-1b): the boxes, then what core holds is read back, and only «نعم، صحيحان» on the review saves.
// No Qt: the dialog paints this and passes keys and presses to it. Every press and Enter is ignored for kGuardMs from the first paint of a step and from hold().
#pragma once

#include <cstdint>
#include <functional>
#include <optional>

#include "common/result.h"
#include "settings/click_guard.h"
#include "settings/time_set_form.h"
#include "time/time_source.h"

namespace mithnah::settings {

class TimeSetFlow {
public:
    static constexpr std::int64_t kGuardMs = kClickGuardMs;
    enum class Step { Entry, Review, Closed };
    /// What has the focus; the boxes are in the order of TimeSetForm::Box.
    enum class Item { Day, Month, Year, Hour, Minute, Meridiem, Next, Back, Yes };
    /// The line of the entry step: why nothing went on.
    enum class Note { None, EmptyBox, NoSuchDate, NoSuchHour, BeforeBuild, Void };

    struct Port {
        std::function<std::optional<time::WallEntryAnswer>(const common::CivilDateTime&)> begin;   ///< none: locked, or no clock
        std::function<std::optional<time::WallEntry>()> held;
        std::function<common::Status(std::uint64_t)> save;
        std::function<void()> cancel;
        std::function<std::int64_t()> nowMs;   ///< a steady clock
    };

    TimeSetFlow(TimeSetForm form, Port port);

    Step step() const { return step_; }
    Item focus() const { return focus_; }
    Note note() const { return note_; }
    const TimeSetForm& form() const { return form_; }
    /// The entry core holds, as last read (review only): what the screen shows and what «نعم» saves.
    const std::optional<time::WallEntry>& entry() const { return entry_; }
    /// The error of a save that failed; nothing was changed and the review stays. Taken once.
    std::optional<common::Error> takeError();
    bool saved() const { return saved_; }

    void painted() { guard_.painted(); }   ///< the step is on the screen: the guard counts from the first call of each step
    void hold();      ///< a card, a toast or the window's activation: the guard again, and the review is back on «رجوع»
    bool guarded() const { return guard_.held(); }

    void move(int delta);             ///< +1 to the next control (the left arrow), -1 back; it does not go round
    /// The arrows ← and →: as move(); but while neither صباحاً nor مساءً is chosen they choose the one on their side, for the two stand side by side
    /// (seen on Windows 10: ← went past both). What is chosen is never changed by them.
    void horizontal(bool left);
    void vertical(bool up);           ///< a box: + or −; a button of the entry step: up goes back to the boxes; the review: to the other button
    void digit(int d);
    void backspace();
    void enter();                     ///< a box: on to the next control; a button: its press
    void press(Item item);            ///< the mouse on a box (focus only) or a button
    void pressStep(TimeSetForm::Box box, bool up);   ///< + and −, صباحاً (up) and مساءً
    void tick();                      ///< each second: the entry runs on, or is void
    void close();                     ///< Esc, idle, the settings closed: the entry is dropped, nothing is saved

private:
    static bool isBox(Item i) { return i <= Item::Meridiem; }
    static TimeSetForm::Box boxOf(Item i) { return static_cast<TimeSetForm::Box>(i); }
    void go(Step step, Item focus);
    void setFocus(Item item);
    Note unreadNote(TimeSetForm::Box box) const;
    void next();
    void backToBoxes(Note note);
    void yes();

    TimeSetForm form_;
    Port port_;
    Step step_ = Step::Entry;
    Item focus_ = Item::Day;
    Note note_ = Note::None;
    std::optional<time::WallEntry> entry_;
    std::optional<common::Error> error_;
    bool saved_ = false;
    ClickGuard guard_;
    /// A press on `item` comes too soon; a refused «نعم» waits a whole guard again, «رجوع» does not (ruling 890).
    bool refused(Item item) { return guard_.refused(step_ == Step::Review && item == Item::Yes); }
};

}  // namespace mithnah::settings
