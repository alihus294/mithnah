// The order in which a restarted wall takes the front (shell/front.h): every path raises the wall first (the front alone left it under an open Notepad on
// Windows 10, way=attached), every path detaches, and no path leaves the wall topmost. Plain C++, no Qt, no QtTest.
#include <cstddef>
#include <deque>
#include <iostream>
#include <string>

#include "shell/front.h"

using namespace mithnah::shell::front;

namespace {

int checks = 0, failures = 0;

void equal(const std::string& got, const std::string& want, const std::string& name) {
    ++checks;
    if (got == want) return;
    ++failures;
    std::cerr << "FAIL " << name << ": got '" << got << "', expected '" << want << "'\n";
}

class FakeCalls : public Calls {
public:
    Holder now = Holder::OtherThread;
    bool answers = true;
    bool attachWorks = true;
    bool given = true;                 // Windows gives the front when it is asked
    int refusedFirst = 0;              // ... but not the first times
    bool comesByItself = false;        // the wall gets the front while the other window is asked for an answer
    bool moves = false;                // ... or another window gets it, one that answers
    std::deque<bool> topmostResults;   // the results of setTopmost(), then true
    std::string order;
    int window = 1, seen = 0;          // the window in front, and the one holder() saw last
    Again front = Again::Same;
    bool opened = false;               // a person opens another window while the first is waited for
    int waits = 0;

    Bar taskbar = Bar::Away;
    bool sinks = true;   // raising the windows puts the bar behind them
    Bar bar() override {
        seen = window;
        if (sinks && (order.find("notop") != std::string::npos || order.find("lower") != std::string::npos)) return Bar::Away;
        return taskbar;
    }
    void lowerBar() override { order += "lower "; }

    Again again() override {
        seen = window;
        return front;
    }

