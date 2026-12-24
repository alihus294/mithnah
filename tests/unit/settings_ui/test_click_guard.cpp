// The one click guard (settings/click_guard.h): every screen's options through the same presses. The screens' own tests press the real buttons.
#include <QtTest>

#include <string>
#include <vector>

#include "settings/click_guard.h"

using namespace mithnah::settings;
using C = ClickGuard::Counts;
using S = ClickGuard::SafeAnswer;
using R = ClickGuard::Refusal;

namespace {

enum Act { Paint, Hold, Renew, Yes, No };   // Yes: a press on the answer that saves; No: on the one that saves nothing
struct Step {
    int atMs;
    Act act;
    bool refused = false;
};
struct Case {
    const char* name;
    ClickGuard::Options options;
    std::vector<Step> steps;
};

const ClickGuard::Options kFlow{C::FromPaint, S::Waits, R::StartsAgain};             // time_set_flow, location_overlay
const ClickGuard::Options kList{C::FromPaint, S::Waits, R::ChangesNothing};          // dialogs (ListDialog)
const ClickGuard::Options kTab{C::FromHold, S::Waits, R::StartsAgain};               // settings_overlay, the time answers
const ClickGuard::Options kSteps{C::FromHold, S::Waits, R::ChangesNothing};          // settings_overlay, the steps after «لا»
const ClickGuard::Options kPanel{C::FromOpening, S::WaitsAfterHold, R::StartsAgain}; // time_confirm
const ClickGuard::Options kPlace{C::FromOpening, S::Free, R::StartsAgain};           // confirm_overlay
const ClickGuard::Options kUsb{C::FromOpening, S::Free, R::ChangesNothing};          // usb_prompt

const std::vector<Case> kCases = {
    // before the first paint, however late it comes
    {"flow: before paint", kFlow, {{5000, Yes, true}, {5000, No, true}, {6000, Paint}, {6999, No, true}, {7000, No, false}, {7000, Yes, false}}},
    {"flow: a hold before paint does not start the second", kFlow, {{0, Hold}, {3000, No, true}, {3000, Paint}, {3999, No, true}, {4000, No, false}}},
    {"flow: a second paint counts nothing", kFlow, {{0, Paint}, {900, Paint}, {1000, Yes, false}}},
    {"flow: other content waits for its own paint", kFlow, {{0, Paint}, {1000, Yes, false}, {1100, Renew}, {9000, Yes, true}, {9000, Paint}, {9999, Yes, true}, {10999, Yes, false}}},
    {"list: before paint", kList, {{5000, Yes, true}, {5000, Paint}, {5999, Yes, true}, {6000, Yes, false}}},
    // inside the guard, counted from the opening or from a hold
    {"tab: nothing waits before the first hold", kTab, {{0, Yes, false}, {10, Hold}, {1009, Yes, true}}},
    {"steps: nothing waits before the first hold", kSteps, {{0, Yes, false}, {10, Hold}, {1009, Yes, true}, {1010, Yes, false}}},
    {"panel: a hold counts again", kPanel, {{999, Yes, true}, {2000, Yes, false}, {2500, Hold}, {3499, Yes, true}, {4499, Yes, false}}},
    {"place: a hold counts again", kPlace, {{1000, Yes, false}, {1500, Hold}, {2499, Yes, true}, {3499, Yes, false}}},
    {"usb: a hold counts again", kUsb, {{1000, Yes, false}, {1500, Hold}, {2499, Yes, true}, {2500, Yes, false}}},
    // a refused «نعم», a press 200 ms later, then one quiet second (ruling 890)
    {"flow: refusal", kFlow, {{0, Paint}, {900, Yes, true}, {1100, Yes, true}, {2099, Yes, true}, {3099, Yes, false}}},
    {"tab: refusal", kTab, {{0, Hold}, {900, Yes, true}, {1100, Yes, true}, {2100, Yes, false}}},
    {"panel: refusal", kPanel, {{900, Yes, true}, {1100, Yes, true}, {2100, Yes, false}}},
    {"place: refusal", kPlace, {{900, Yes, true}, {1100, Yes, true}, {2100, Yes, false}}},
    {"list: refusal starts nothing again", kList, {{0, Paint}, {900, Yes, true}, {1100, Yes, false}}},
    {"usb: refusal starts nothing again", kUsb, {{900, Yes, true}, {1100, Yes, false}}},
    // «لا» after a refused «نعم»: only the second itself holds it, never the refusal
    {"flow: no after a refused yes", kFlow, {{0, Paint}, {900, Yes, true}, {950, No, true}, {1100, No, false}, {1100, Yes, true}}},
    {"panel: no after a refused yes", kPanel, {{900, Yes, true}, {950, No, false}}},
    {"panel: no waits after a hold", kPanel, {{500, Hold}, {900, Yes, true}, {1499, No, true}, {1500, No, false}, {1500, Yes, true}}},
    {"place: no after a refused yes", kPlace, {{900, Yes, true}, {901, No, false}, {1000, Hold}, {1001, No, false}}},
    {"usb: no after a refused yes", kUsb, {{900, Yes, true}, {901, No, false}, {1000, Hold}, {1001, No, false}}},
};

}  // namespace

class TestClickGuard : public QObject {
    Q_OBJECT

private slots:
    void everyScreensOptions() {
        for (const Case& c : kCases) {
            std::int64_t now = 0;
            ClickGuard g(c.options, [&now] { return now; });
            for (const Step& s : c.steps) {
                now = s.atMs;
                if (s.act == Paint) g.painted();
                else if (s.act == Hold) g.hold();
                else if (s.act == Renew) g.renew();
                else QVERIFY2(g.refused(s.act == Yes) == s.refused, (std::string(c.name) + ", at " + std::to_string(s.atMs)).c_str());
            }
        }
    }

    void theSharedClockIsUsedUnlessItHasItsOwn() {
        std::int64_t shared = 0, own = 0;
        guard::setClock([&shared] { return shared; });
        ClickGuard g(kUsb);
        shared = kClickGuardMs - 1;
        const bool before = g.held();
        shared = kClickGuardMs;
        const bool after = g.held();
        g.setClock([&own] { return own; });   // counts from now again
        const bool again = g.held();
        guard::setClock({});
        QVERIFY(before);
        QVERIFY(!after);
        QVERIFY(again);
    }
};

QTEST_APPLESS_MAIN(TestClickGuard)
#include "test_click_guard.moc"
