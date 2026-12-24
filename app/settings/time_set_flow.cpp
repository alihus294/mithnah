#include "settings/time_set_flow.h"

#include <string>
#include <utility>

namespace mithnah::settings {

TimeSetFlow::TimeSetFlow(TimeSetForm form, Port port) : form_(std::move(form)), port_(std::move(port)) {}

std::optional<common::Error> TimeSetFlow::takeError() {
    std::optional<common::Error> e;
    e.swap(error_);
    return e;
}

void TimeSetFlow::painted() {
    if (painted_) return;
    painted_ = true;
    sinceMs_ = port_.nowMs();
}

void TimeSetFlow::hold() {
    if (painted_) sinceMs_ = port_.nowMs();
    if (step_ == Step::Review) focus_ = Item::Back;
}

bool TimeSetFlow::guarded() const { return !painted_ || port_.nowMs() - sinceMs_ < kGuardMs; }

bool TimeSetFlow::refused(Item item) {
    const bool saves = step_ == Step::Review && item == Item::Yes;
    const bool again = saves && yesRefused_ && port_.nowMs() - refusedYesAtMs_ < kGuardMs;
    if (!guarded() && !again) return false;
    if (saves) {   // the second press of the same double click saves no time either (ruling 890)
        yesRefused_ = true;
        refusedYesAtMs_ = port_.nowMs();
    }
    return true;
}

void TimeSetFlow::go(Step step, Item focus) {
    step_ = step;
    painted_ = false;
    yesRefused_ = false;
    setFocus(focus);
}

void TimeSetFlow::setFocus(Item item) {
    if (item != focus_) {
        if (step_ == Step::Entry && isBox(focus_) && note_ == Note::None) note_ = unreadNote(boxOf(focus_));
        form_.leave();
    }
    focus_ = item;
}

// Typed, and no value of its box: said when the focus leaves it, in the line that fits best, never dropped without a word.
TimeSetFlow::Note TimeSetFlow::unreadNote(TimeSetForm::Box box) const {
    if (!form_.unread(box)) return Note::None;
    if (box == TimeSetForm::Box::Day) return Note::NoSuchDate;
    if (box == TimeSetForm::Box::Year && form_.typed(box).size() == 4 && form_.typed(box) < std::to_string(form_.firstYear())) return Note::BeforeBuild;
    return Note::EmptyBox;
}

void TimeSetFlow::move(int delta) {
    if (step_ == Step::Review) focus_ = delta > 0 ? Item::Yes : Item::Back;   // «رجوع» at the right, as every safe answer
    if (step_ != Step::Entry) return;
    int to = static_cast<int>(focus_) + (delta > 0 ? 1 : -1);
    if (to == static_cast<int>(Item::Meridiem) && !form_.has(TimeSetForm::Box::Meridiem)) to += delta > 0 ? 1 : -1;
    if (to < 0 || to > static_cast<int>(Item::Back)) return;
    setFocus(static_cast<Item>(to));
}

void TimeSetFlow::vertical(bool up) {
    if (step_ == Step::Review) {
        focus_ = focus_ == Item::Yes ? Item::Back : Item::Yes;
    } else if (step_ == Step::Entry && isBox(focus_)) {
        note_ = Note::None;
        form_.step(boxOf(focus_), up);
    } else if (step_ == Step::Entry && up) {
        setFocus(form_.has(TimeSetForm::Box::Meridiem) ? Item::Meridiem : Item::Minute);
    }
}

void TimeSetFlow::digit(int d) {
    if (step_ != Step::Entry || !isBox(focus_)) return;
    note_ = Note::None;
    form_.digit(boxOf(focus_), d);
}

void TimeSetFlow::backspace() {
    if (step_ == Step::Entry && isBox(focus_)) form_.clear(boxOf(focus_));
}

void TimeSetFlow::enter() {
    if (refused(focus_)) return;
    if (step_ == Step::Entry && isBox(focus_)) move(1);
    else press(focus_);
}

void TimeSetFlow::press(Item item) {
    if (refused(item)) return;
    if (step_ == Step::Entry) {
        if (isBox(item)) setFocus(item);
        else if (item == Item::Next) next();
        else if (item == Item::Back) close();
    } else if (step_ == Step::Review) {
        if (item == Item::Back) backToBoxes(Note::None);
        else if (item == Item::Yes) yes();
    }
}

void TimeSetFlow::pressStep(TimeSetForm::Box box, bool up) {
    if (guarded() || step_ != Step::Entry || !form_.has(box)) return;
    note_ = Note::None;
    setFocus(static_cast<Item>(box));
    form_.step(box, up);
}

void TimeSetFlow::next() {
    note_ = Note::None;
    for (int i = 0; i < TimeSetForm::kBoxes; ++i) {
        const auto box = static_cast<TimeSetForm::Box>(i);
        if (!form_.has(box) || form_.value(box)) continue;
        note_ = Note::EmptyBox;
        setFocus(static_cast<Item>(i));
        return;
    }
    const std::optional<common::CivilDateTime> typed = form_.result();
    if (!typed) {
        note_ = Note::NoSuchDate;
        setFocus(Item::Day);
        return;
    }
    const std::optional<time::WallEntryAnswer> a = port_.begin(*typed);
    if (!a) {   // locked beneath the screen, or no clock any more
        close();
        return;
    }
    switch (a->refusal) {
        case time::WallRefusal::None:
            entry_.emplace(a->entry);
            go(Step::Review, Item::Back);
            return;
        case time::WallRefusal::NoSuchTime:
            note_ = Note::NoSuchHour;
            setFocus(Item::Hour);
            return;
        case time::WallRefusal::BeforeBuild:
            note_ = Note::BeforeBuild;
            setFocus(Item::Day);
            return;
        case time::WallRefusal::Invalid:
        case time::WallRefusal::OutOfRange:   // the years offered do not reach it
            note_ = Note::NoSuchDate;
            setFocus(Item::Day);
            return;
    }
}

// «رجوع» keeps every box: one wrong digit does not cost him the others, and what he then passes on with «التالي» is read back again before it counts.
// A void entry has run away from the boxes: its time is chosen again, never offered a second time. The date stays.
void TimeSetFlow::backToBoxes(Note note) {
    port_.cancel();
    entry_.reset();
    if (note == Note::Void) {
        form_.clear(TimeSetForm::Box::Hour);
        form_.clear(TimeSetForm::Box::Minute);
        form_.clear(TimeSetForm::Box::Meridiem);
    }
    note_ = note;
    go(Step::Entry, Item::Day);
}

void TimeSetFlow::yes() {
    if (!entry_) return;
    const common::Status s = port_.save(entry_->id);
    if (s.ok()) {
        saved_ = true;
        entry_.reset();
        step_ = Step::Closed;
    } else if (s.error().code == "time.no_pending_proposal") {
        backToBoxes(Note::Void);
    } else {
        error_ = s.error();
        hold();
    }
}

void TimeSetFlow::tick() {
    if (step_ != Step::Review) return;
    const std::optional<time::WallEntry> now = port_.held();
    if (!now || !entry_ || now->id != entry_->id) {
        backToBoxes(Note::Void);
        return;
    }
    entry_ = now;
}

void TimeSetFlow::close() {
    if (step_ == Step::Closed) return;
    port_.cancel();
    entry_.reset();
    step_ = Step::Closed;
}

}  // namespace mithnah::settings
