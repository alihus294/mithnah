// The boxes of «ضبط التاريخ والوقت» without the screen (1.0.6, E-1b): what a key or a press on + and − does to them, and when they make a date and time.
// No Qt, no clock and nothing saved: core (TimeSource::beginWallEntry) judges the result, and the review reads it back before it counts.
// A box never changes another one to a value nobody chose: a minute that passes 59 leaves the hour alone, and no month or year touches the day: a day the
// month does not have makes no result(). An hour typed as 13-23 on a 12-hour wall is the one that chooses مساءً, and takes that back when it is typed again.
#pragma once

#include <array>
#include <optional>
#include <string>

#include "common/civil_date.h"

namespace mithnah::settings {

class TimeSetForm {
public:
    enum class Box { Day, Month, Year, Hour, Minute, Meridiem };
    static constexpr int kBoxes = 6;
    static constexpr int kAm = 0;
    static constexpr int kPm = 1;

    /// `h24`: the hour runs 0-23 and there is no صباحاً/مساءً. The years offered are firstYear..lastYear. `date`: what the date boxes start from (only a
    /// date the caller trusts: not in Doubt, nor under a zone warning); the hour, the minute and صباحاً/مساءً always start empty.
    TimeSetForm(bool h24, int firstYear, int lastYear, const std::optional<common::CivilDate>& date);

    int firstYear() const { return firstYear_; }
    bool has(Box box) const { return box != Box::Meridiem || !h24_; }
    /// The value of the box; none while it is empty or what is typed in it is not a value of it.
    std::optional<int> value(Box box) const { return values_[index(box)]; }
    /// The digits typed into the box since the focus came to it, as typed (also when they make no value: «75»); empty when it was not typed into.
    std::string typed(Box box) const { return box == typing_ ? digits_ : std::string(); }

    /// One digit 0-9 typed into the box. The first one replaces what stood there; after the last place a new number begins.
    void digit(Box box, int d);
    /// + (up) or −: an empty box takes its first (last) value, the others go round, the year stops at its ends. صباحاً is up and مساءً is down.
    void step(Box box, bool up);
    void clear(Box box);
    /// What is typed in the box makes no value of it («75», «32»): it is gone when the focus leaves, so it has to be said.
    bool unread(Box box) const { return !typed(box).empty() && !value(box); }
    /// The focus went to another box: the next digit begins a new number.
    void leave() { digits_.clear(); }

    /// The date and time of the boxes; none while one of them has no value.
    std::optional<common::CivilDateTime> result() const;

private:
    static std::size_t index(Box box) { return static_cast<std::size_t>(box); }
    int low(Box box) const;
    int high(Box box) const;
    void set(Box box, const std::optional<int>& v);

    bool h24_;
    int firstYear_, lastYear_;
    std::array<std::optional<int>, kBoxes> values_;
    Box typing_ = Box::Day;
    std::string digits_;
    bool pmFromHour_ = false;              ///< مساءً was chosen by an hour of 13-23
    std::optional<int> meridiemBefore_;    ///< what stood there before it
};

}  // namespace mithnah::settings
