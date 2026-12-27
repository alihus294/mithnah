// D2: an error toast stays long enough to be read, or until it is tapped. The catalogue's longest title plus hint is about thirty words;
// the old fixed 8 s took the message off the wall before an elderly reader had finished it. The time is now a function of the words.
// D3: the toast says who to call: the registered support contact, or where to register one.
#include <QtTest>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QWidget>

#include <algorithm>

#include "errors/catalogue.h"
#include "fonts/font_set.h"
#include "shell/error_presenter.h"
#include "storage/file_ops.h"
#include "shell/strings_ar.h"
#include "shell/toast_host.h"
#include "text/arabic_digits.h"
#include "text/text_layout.h"
#include "text/text_style.h"
#include "theme/theme_controller.h"

using namespace mithnah;
using namespace mithnah::shell;

namespace {
/// `n` Arabic words separated by single spaces.
QString words(int n) {
    QStringList l;
    for (int i = 0; i < n; ++i) l << QStringLiteral("كلمة");
    return l.join(QLatin1Char(' '));
}
}  // namespace

class TestAppErrorToast : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }

    void wordsAreCountedBySpaces() {
        QCOMPARE(ErrorPresenter::wordCount(QString()), 0);
        QCOMPARE(ErrorPresenter::wordCount(QStringLiteral("   ")), 0);
        QCOMPARE(ErrorPresenter::wordCount(QStringLiteral("كلمة")), 1);
        QCOMPARE(ErrorPresenter::wordCount(QStringLiteral("  تعذّر   حفظ  الإعدادات ")), 3);
        QCOMPARE(ErrorPresenter::wordCount(QStringLiteral("a\tb\nc d")), 4);
    }

    void theReadingTimeFollowsTheWordsBetweenAFloorAndACeiling() {
        // nothing to read: the floor, never a blink
        QCOMPARE(ErrorPresenter::readingTimeMs(QString(), QString(), QString()), ErrorPresenter::kReadMinMs);
        // a short message: still the floor
        QCOMPARE(ErrorPresenter::readingTimeMs(QStringLiteral("تعذّر الحفظ"), QString(), QString()), ErrorPresenter::kReadMinMs);
        // 29 words (the audit's longest title plus hint): well over the old 8 s, and each extra word adds time
        const QString w29 = words(29);
        const int t29 = ErrorPresenter::readingTimeMs(w29, QString(), QString());
        QCOMPARE(t29, ErrorPresenter::kReadBaseMs + 29 * ErrorPresenter::kReadPerWordMs);
        QVERIFY(t29 >= 20000);
        QVERIFY(ErrorPresenter::readingTimeMs(w29 + QStringLiteral(" كلمة"), QString(), QString()) > t29);
        // the title, the hint and the support line all count
        QCOMPARE(ErrorPresenter::readingTimeMs(w29, w29, w29), ErrorPresenter::kReadMaxMs);   // 87 words: capped
        const QString w3 = QStringLiteral("a b c");
        QCOMPARE(ErrorPresenter::readingTimeMs(w3, w3, QString()), ErrorPresenter::kReadMinMs);
        const QString w10 = QStringLiteral("a b c d e f g h i j");
        QCOMPARE(ErrorPresenter::readingTimeMs(w10, w10, w10), ErrorPresenter::kReadBaseMs + 30 * ErrorPresenter::kReadPerWordMs);
    }

    /// UX-C12 (ruling 539): the phone page reads an error for as long as the wall does. Both read the same numbers and rows from
    /// remote/protocol/vectors.json (section errorToast), so neither can change the rule alone.
    void thePhoneFollowsTheSameRuleByTheSharedVectors() {
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/vectors.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject section = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("errorToast")).toObject();
        QCOMPARE(ErrorPresenter::kReadBaseMs, section.value(QStringLiteral("baseMs")).toInt());
        QCOMPARE(ErrorPresenter::kReadPerWordMs, section.value(QStringLiteral("perWordMs")).toInt());
        QCOMPARE(ErrorPresenter::kReadMinMs, section.value(QStringLiteral("minMs")).toInt());
        QCOMPARE(ErrorPresenter::kReadMaxMs, section.value(QStringLiteral("maxMs")).toInt());
        const QJsonArray rows = section.value(QStringLiteral("rows")).toArray();
        QVERIFY(rows.size() >= 5);
        for (const QJsonValue& v : rows) {
            const QJsonObject row = v.toObject();
            const int n = row.value(QStringLiteral("words")).toInt();
            QCOMPARE(ErrorPresenter::readingTimeMs(n == 0 ? QString() : words(n), QString(), QString()), row.value(QStringLiteral("ms")).toInt());
        }
    }

    void everyCatalogueErrorStaysLongerThanTheOldEightSecondsAndIsBounded() {
        int longest = 0;
        int checked = 0;
        for (const errors::Entry& e : errors::allEntries()) {
            const ToastSpec s = ErrorPresenter::specFor(e.code, -1, QString());
            QVERIFY2(s.durationMs >= ErrorPresenter::kReadMinMs, e.code.c_str());
            QVERIFY2(s.durationMs > 8000, e.code.c_str());
            QVERIFY2(s.durationMs <= ErrorPresenter::kReadMaxMs, e.code.c_str());
            QCOMPARE(s.durationMs, ErrorPresenter::readingTimeMs(s.title, s.hint, s.footer));
            // enough time for the whole text at the pace the rule states
            const int words = ErrorPresenter::wordCount(s.title) + ErrorPresenter::wordCount(s.hint) + ErrorPresenter::wordCount(s.footer);
            QVERIFY2(s.durationMs >= std::min(ErrorPresenter::kReadMaxMs, ErrorPresenter::kReadBaseMs + words * ErrorPresenter::kReadPerWordMs), e.code.c_str());
            longest = std::max(longest, s.durationMs);
            ++checked;
        }
        QVERIFY(checked > 10);
        QVERIFY2(longest > ErrorPresenter::kReadMinMs, "the long messages get more than the floor");
        // an unknown code is a friendly toast too, and gets the same rule
        QVERIFY(ErrorPresenter::specFor("nope.unknown", -1, QString()).durationMs >= ErrorPresenter::kReadMinMs);
        // an explicit duration is still honoured (0 = until tapped)
        QCOMPARE(ErrorPresenter::specFor("nope.unknown", 1234, QString()).durationMs, 1234);
        QCOMPARE(ErrorPresenter::specFor("nope.unknown", 0, QString()).durationMs, 0);
    }

    /// D3: the footer names the support contact (digits in the wall's script, inside an LTR isolate), next to the support code; with none
    /// registered (the default) it says where to register one instead, so the toast never says "contact support" without saying who.
    void theFooterSaysWhoToCall() {
        const QString contact = QStringLiteral("0770 123 4567");
        const ToastSpec with = ErrorPresenter::specFor("security.pin_wrong", -1, contact);
        QVERIFY2(with.footer.contains(text::contactText(contact)), qPrintable(with.footer));
        // three groups with spaces: each group forced left to right, none swapped (the old isolate alone drew "4567 123 0770")
        QVERIFY2(with.footer.contains(QStringLiteral("\u202d٠٧٧٠ ١٢٣ ٤٥٦٧\u202c")), qPrintable(with.footer));
        QCOMPARE(with.footer.count(QChar(0x2066)), 1);   // the support code's isolate is the only one: the contact has none (ruling 630)
        QVERIFY(with.footer.contains(strings::supportContactLine(contact)));
        QVERIFY(!with.footer.contains(strings::supportContactAskInstaller()));
        // the support code is still there, in the Latin isolate it always had
        const errors::ErrorInfo info = errors::describe("security.pin_wrong");
        QVERIFY(with.footer.contains(strings::supportCodeLabel()));
        QVERIFY(with.footer.contains(text::ltrIsolate(errors::supportNumberText(info.supportNumber))));
        // none registered: the default, and a contact of blanks
        for (const QString& none : {QString(), QStringLiteral("   ")}) {
            const ToastSpec spec = ErrorPresenter::specFor("security.pin_wrong", -1, none);
            QVERIFY(spec.footer.contains(strings::supportContactAskInstaller()));   // ruling 559: whom to call (ruling 631: the only sentence)
            QVERIFY(!spec.footer.contains(strings::supportContactLine(QString())));
            QVERIFY(spec.footer.contains(text::ltrIsolate(errors::supportNumberText(info.supportNumber))));
        }
        // the contact is the second line of the footer, under the support code
        const QStringList lines = with.footer.split(QLatin1Char('\n'));
        QCOMPARE(lines.size(), 2);
        QVERIFY(lines[0].contains(strings::supportCodeLabel()));
        QCOMPARE(lines[1], strings::supportContactLine(contact));
        const QStringList noneLines = ErrorPresenter::specFor("security.pin_wrong", -1, QString()).footer.split(QLatin1Char('\n'));
        QCOMPARE(noneLines.size(), 2);
        QCOMPARE(noneLines[1], strings::supportContactAskInstaller());   // ruling 559
        // the title and the hint are the catalogue's, untouched
        QCOMPARE(with.title, info.title);
        QCOMPARE(with.hint, info.hint);
        // the reading time still follows the words (D2) and stays within its bounds
        QCOMPARE(with.durationMs, ErrorPresenter::readingTimeMs(with.title, with.hint, with.footer));
        QVERIFY(with.durationMs >= ErrorPresenter::kReadMinMs && with.durationMs <= ErrorPresenter::kReadMaxMs);
    }

    /// Rulings 631, 651: the wrong-PIN hint names no one, and the contact line follows EVERY hint: with a contact written the line with the number,
    /// whatever the hint says; with none, «اتصل بمن ثبّت الجهاز.». Ruling 838: no hint says «تواصل مع الدعم» itself any more (content.pack_io, storage.corrupt, ...
    /// end where the advice ends); the line that follows is the one place that names whom to call and carries the number. update.wrong_base still names the
    /// support, as the one who gives the new file.
    void theContactLineFollowsEveryHint() {
        QCOMPARE(errors::describe("security.pin_wrong").hint, QStringLiteral("تأكّد من الرقم السري وحاول مرة أخرى."));
        const QString contact = QStringLiteral("0770 123 4567");
        for (const QString& code : {QStringLiteral("content.pack_io"), QStringLiteral("storage.corrupt"), QStringLiteral("update.wrong_base")}) {
            const std::string c = code.toStdString();
            QVERIFY2(errors::describe(c).hint.contains(QStringLiteral("الدعم")) == (c == "update.wrong_base"), c.c_str());   // only the one that asks for a file
            QVERIFY2(!errors::describe(c).hint.contains(QStringLiteral("تواصل")), c.c_str());
            QVERIFY2(ErrorPresenter::specFor(c, -1, contact).footer.contains(strings::supportContactLine(contact)), c.c_str());   // the number is on screen
            QVERIFY2(ErrorPresenter::specFor(c, -1, QString()).footer.contains(strings::supportContactAskInstaller()), c.c_str());   // none: the installer's line
        }
        for (const QString& c : {QString(), contact}) {
            for (const errors::Entry& e : errors::allEntries()) {
                if (e.code == storage::kErrTransient) {   // it mends itself: no support lines, in the toast as in the panels (one rule, ErrorPresenter::supportFooter)
                    QVERIFY(ErrorPresenter::specFor(e.code, -1, c).footer.isEmpty());
                    QVERIFY(!ErrorPresenter::panelText(e.code, ErrorPresenter::Help::CallSupport, c).contains(strings::supportCodeLabel()));
                    continue;
                }
                const QStringList lines = ErrorPresenter::specFor(e.code, -1, c).footer.split(QLatin1Char('\n'));
                QVERIFY2(lines[0].contains(strings::supportCodeLabel()), e.code.c_str());
                if (c.isEmpty() && e.needsNoAction) {   // ruling 753: «call» does not stand under «nothing to do»
                    QCOMPARE(lines.size(), 1);
                    continue;
                }
                QCOMPARE(lines.size(), 2);   // the support code, then who to call
                QCOMPARE(lines[1], c.isEmpty() ? strings::supportContactAskInstaller() : strings::supportContactLine(c));
            }
        }
        // the nine that need no action: no «اتصل» line without a contact, the line with the number with one; pin_locked and pin_wrong keep the installer's line
        for (const char* code : {"update.not_newer", "update.bad_feed", "update.no_package", "update.url_refused", "update.http_status", "update.download_mismatch",
                                 "update.bad_version", "update.cancelled", "security.pin_check_busy"}) {
            QVERIFY2(!ErrorPresenter::specFor(code, -1, QString()).footer.contains(strings::supportContactAskInstaller()), code);
            QVERIFY2(ErrorPresenter::specFor(code, -1, contact).footer.contains(strings::supportContactLine(contact)), code);
        }
        for (const char* code : {"security.pin_wrong", "security.pin_locked"})
            QVERIFY2(ErrorPresenter::specFor(code, -1, QString()).footer.contains(strings::supportContactAskInstaller()), code);
    }

    /// Rulings 559, 651: every toast has the contact line (the none-case «اتصل بمن ثبّت الجهاز.»). Every catalogue error, at every text size, at the smallest window
    /// (1280x720), still sits wholly inside the window.
    void theNoneToastFitsTheWindowAtEveryTextSize() {
        for (const QString& size : {QStringLiteral("normal"), QStringLiteral("large"), QStringLiteral("x-large")}) {
            theme::ThemeController theme;
            theme.setTextSize(size);
            QWidget parent;
            parent.resize(1280, 720);
            parent.show();
            ToastHost host(&theme, &parent);
            ErrorPresenter presenter(&host);
            for (const errors::Entry& e : errors::allEntries()) {
                presenter.show(e.code, QString());
                QVERIFY(host.current() != nullptr);
                QVERIFY2(parent.rect().contains(host.geometry()),
                         qPrintable(size + QLatin1Char(' ') + QString::fromStdString(e.code) + QStringLiteral(": toast ") + QString::number(host.geometry().top()) + QLatin1Char('+') + QString::number(host.geometry().height())));
                host.dismissCurrent();
            }
        }
    }

    /// Finding 25: whom to call is the large line of the message (48), and steps down only where a long contact would make the message cover more than
    /// two thirds of the window: with an ordinary number no error of the catalogue is taller, at the largest text either.
    void theContactLineIsTheLargeLine() {
        theme::ThemeController theme;
        theme.setTextSize(QStringLiteral("normal"));
        QWidget parent;
        parent.resize(1366, 768);
        parent.show();
        ToastHost host(&theme, &parent);
        ErrorPresenter presenter(&host);
        presenter.show(std::string("security.pin_wrong"), QStringLiteral("0770 123 4567"));
        QCOMPARE(host.contactDesign(), 48.0);
        QVERIFY(host.contactDesign() > theme::type::kBody);   // above the title
        host.dismissCurrent();
        theme.setTextSize(QStringLiteral("x-large"));
        parent.resize(1280, 720);
        for (const errors::Entry& e : errors::allEntries()) {
            presenter.show(e.code, QStringLiteral("0770 123 4567"));
            QVERIFY2(host.contactDesign() == 48.0, e.code.c_str());
            host.dismissCurrent();
        }
        presenter.show(std::string("security.pin_wrong"), words(40));   // 40 words, 199 characters
        QVERIFY(host.contactDesign() < 48.0);
        QVERIFY(parent.rect().contains(host.geometry()));
    }

    /// UX-D1: an error inside a panel says the catalogue's title, then its hint, then (only where the person cannot mend it) the toast's own footer: the support
    /// code and whom to call, which are one function with the toast's, so that the two cannot drift.
    void aPanelSaysTheTitleThenTheHintAndTheFooterOnlyWhereHelpIsCalled() {
        const QString contact = QStringLiteral("0770 123 4567");
        for (const errors::Entry& e : errors::allEntries()) {
            const QString what = QString::fromStdString(e.code);
            const QString mend = ErrorPresenter::panelText(e.code, ErrorPresenter::Help::OnTheSpot, contact);
            QCOMPARE(mend, e.title + QLatin1Char('\n') + e.hint);   // the hint is on the screen, whatever the entry, and nothing else
            QVERIFY2(!e.hint.isEmpty(), qPrintable(what));
            const QString call = ErrorPresenter::panelText(e.code, ErrorPresenter::Help::CallSupport, contact);
            const QString footer = ErrorPresenter::specFor(e.code, -1, contact).footer;
            QCOMPARE(footer.isEmpty(), e.code == storage::kErrTransient);   // the one entry that mends itself has none, in the toast as in the panel
            QCOMPARE(call, footer.isEmpty() ? mend : mend + QLatin1Char('\n') + footer);   // the very footer the toast ends with
            QCOMPARE(ErrorPresenter::supportFooter(e.code, contact), ErrorPresenter::specFor(e.code, -1, contact).footer);
            QCOMPARE(ErrorPresenter::supportFooter(e.code, QString()), ErrorPresenter::specFor(e.code, -1, QString()).footer);
            const bool calls = e.code != storage::kErrTransient;
            QVERIFY2(call.contains(strings::supportCodeLabel()) == calls && call.contains(strings::supportContactLine(contact)) == calls, qPrintable(what));
        }
        // a clause after the title (the attempts left) goes before the hint, joined by the dash of the other screens
        const QString left = ErrorPresenter::panelText("security.pin_wrong", ErrorPresenter::Help::OnTheSpot, QString(), strings::wrongPinAttemptsLeft(3));
        const errors::ErrorInfo wrong = errors::describe("security.pin_wrong");
        QCOMPARE(left, wrong.title + QStringLiteral(" — ") + strings::wrongPinAttemptsLeft(3) + QLatin1Char('\n') + wrong.hint);
        // the none-case of the contact, and the one case with no line at all (ruling 753): no «اتصل» under «لا تحتاج إلى فعل شيء»
        QVERIFY(ErrorPresenter::contactLine(QString(), false) == strings::supportContactAskInstaller());
        QVERIFY(ErrorPresenter::contactLine(QStringLiteral("  "), true).isEmpty());
        QVERIFY(ErrorPresenter::contactLine(contact, true) == strings::supportContactLine(contact));
        QVERIFY(!ErrorPresenter::panelText("update.bad_feed", ErrorPresenter::Help::CallSupport, QString()).contains(strings::supportContactAskInstaller()));
        // an unknown code is the generic message, with its hint too
        QCOMPARE(ErrorPresenter::panelText("nope.unknown", ErrorPresenter::Help::OnTheSpot, QString()), errors::describe("unknown").title + QLatin1Char('\n') + errors::describe("unknown").hint);
    }

    /// Row 30 of 1.0.4: the paragraphs a panel lets give way under a keypad (ErrorPresenter::panelTextGivingWay) rest on this shape of panelText: the title is
    /// the first paragraph, the line of whom to call the last one wherever there is one, and no paragraph holds a line break of its own. Passes before row 30's change:
    /// it pins what the change relies on.
    void aPanelTextEndsWithTheLineOfWhomToCall() {
        for (const QString& contact : {QString(), QStringLiteral("055 123 4567")}) {
            for (const errors::Entry& e : errors::allEntries()) {
                const QString what = QString::fromStdString(e.code) + QStringLiteral(" '") + contact + QLatin1Char('\'');
                const QString call = ErrorPresenter::panelText(e.code, ErrorPresenter::Help::CallSupport, contact);
                const QStringList parts = call.split(QLatin1Char('\n'));
                QVERIFY2(parts.first() == e.title && !e.title.contains(QLatin1Char('\n')) && !e.hint.contains(QLatin1Char('\n')), qPrintable(what));
                const QString line = ErrorPresenter::contactLine(contact, e.needsNoAction);
                QVERIFY2(!line.contains(QLatin1Char('\n')), qPrintable(what));
                if (e.code != storage::kErrTransient && !line.isEmpty()) QVERIFY2(parts.last() == line, qPrintable(what));
            }
        }
    }

    /// Row 30 of 1.0.4: panelTextGivingWay and panelParagraphsAfterTitle on their own: the title stays, the paragraphs after it go from the second on, the last one
    /// goes last, and `dropped` at or below 0 is the whole text, at or past the count the title alone.
    void aPanelTextGivesWayFromTheSecondParagraph() {
        const QString t1 = QStringLiteral("t"), t2 = QStringLiteral("t\nh"), t3 = QStringLiteral("t\nh\nc"), t4 = QStringLiteral("t\nh\nc\nl");
        QCOMPARE(ErrorPresenter::panelParagraphsAfterTitle(QString()), 0);
        QCOMPARE(ErrorPresenter::panelParagraphsAfterTitle(t1), 0);
        QCOMPARE(ErrorPresenter::panelParagraphsAfterTitle(t2), 1);
        QCOMPARE(ErrorPresenter::panelParagraphsAfterTitle(t3), 2);
        QCOMPARE(ErrorPresenter::panelParagraphsAfterTitle(t4), 3);
        for (const int dropped : {-1, 0, 1, 2, 5}) {
            QCOMPARE(ErrorPresenter::panelTextGivingWay(QString(), dropped), QString());
            QCOMPARE(ErrorPresenter::panelTextGivingWay(t1, dropped), t1);
        }
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t2, -1), t2);
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t2, 0), t2);
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t2, 1), t1);
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t2, 2), t1);
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t3, -1), t3);
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t3, 0), t3);
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t3, 1), QStringLiteral("t\nc"));
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t3, 2), t1);
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t3, 3), t1);
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t4, -1), t4);
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t4, 0), t4);
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t4, 1), QStringLiteral("t\nc\nl"));
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t4, 2), QStringLiteral("t\nl"));
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t4, 3), t1);
        QCOMPARE(ErrorPresenter::panelTextGivingWay(t4, 9), t1);
    }

    /// Every panel text, at its longest (title, hint, support code, whom to call), is drawn with glyphs the UI font has.
    void thePanelTextsHaveTheirGlyphs() {
        for (const errors::Entry& e : errors::allEntries())
            QCOMPARE(text::layoutText(ErrorPresenter::panelText(e.code, ErrorPresenter::Help::CallSupport, QStringLiteral("0770123456")), text::uiStyle(30), 2000).stats().missing, 0);
    }

    /// The contact line is drawn with glyphs the UI font has (an arrow had none), in both variants.
    void theContactLinesHaveTheirGlyphs() {
        for (const QString& s : {strings::supportContactLine(QStringLiteral("0770123456")), strings::supportContactAskInstaller()})
            QCOMPARE(text::layoutText(s, text::uiStyle(30), 2000).stats().missing, 0);
    }

    /// The wall shows the contact's digits in the wall's script: line 2 has an Arabic-Indic digit (U+0660..U+0669) and no ASCII digit; a contact
    /// with blanks around it is trimmed.
    void theContactLineUsesTheWallsDigits() {
        for (const QString& contact : {QStringLiteral("0770123456"), QStringLiteral(" 0770 ")}) {
            const ToastSpec spec = ErrorPresenter::specFor("security.pin_wrong", -1, contact);
            const QStringList lines = spec.footer.split(QLatin1Char('\n'));
            QCOMPARE(lines.size(), 2);
            bool indic = false, ascii = false;
            for (const QChar c : lines[1]) {
                if (c.unicode() >= 0x0660 && c.unicode() <= 0x0669) indic = true;
                if (c.unicode() >= '0' && c.unicode() <= '9') ascii = true;
            }
            QVERIFY2(indic, qPrintable(lines[1]));
            QVERIFY2(!ascii, qPrintable(lines[1]));
        }
        // " 0770 " is trimmed: the same line as "0770"
        QCOMPARE(ErrorPresenter::specFor("security.pin_wrong", -1, QStringLiteral(" 0770 ")).footer, ErrorPresenter::specFor("security.pin_wrong", -1, QStringLiteral("0770")).footer);
    }

    /// Ruling 414: the contact is a parameter of every call, not state of the presenter. Each call names the contact it is given: set, changed,
    /// cleared, and the call without one says "none registered".
    void theContactIsPassedPerCall() {
        theme::ThemeController theme;
        QWidget parent;
        parent.resize(1366, 768);
        parent.show();
        ToastHost host(&theme, &parent);
        ErrorPresenter presenter(&host);
        presenter.show(std::string("security.pin_wrong"), QString());
        QVERIFY(host.current() != nullptr);
        QVERIFY(host.current()->footer.contains(strings::supportContactAskInstaller()));
        host.dismissCurrent();
        presenter.show(std::string("security.pin_wrong"), QStringLiteral("المكتب 0500"));
        QVERIFY(host.current()->footer.contains(strings::supportContactLine(QStringLiteral("المكتب 0500"))));
        QVERIFY(!host.current()->footer.contains(strings::supportContactAskInstaller()));
        host.dismissCurrent();
        presenter.show(std::string("security.pin_wrong"), QStringLiteral("0555"));   // changed
        QVERIFY(host.current()->footer.contains(strings::supportContactLine(QStringLiteral("0555"))));
        QVERIFY(!host.current()->footer.contains(QStringLiteral("0500")));
        host.dismissCurrent();
        presenter.show(common::Error{"security.pin_wrong", {}}, QStringLiteral("0777"));   // the Error overload passes it too
        QVERIFY(host.current()->footer.contains(strings::supportContactLine(QStringLiteral("0777"))));
        host.dismissCurrent();
        presenter.show(std::string("security.pin_wrong"), QString());   // cleared: back to "none registered"
        QVERIFY(host.current()->footer.contains(strings::supportContactAskInstaller()));
        QVERIFY(!host.current()->footer.contains(QStringLiteral("0777")));
    }

    /// On the wall: an error posted to the real toast host is still on screen well past 8 s (remainingMs is the clock the host runs on),
    /// and one tap takes it away at once.
    void theHostKeepsTheErrorPastEightSecondsUntilTapped() {
        theme::ThemeController theme;
        QWidget parent;
        parent.resize(1366, 768);
        parent.show();
        ToastHost host(&theme, &parent);
        const errors::Entry* longestEntry = nullptr;
        int mostWords = -1;
        for (const errors::Entry& e : errors::allEntries()) {
            const ToastSpec s = ErrorPresenter::specFor(e.code, -1, QString());
            const int w = ErrorPresenter::wordCount(s.title) + ErrorPresenter::wordCount(s.hint);
            if (w > mostWords) {
                mostWords = w;
                longestEntry = &e;
            }
        }
        QVERIFY(longestEntry != nullptr);
        ErrorPresenter presenter(&host);
        presenter.show(longestEntry->code, QString());
        QVERIFY(host.isShowing());
        QVERIFY2(host.remainingMs() > 8000, qPrintable(QString::number(host.remainingMs())));
        QVERIFY(host.remainingMs() <= ErrorPresenter::kReadMaxMs);
        QTest::qWait(300);   // some real time passes; it is still there
        QVERIFY(host.isShowing());
        QVERIFY(host.remainingMs() > 8000);
        QTest::mouseClick(&host, Qt::LeftButton, Qt::NoModifier, QPoint(host.width() / 2, host.height() / 2));
        QVERIFY(!host.isShowing());
    }
};

QTEST_MAIN(TestAppErrorToast)
#include "test_app_error_toast.moc"
