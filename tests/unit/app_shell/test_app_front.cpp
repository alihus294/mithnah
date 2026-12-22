// The order in which a restarted wall takes the front (shell/front.h): every path detaches, and no path leaves the wall topmost. Plain C++, no Qt, no QtTest.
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
    std::deque<bool> topmostResults;   // the results of setTopmost(), then true
    std::string order;

    Holder holder() override { return now; }
    bool holderAnswers() override {
        order += "answers ";
        return answers;
    }
    bool attach() override {
        order += "attach ";
        return attachWorks;
    }
    void detach() override { order += "detach "; }
    void ask() override {
        order += "ask ";
        if (given) now = Holder::Wall;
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
} kCases[] = {
    {"in front already", Holder::Wall, true, true, true, {}, "", "way=already"},
    {"nobody in front", Holder::Nobody, true, true, true, {}, "ask ", "way=direct"},
    {"nobody in front, refused", Holder::Nobody, true, true, false, {}, "ask top notop ", "way=raised obstacle=not_given"},
    {"another window in front", Holder::OtherThread, true, true, true, {}, "answers attach ask detach ", "way=attached"},
    {"refused though attached", Holder::OtherThread, true, true, false, {}, "answers attach ask detach top notop ", "way=raised obstacle=not_given"},
    {"it hangs: never attached", Holder::OtherThread, false, true, true, {}, "answers top notop ", "way=raised obstacle=no_answer"},
    {"it has higher rights", Holder::OtherThread, true, false, true, {}, "answers attach top notop ", "way=raised obstacle=attach_refused"},
    {"topmost not taken back at once", Holder::Nobody, true, true, false, {true, false, true}, "ask top notop notop ", "way=raised obstacle=not_given"},
    {"not even raised", Holder::Nobody, true, true, false, {false}, "ask top notop ", "way=failed obstacle=not_given"},
};

}  // namespace

int main() {
    for (const auto& c : kCases) {
        FakeCalls calls;
        calls.now = c.holder;
        calls.answers = c.answers;
        calls.attachWorks = c.attachWorks;
        calls.given = c.given;
        calls.topmostResults = c.topmostResults;
        const Report report = takeFrontOnce(calls);
        equal(calls.order, c.order, std::string(c.name) + ", the order");
        equal(logLine(report), std::string("event=wall.front ") + c.line, std::string(c.name) + ", the log line");
    }
    std::cout << "test_app_front: " << checks << " checks, " << failures << " failed\n";
    return failures == 0 ? 0 : 1;
}
