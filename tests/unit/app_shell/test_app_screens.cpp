// Which screen the worshippers see (shell/screens.h, ruling 902), from lists of screens nobody has to plug in. Plain C++, no Qt, no QtTest.
#include <iostream>
#include <string>
#include <vector>

#include "shell/screens.h"

using namespace mithnah::shell::screens;

namespace {

int checks = 0, failures = 0;

std::string text(const Rect& r) { return std::to_string(r.width) + "x" + std::to_string(r.height) + "@" + std::to_string(r.x) + "," + std::to_string(r.y); }
std::string text(const Arrangement& a) { return "wall " + text(a.wall) + " desk " + (a.desk ? text(*a.desk) : std::string("none")); }

void same(const std::string& got, const std::string& want, const std::string& name) {
    ++checks;
    if (got == want) return;
    ++failures;
    std::cerr << "FAIL " << name << ": got '" << got << "', expected '" << want << "'\n";
}

const Screen kLaptop{"laptop", {0, 0, 1366, 768}, true};
const Screen kProjector{"projector", {1366, 0, 1024, 768}, false};
const Screen kTelevision{"television", {-1920, 0, 1920, 1080}, false};

void arrangeCases() {
    const auto check = [](const std::vector<Screen>& screens, bool swapped, const std::string& want, const std::string& name) { same(text(arrange(screens, swapped)), want, name); };
    const std::string single = "wall 1366x768@0,0 desk none";
    check({kLaptop}, false, single, "one screen: one window");
    check({kLaptop}, true, single, "one screen: the saved swap says nothing");
    check({kLaptop, {"projector", kLaptop.geometry, false}}, false, single, "duplicate: one window");
    check({{"projector", kLaptop.geometry, false}, kLaptop}, true, single, "duplicate, the primary listed last, swapped: one window");
    check({kLaptop, kProjector}, false, "wall 1024x768@1366,0 desk 1366x768@0,0", "extend: the worshippers' is not the primary, also when it is the smaller one");
    check({kProjector, kLaptop}, false, "wall 1024x768@1366,0 desk 1366x768@0,0", "the order of the list does not matter");
    check({kLaptop, kProjector}, true, "wall 1366x768@0,0 desk 1024x768@1366,0", "swapped");
    const Screen first{"projector", {0, 0, 1024, 768}, true}, panel{"panel", {1024, 0, 1366, 768}, false, true};
    check({first, panel}, false, "wall 1024x768@0,0 desk 1366x768@1024,0", "the projector is Windows' primary: the laptop's own panel is the operator's all the same");
    check({first, panel}, true, "wall 1366x768@1024,0 desk 1024x768@0,0", "... and swapped by hand");
    check({first, panel, kTelevision}, false, "wall 1920x1080@-1920,0 desk 1366x768@1024,0", "... and of the others the largest is the worshippers'");
    check({kLaptop, kProjector, kTelevision}, false, "wall 1920x1080@-1920,0 desk 1366x768@0,0", "several: the largest");
    check({kLaptop, kTelevision, kProjector}, true, "wall 1366x768@0,0 desk 1920x1080@-1920,0", "several, swapped: the largest is the operator's");
    check({kLaptop, kTelevision, {"copy", kTelevision.geometry, false}}, false, "wall 1920x1080@-1920,0 desk 1366x768@0,0", "a duplicated second screen counts once");
    const Screen left{"left", {-1024, 0, 1024, 768}, false};
    check({kLaptop, kProjector, left}, false, "wall 1024x768@-1024,0 desk 1366x768@0,0", "two of one size: the left one ...");
    check({left, kLaptop, kProjector}, false, "wall 1024x768@-1024,0 desk 1366x768@0,0", "... whatever the order");
    check({{"a", {0, 0, 800, 600}, false}, kProjector}, false, "wall 1024x768@1366,0 desk 800x600@0,0", "nobody says primary: the first one is");
    check({kLaptop, {"off", {1366, 0, 0, 0}, false}}, false, single, "a screen without a size is none");
    check({}, false, "wall 0x0@0,0 desk none", "no screen at all");
}

void settleCases() {
    const Arrangement one = arrange({kLaptop}, false), two = arrange({kLaptop, kProjector}, false);
    const Arrangement other = arrange({kLaptop, kTelevision}, false);
    const auto said = [](const std::optional<Arrangement>& a) { return a ? text(*a) : std::string("nothing"); };
    {
        Settling s;
        same(std::to_string(s.waitMs(0)), "-1", "nothing is waited for");
        same(said(s.settled(one, two, 0)), "nothing", "a change nobody noted is no change");
        same(std::to_string(s.noted(one, two, 1000).value_or(-1)), "2000", "plugged in: two seconds");
        same(said(s.settled(one, two, 2999)), "nothing", "not before they are over");
        same(std::to_string(s.waitMs(2999)), "1", "a millisecond is left");
        same(said(s.settled(one, two, 3000)), text(two), "then the two windows");
        same(said(s.settled(two, two, 9000)), "nothing", "said once");
    }
    {
        Settling s;
        s.noted(one, two, 0);
        s.noted(one, two, 1500);
        same(said(s.settled(one, two, 2000)), "nothing", "a second word of Windows starts the wait anew");
        same(said(s.settled(one, two, 3500)), text(two), "... from that word");
    }
    {
        Settling s;
        s.noted(one, two, 0);
        same(std::to_string(s.noted(one, one, 500).value_or(-1)), "-1", "unplugged again within the wait");
        same(said(s.settled(one, one, 5000)), "nothing", "nothing moves");
    }
    {
        Settling s;
        s.noted(one, two, 0);
        same(said(s.settled(one, other, 2000)), "nothing", "another size at the end of the wait: it waits for that one");
        same(std::to_string(s.waitMs(2000)), "2000", "... two seconds");
        same(said(s.settled(one, other, 4000)), text(other), "... and goes there");
    }
    {
        Settling s;
        s.noted(two, one, 0);
        same(said(s.settled(two, two, 2000)), "nothing", "the projector is back before the end: nothing moves");
        same(std::to_string(s.waitMs(2000)), "-1", "and nothing is waited for");
    }
}

}  // namespace

int main() {
    arrangeCases();
    settleCases();
    std::cout << "test_app_screens: " << checks << " checks, " << failures << " failed\n";
    return failures == 0 ? 0 : 1;
}
