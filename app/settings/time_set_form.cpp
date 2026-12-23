#include "settings/time_set_form.h"

namespace mithnah::settings {

TimeSetForm::TimeSetForm(bool h24, int firstYear, int lastYear, const std::optional<common::CivilDate>& date)
    : h24_(h24), firstYear_(firstYear), lastYear_(lastYear < firstYear ? firstYear : lastYear) {
    if (!date || !common::isValid(*date) || date->y < firstYear_ || date->y > lastYear_) return;
    values_[index(Box::Day)] = date->d;
    values_[index(Box::Month)] = date->m;
    values_[index(Box::Year)] = date->y;
}

int TimeSetForm::low(Box box) const {
    switch (box) {
        case Box::Day:
        case Box::Month: return 1;
        case Box::Year: return firstYear_;
        case Box::Hour: return h24_ ? 0 : 1;
        case Box::Minute: return 0;
        case Box::Meridiem: return kAm;
    }
    return 0;
}

int TimeSetForm::high(Box box) const {
    switch (box) {
        case Box::Day: return 31;   // whatever the month: he may type the day first; result() knows the month
        case Box::Month: return 12;
        case Box::Year: return lastYear_;
        case Box::Hour: return h24_ ? 23 : 12;
        case Box::Minute: return 59;
        case Box::Meridiem: return kPm;
    }
    return 0;
}

void TimeSetForm::set(Box box, const std::optional<int>& v) {
    if (box == Box::Hour && pmFromHour_) values_[index(Box::Meridiem)] = meridiemBefore_;   // the evening of «15» goes with the 15
    if (box == Box::Hour || box == Box::Meridiem) pmFromHour_ = false;
    values_[index(box)] = v;
}

void TimeSetForm::digit(Box box, int d) {
    if (!has(box) || box == Box::Meridiem || d < 0 || d > 9) return;
    const std::size_t places = box == Box::Year ? 4 : 2;
    if (box != typing_ || digits_.size() >= places) digits_.clear();
    typing_ = box;
    digits_.push_back(static_cast<char>('0' + d));
    int n = std::stoi(digits_);
    std::optional<int> v;
    if (box == Box::Hour && !h24_ && n >= 13 && n <= 23) {   // 15 is 3 مساءً, and the box shows it so at once
        set(box, n - 12);
        meridiemBefore_ = values_[index(Box::Meridiem)];
        pmFromHour_ = true;
        values_[index(Box::Meridiem)] = kPm;
        digits_.clear();
        return;
    }
    if (box == Box::Year && digits_.size() == 2) {   // 27 is 2027; two more digits make it a year of four places
        n += 2000;
        if (n >= low(box) && n <= high(box)) v = n;
    }
    if ((box != Box::Year || digits_.size() == places) && n >= low(box) && n <= high(box)) v = n;
    set(box, v);
}

void TimeSetForm::step(Box box, bool up) {
    if (!has(box)) return;
    digits_.clear();
    if (box == Box::Meridiem) {
        set(box, up ? kAm : kPm);
        return;
    }
    const std::optional<int> v = value(box);
    const int lo = low(box);
    const int hi = high(box);
    if (!v) set(box, up || box == Box::Year ? lo : hi);
    else if (box == Box::Year) set(box, up ? (*v < hi ? *v + 1 : hi) : (*v > lo ? *v - 1 : lo));
    else if (box == Box::Hour) values_[index(box)] = up ? (*v < hi ? *v + 1 : lo) : (*v > lo ? *v - 1 : hi);   // from 15 on: the evening stays
    else set(box, up ? (*v < hi ? *v + 1 : lo) : (*v > lo ? *v - 1 : hi));
}

void TimeSetForm::clear(Box box) {
    digits_.clear();
    set(box, std::nullopt);
}

std::optional<common::CivilDateTime> TimeSetForm::result() const {
    for (int i = 0; i < kBoxes; ++i)
        if (has(static_cast<Box>(i)) && !values_[static_cast<std::size_t>(i)]) return std::nullopt;
    common::CivilDateTime t;
    t.date = common::CivilDate{*value(Box::Year), *value(Box::Month), *value(Box::Day)};
    t.hour = *value(Box::Hour);
    if (!h24_) t.hour = t.hour % 12 + (*value(Box::Meridiem) == kPm ? 12 : 0);   // 12 صباحاً is 0, 12 مساءً is 12
    t.minute = *value(Box::Minute);
    if (!common::isValid(t)) return std::nullopt;
    return t;
}

}  // namespace mithnah::settings
