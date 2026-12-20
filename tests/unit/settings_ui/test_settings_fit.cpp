// M-G5 Phase 3, rulings 691 and 706: the question and its answers are in view at every window and text size, for a doubt about one time and about two. These are
// the heavy cells of the settings tests, in their own executable so that each has its own time limit (test_settings_ui keeps the rest).
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFontMetricsF>
#include <QRegularExpression>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSignalSpy>
#include <QFileInfo>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "config/diff.h"
#include "legacy_import/city_index.h"
#include "legacy_import/config_v3.h"
#include "legacy_import/errors.h"
#include "library/library_service.h"
#include "shell/secrets_status.h"
#include "shell/strings_ar.h"
#include "storage/memory_file_ops.h"
#include "time/time_source.h"
#include "time/zone.h"
#include "wall/wall_strings.h"
#include "fonts/font_set.h"
#include "settings/dialogs.h"
#include "settings/file_chooser.h"
#include "shell/place_text.h"
#include "settings/pin_flow.h"
#include "settings/pin_gate.h"
#include "settings/restore_marker.h"
#include "settings/time_confirm.h"
#include "settings/time_port.h"
#include "settings_fixture.h"
#include "settings/kit.h"
#include "text/arabic_digits.h"
#include "text/ink.h"
#include "text/text_layout.h"
#include "text/text_style.h"

#include "time_tab_support.h"

using testutil::SettingsFixture;