    Holder holder() override {
        seen = window;
        return now;
    }
    bool sameHolder() override { return seen == window; }
    bool holderAnswers() override {
        order += "answers ";
        ++waits;
        if (opened) window = 3;
        if (comesByItself) now = Holder::Wall;
        if (window == 2) return true;
        if (moves) window = 2;
        return answers;
    }
    bool attach() override {
        order += "attach ";
        return attachWorks;
    }
    void detach() override { order += "detach "; }
    void ask() override {
        order += "ask ";
        if (refusedFirst > 0) --refusedFirst;
        else if (given) now = Holder::Wall;
    }
    bool setTopmost(bool on) override {
        order += on ? "top " : "notop ";
        if (topmostResults.empty()) return true;
        const bool ok = topmostResults.front();
        topmostResults.pop_front();
        return ok;
    }
};

const struct {
    const char* name;
    Holder holder;
    bool answers, attachWorks, given;
    std::deque<bool> topmostResults;
    const char* order;
    const char* line;
    int refusedFirst = 0;
    bool comesByItself = false;
    bool moves = false;
} kCases[] = {
    {"in front already", Holder::Wall, true, true, true, {}, "top notop ", "way=already"},
    {"nobody in front", Holder::Nobody, true, true, true, {}, "top notop ask ", "way=direct"},
    {"nobody in front, refused", Holder::Nobody, true, true, false, {}, "top notop ask ask ", "way=raised obstacle=not_given"},
    {"another window in front", Holder::OtherThread, true, true, true, {}, "top notop answers attach ask detach ", "way=attached"},
    {"refused though attached", Holder::OtherThread, true, true, false, {}, "top notop answers attach ask detach answers attach ask detach ", "way=raised obstacle=not_given"},
    {"it hangs: never attached", Holder::OtherThread, false, true, true, {}, "top notop answers ", "way=raised obstacle=no_answer"},
    {"it has higher rights", Holder::OtherThread, true, false, true, {}, "top notop answers attach ", "way=raised obstacle=attach_refused"},
    {"topmost not taken back at once", Holder::Nobody, true, true, false, {true, false, true}, "top notop notop ask ask ", "way=raised obstacle=not_given"},
    {"not even raised", Holder::Nobody, true, true, false, {false}, "top notop ask ask ", "way=failed obstacle=not_given order=not_raised"},
    {"in front, but not raised", Holder::Wall, true, true, true, {false}, "top notop ", "way=already order=not_raised"},
    {"it stayed topmost", Holder::Nobody, true, true, true, {true, false, false}, "top notop notop ask ", "way=direct order=still_topmost"},
    {"given at the second request", Holder::OtherThread, true, true, true, {}, "top notop answers attach ask detach answers attach ask detach ", "way=attached", 1},
    {"it hangs, and the front comes by itself", Holder::OtherThread, false, true, true, {}, "top notop answers ", "way=already obstacle=no_answer", 0, true},
    {"it hangs, and another window takes its place", Holder::OtherThread, false, true, true, {}, "top notop answers answers attach ask detach ", "way=attached", 0, false, true},
};

// One look a second: W the wall, S a window that is shown, H a hidden one, N none. '1' where the wall takes the front, 't' where it writes that a shown window keeps it.
void watched(const std::string& looks, const std::string& want, const std::string& name) {
    Watch watch;
    std::string taken;
    std::int64_t now = 0;
    for (const char c : looks) {
        const Watch::Do next = watch.look(c == 'W' ? Sight::Wall : c == 'S' ? Sight::Shown : c == 'N' ? Sight::None : Sight::Hidden, now);
        taken += next == Watch::Do::Take ? '1' : next == Watch::Do::Tell ? 't' : '.';
        now += Watch::kLookMs;
    }
    equal(taken, want, name);
}

void watchCases() {
    const std::string threeTries = "WHHHHHHHHH", taken = "...1..1..1";
    watched("WHHH", "...1", "a hidden window in front is taken at the third look");
    watched("HHH", "..1", "also when the wall never had the front");
    watched("WSSSSSSSSSSSSW", "..........t...", "a window that can be seen keeps the front, said once");
    watched("WNNNNNNNNNNNNW", "..............", "the lock screen: nothing is taken, nothing is said");
    watched("WHHNHHN", ".......", "nor counted as hidden");
    watched("WHHSHHS", ".......", "hidden for a moment between two windows: nothing is taken");
    watched("WSSHHH", ".....1", "the window that was seen is gone and a hidden one is left");
    watched(threeTries + "HHHHHH", taken + "......", "three tries, no more");
    watched("WHHHWHHHWHHHWHHH", "...1...1...1....", "taken from the wall again at once: three tries in all");
    watched(threeTries + std::string(61, 'W') + "HHH", taken + std::string(63, '.') + "1", "the wall kept the front for a minute: the tries count anew");
    watched(threeTries + std::string(59, 'W') + "HHH", taken + std::string(62, '.'), "not for a minute: they do not");
}

// The start's request met a window that did not answer; then one try a second. `fronts`, one letter a try: s the same window, answers not; S it answers;
// O it answers, and a person opened another window meanwhile; X another window is in front; N none; W the wall. The last letter stays.
void slowStart(const std::string& fronts, int wantTries, const std::string& want, const std::string& wantOrder, const std::string& name, bool attachWorks = true, bool given = true) {
    SlowStart slow;
    slow.begin({Way::Raised, Obstacle::NoAnswer, Order::Raised}, 0);
    std::string got = "nothing", order;
    int tries = 0;
    for (std::int64_t now = SlowStart::kEveryMs; now <= 60 * 1000 && slow.waiting(); now += SlowStart::kEveryMs, ++tries) {
        const std::size_t at = static_cast<std::size_t>(tries);
        const char c = at < fronts.size() ? fronts[at] : fronts.back();
        FakeCalls calls;
        calls.front = c == 'W' ? Again::Wall : c == 'N' ? Again::Nobody : c == 'X' ? Again::Other : Again::Same;
        calls.answers = c != 's';
        calls.opened = c == 'O';
        calls.attachWorks = attachWorks;
        calls.given = given;
        if (const auto report = slow.tryAgain(calls, now)) got = logLine(*report);
        ::equal(calls.waits <= 1 ? "one" : "more", "one", name + ", the waits of a try");
        order = calls.order;
        FakeCalls after;
        if (!slow.waiting()) ::equal(slow.tryAgain(after, now) || !after.order.empty() ? "again" : "over", "over", name + ", over is over");
    }
    equal(std::to_string(tries), std::to_string(wantTries), name + ", the tries");
    equal(got, "event=wall.front " + want, name + ", the end");
    equal(order, wantOrder, name + ", the order of the last try");
}

void slowStartCases() {
    const std::string took = "answers top notop attach ask detach ";
    slowStart("ssS", 3, "way=attached", took, "it answers at the third try");
    slowStart("sX", 2, "way=raised obstacle=other_window", "", "another window appears: neither asked nor raised over");
    slowStart("sOX", 3, "way=raised obstacle=other_window", "", "another window appears while the first is waited for");
    slowStart("O", 20, "way=raised obstacle=no_answer", "answers ", "never taken from the window that came during the wait");
    slowStart("s", 20, "way=raised obstacle=no_answer", "answers ", "it never answers: twenty seconds, no more, and never raised again");
    slowStart("sNNS", 4, "way=attached", took, "no window in front for a moment");
    slowStart("N", 20, "way=raised obstacle=no_answer", "", "no window in front, the lock screen");
    slowStart("sW", 2, "way=already obstacle=no_answer", "", "the wall got the front by itself");
    slowStart("sS", 2, "way=raised obstacle=attach_refused", "answers top notop attach ", "it answers and has higher rights", false);
    slowStart("sS", 2, "way=raised obstacle=not_given", took, "it answers and Windows does not give the front", true, false);

    for (const Report& first : {Report{Way::Attached, Obstacle::None, Order::Raised}, Report{Way::Already, Obstacle::NoAnswer, Order::Raised}, Report{Way::Raised, Obstacle::AttachRefused, Order::Raised},
                                Report{Way::Raised, Obstacle::NotGiven, Order::Raised}}) {
        SlowStart slow;
        slow.begin(first, 0);
        ::equal(slow.waiting() ? "waiting" : "over", "over", "not after " + logLine(first));
    }
}

// A second screen came; then one look a second. B: its taskbar has the front, b: and does not answer, O: a person opens another window meanwhile, r: Windows refuses, v: the bar only stands over
// the windows, V: and stays there when they are raised (it is topmost), u: a person uses another
// window;
// any other letter: another window has it. `want`: '1' where the front was taken, 'x' where the last refusal was told, 'v' where a bar that only stood over them was told, and '|' where the looking is over.
void afterScreens(const std::string& fronts, const std::string& want, const std::string& name) {
    AfterScreens after;
    after.begin(0);
    std::string got;
    for (std::size_t n = 0; n < fronts.size() && after.waiting(); ++n) {
        const char c = fronts[n];
        FakeCalls calls;
        calls.taskbar = c == 'v' || c == 'V' ? Bar::Over : c == 'u' ? Bar::Beside : c == 'B' || c == 'b' || c == 'O' || c == 'r' ? Bar::HasFront : Bar::Away;
        calls.sinks = c != 'V';
        calls.answers = c != 'b';
        calls.opened = c == 'O';
        calls.given = c != 'r';
        const auto report = after.look(calls, static_cast<std::int64_t>(n + 1) * Watch::kLookMs);
        got += !report ? '.' : report->way == Way::Attached ? '1' : report->way == Way::Already ? 'v' : 'x';
        if (!after.waiting()) got += '|';
        const std::string order = c == 'B' || c == 'r' ? "answers top notop attach ask detach " : c == 'b' || c == 'O' ? "answers " : c == 'v' || c == 'V' ? "top notop " : c == 'u' ? "lower " : "";
        ::equal(calls.order, after.waiting() ? order : "", name + ", the order at look " + std::to_string(n + 1));
    }
    equal(got, want, name);
}

void afterScreensCases() {
    const auto dots = [](std::size_t n) { return std::string(n, '.'); };
    afterScreens("WWWBWW", "...1..", "the new taskbar gets the front some seconds later: the wall had it before");
    afterScreens("B", "1", "it has it at the first look");
    afterScreens("PPPB", "...1", "another window keeps the front, and the taskbar it leaves behind does not");
    afterScreens("bbB", "..1", "it is busy, then answers");
    afterScreens("OW", "..", "a person opened a window while the bar was waited for");
    afterScreens("BWBWBWBW", "1.1.1.|", "three times, then a person is left to it");
    afterScreens("rrrrrB", ".....1", "refused, and asked again until it is given");
    afterScreens("rrrrrB" + std::string(14, 'W'), ".....1" + dots(14) + "|", "a refusal before it is not told");
    afterScreens(std::string(20, 'r'), dots(19) + "x|", "always refused: told once, at the end");
    afterScreens(std::string(21, 'W'), dots(20) + "|", "twenty seconds, no longer");
    afterScreens("vvvvvW", "v.....", "it stands over them: raised each time, never asked for, told once");
    afterScreens("VVvW", "..v.", "a topmost bar: tried until it goes, and told only then");
    afterScreens("uuPW", "v...", "a person uses another window: only the bar goes down, each time it comes, told once");
    afterScreens("uB", "v1", "the window is closed and the bar gets the front");
    afterScreens("vB", "v1", "then it gets the front too");
    AfterScreens after;
    const auto takes = [&after](std::int64_t now) {
        FakeCalls calls;
        calls.taskbar = Bar::HasFront;
        return after.look(calls, now).has_value();
    };
    ::equal(takes(1000) || after.waiting() ? "asked" : "left", "left", "no screen came");
    after.begin(0);
    after.stop();
    ::equal(takes(1000) || after.waiting() ? "asked" : "left", "left", "it went again");
    after.begin(0);
    ::equal(takes(1000) && takes(2000) && takes(3000) && !takes(4000) ? "three" : "other", "three", "three times");
    after.begin(5000);
    ::equal(takes(6000) && takes(7000) && takes(8000) && !takes(9000) ? "three" : "other", "three", "another screen: the times count anew");
}

}  // namespace

int main() {
    afterScreensCases();
    watchCases();
    slowStartCases();
    for (const auto& c : kCases) {
        FakeCalls calls;
        calls.now = c.holder;
        calls.answers = c.answers;
        calls.attachWorks = c.attachWorks;
        calls.given = c.given;
        calls.topmostResults = c.topmostResults;
        calls.refusedFirst = c.refusedFirst;
        calls.comesByItself = c.comesByItself;
        calls.moves = c.moves;
        const Report report = takeFrontOnce(calls);
        equal(calls.order, c.order, std::string(c.name) + ", the order");
        equal(logLine(report), std::string("event=wall.front ") + c.line, std::string(c.name) + ", the log line");
    }
    std::cout << "test_app_front: " << checks << " checks, " << failures << " failed\n";
    return failures == 0 ? 0 : 1;
}
