// D2: an error toast stays long enough to be read, or until it is tapped. The catalogue's longest title plus hint is about thirty words;
// the old fixed 8 s took the message off the wall before an elderly reader had finished it. The time is now a function of the words.
#include <QtTest>

#include <QWidget>

#include <algorithm>

#include "errors/catalogue.h"
#include "fonts/font_set.h"
#include "shell/error_presenter.h"
#include "shell/toast_host.h"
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

class TestWallErrorToast : public QObject {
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

    void everyCatalogueErrorStaysLongerThanTheOldEightSecondsAndIsBounded() {
        int longest = 0;
        int checked = 0;
        for (const errors::Entry& e : errors::allEntries()) {
            const ToastSpec s = ErrorPresenter::specFor(e.code);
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
        QVERIFY(ErrorPresenter::specFor("nope.unknown").durationMs >= ErrorPresenter::kReadMinMs);
        // an explicit duration is still honoured (0 = until tapped)
        QCOMPARE(ErrorPresenter::specFor("nope.unknown", 1234).durationMs, 1234);
        QCOMPARE(ErrorPresenter::specFor("nope.unknown", 0).durationMs, 0);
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
            const ToastSpec s = ErrorPresenter::specFor(e.code);
            const int w = ErrorPresenter::wordCount(s.title) + ErrorPresenter::wordCount(s.hint);
            if (w > mostWords) {
                mostWords = w;
                longestEntry = &e;
            }
        }
        QVERIFY(longestEntry != nullptr);
        ErrorPresenter presenter(&host);
        presenter.show(longestEntry->code);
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

QTEST_MAIN(TestWallErrorToast)
#include "test_wall_error_toast.moc"