class TestSettingsFit : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(loadTestFonts()); }
    // the time of each cell and of each test function is printed (TIMING lines): the next run shows where it goes, even when a time limit stops it
    void init() { timing_.begin(); }
    void cleanup() { timing_.end(); }
    void cleanupTestCase() { timing_.print(); }

    // ---- ruling 691 (the assertions) and 706 (what yields, in order): the question and its answers in view when the tab opens -------------------------
    // Nine combinations (three window sizes, three text sizes), each with and without the zone warning on top, and with the zone-change question that carries the
    // line of the time before (the reviewer's M7). A failure prints every row (top and bottom against the viewport) and which of (a) (b) (c) were applied.
    // The assertions of 691 are not relaxed: where one is red the director has the numbers (706 e).

    // Doubt with ONE time: the question, the date and the time, both answers; at normal and large text the first step as well (not with the zone warning on
    // top: its step is first below the view, 706 c). The long note under the launcher is not required in view.
    void aDoubtWithOneTimeShowsTheQuestionTheTimeAndBothAnswersAtEveryWindowAndTextSize_data() { fitData(false); }
    void aDoubtWithOneTimeShowsTheQuestionTheTimeAndBothAnswersAtEveryWindowAndTextSize() {
        QFETCH(int, variantIndex);
        QFETCH(QSize, size);
        QFETCH(QByteArray, textSizeName);
        const FitVariant variant = static_cast<FitVariant>(variantIndex);
        const char* textSize = textSizeName.constData();
        {
            const QString where = fitWhere(variant, false, size, textSize);
            SettingsFixture f;
            f.startSettings();
            f.win().resize(size);
            f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
            FakePort port;
            port.reading = fitReading(variant, false, true);
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            s->grab();
            const QString report = fitReport(s, where);
            QVERIFY2(s->scrollOffset() == 0, qPrintable(report));
            QVERIFY2(s->focusedRowId() == QStringLiteral("time.no"), qPrintable(report));
            const QRect view = s->rowsViewport();
            const QRect q = s->rowRect(QStringLiteral("time.question")), clock = s->rowRect(QStringLiteral("time.clock")), no = s->rowRect(QStringLiteral("time.no")),
                        yes = s->rowRect(QStringLiteral("time.confirm"));
            QVERIFY2(!q.isEmpty() && !clock.isEmpty() && !no.isEmpty() && !yes.isEmpty(), qPrintable(report));
            QVERIFY2(no.top() == yes.top() && no.left() > yes.left() && !no.intersects(yes), qPrintable(report));   // one line, «no» at the right
            for (const QRect& r : {q, clock, no, yes}) QVERIFY2(view.contains(r), qPrintable(report + QStringLiteral(" -- a row of the question is not fully in view")));
            const QString mark = markProblem(s);
            QVERIFY2(mark.isEmpty(), qPrintable(report + QStringLiteral(" -- ") + mark));
            if (variant != FitVariant::ZoneWarning && QByteArray(textSize) != "x-large")
                QVERIFY2(view.contains(s->rowRect(QStringLiteral("time.fix"))), qPrintable(report + QStringLiteral(" -- the first step is not fully in view")));
            // every control is reachable at every size: focusing it brings it fully into view, whole and not over another row
            for (const char* id : {"time.no", "time.confirm", "time.open"}) {
                s->focusRow(QString::fromLatin1(id));
                s->grab();
                QVERIFY2(s->rowsViewport().contains(s->rowRect(QString::fromLatin1(id))), qPrintable(report + QStringLiteral(" -- cannot reach ") + QString::fromLatin1(id)));
            }
            s->activateRow(QStringLiteral("time.no"));   // «no» scrolls to the last line when it did not fit; the buttons stay reachable
            s->focusRow(QStringLiteral("time.no"));
            s->grab();
            QVERIFY2(s->rowsViewport().contains(s->rowRect(QStringLiteral("time.no"))), qPrintable(report));
        }
    }

    // Two times: the question with the date in its own line, both times with their labels, ALL THREE answers; «كلاهما خاطئ» keeps the default focus and the
    // opening on it does not scroll the question out. The two «is right» answers stand beside each other (the third below them, or in the same row when 706 b
    // applied). The assertion that all three answers are in view stays in even where it is red.
    void theTwoTimesAndAllThreeAnswersAreInViewAtEveryWindowAndTextSize_data() { fitData(true); }
    void theTwoTimesAndAllThreeAnswersAreInViewAtEveryWindowAndTextSize() {
        QFETCH(int, variantIndex);
        QFETCH(QSize, size);
        QFETCH(QByteArray, textSizeName);
        QFETCH(bool, sameDay);
        const FitVariant variant = static_cast<FitVariant>(variantIndex);
        const char* textSize = textSizeName.constData();
        {
            const QString where = fitWhere(variant, true, size, textSize) + (sameDay ? QStringLiteral(", one day") : QStringLiteral(", two days"));
            SettingsFixture f;
            f.startSettings();
            f.win().resize(size);
            f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
            FakePort port;
            port.reading = fitReading(variant, true, sameDay);
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            s->grab();
            const QString report = fitReport(s, where);
            // ruling 691: the tab opens at its top on «كلاهما خاطئ» and does not scroll to it, so the question stays in view
            QVERIFY2(s->scrollOffset() == 0, qPrintable(report));
            QVERIFY2(s->focusedRowId() == QStringLiteral("time.no"), qPrintable(report));
            const QRect view = s->rowsViewport();
            const QRect q = s->rowRect(QStringLiteral("time.question")), a = s->rowRect(QStringLiteral("time.clock")), b = s->rowRect(QStringLiteral("time.windowsclock")),
                        ba = s->rowRect(QStringLiteral("time.confirm")), bb = s->rowRect(QStringLiteral("time.windows")), bn = s->rowRect(QStringLiteral("time.no"));
            QVERIFY2(!q.isEmpty() && !a.isEmpty() && !b.isEmpty() && !ba.isEmpty() && !bb.isEmpty() && !bn.isEmpty(), qPrintable(report));
            QVERIFY2(!a.intersects(b) && !ba.intersects(bb) && !ba.intersects(bn) && !bb.intersects(bn) && !a.intersects(ba) && !b.intersects(bb), qPrintable(report));
            QVERIFY2(ba.top() == bb.top(), qPrintable(report + QStringLiteral(" -- the two «is right» answers are not beside each other")));
            if (s->fitLevel() >= 2) QVERIFY2(bn.top() == ba.top() && ba.left() > bb.left() && bb.left() > bn.left(), qPrintable(report + QStringLiteral(" -- the one-row form is not right to left")));
            else QVERIFY2(bn.top() > ba.bottom(), qPrintable(report + QStringLiteral(" -- the third answer is not below them")));
            QVERIFY2(q.top() < a.top(), qPrintable(report));
            for (const QRect& r : {q, a, b, ba, bb, bn}) QVERIFY2(view.contains(r), qPrintable(report + QStringLiteral(" -- a row is not fully in view")));
            if (sameDay) QVERIFY2(view.contains(s->rowRect(QStringLiteral("time.date"))), qPrintable(report + QStringLiteral(" -- the date line is not in view")));
            const QString mark = markProblem(s);
            QVERIFY2(mark.isEmpty(), qPrintable(report + QStringLiteral(" -- ") + mark));
            for (const char* id : {"time.confirm", "time.windows", "time.no", "time.open"}) {
                s->focusRow(QString::fromLatin1(id));
                s->grab();
                QVERIFY2(s->rowsViewport().contains(s->rowRect(QString::fromLatin1(id))), qPrintable(report + QStringLiteral(" -- cannot reach ") + QString::fromLatin1(id)));
            }
        }
    }

private:
    HeavyTiming timing_;
};

QTEST_MAIN(TestSettingsFit)
#include "test_settings_fit.moc"
