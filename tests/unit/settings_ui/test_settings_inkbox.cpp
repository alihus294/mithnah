// M-G5 Phase 3, ruling 749: the box of the time and of the date line is the ink of what they can show, no more. It measures 173 whole times and every date in
// every window and text size, which is slow under the sanitizers: its own executable, so that it has its own time limit.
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

class TestSettingsInkBox : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(loadTestFonts()); }
    // the time of each cell and of each test function is printed (TIMING lines): the next run shows where it goes, even when a time limit stops it
    void init() { timing_.begin(); }
    void cleanup() { timing_.end(); }
    void cleanupTestCase() { timing_.print(); }

    // 749: the box of the time line and of the date line is the union of what the line can show, no more (a later change cannot grow it back silently). The test
    // measures that union itself, from the baseline Qt uses (outwards to whole pixels), over 173 whole times (every hour at :00 and :44 and every
    // minute of one hour, with both letters, and five of the 24-hour form) and every weekday with every month, and compares it with the box the row gives: at least the union, at most 2 px more
    // (the one antialiasing row on each side).
    void theBoxOfTheTimeAndDateLinesIsTheInkOfWhatTheyCanShowPlusTwoPixelsAtMost_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QByteArray>("textSizeName");
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const char* text : {"normal", "large", "x-large"})
                QTest::newRow(qPrintable(QStringLiteral("%1x%2, text %3").arg(size.width()).arg(size.height()).arg(QString::fromLatin1(text)))) << size << QByteArray(text);
    }
    void theBoxOfTheTimeAndDateLinesIsTheInkOfWhatTheyCanShowPlusTwoPixelsAtMost() {
        QFETCH(QSize, size);
        QFETCH(QByteArray, textSizeName);
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
        f.win().resize(size);
        f.rt->host().theme.setTextSize(QString::fromLatin1(textSizeName));
        FakePort port;
        port.reading = fitReading(FitVariant::Plain, true, true);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->grab();
        const kit::Look look(&f.rt->host().theme, f.win().size());
        struct Union {
            int above = 0, below = 0;
            void take(const QString& sample, int px) {
                // a canvas as wide as the line needs (the advance and room for the insets); the longest date is measured, so it is never cut to fit
                const int width = static_cast<int>(std::ceil(QFontMetricsF(text::makeFont(text::uiStyle(px))).horizontalAdvance(sample))) + 4 * px;
                const text::LaidText t = text::layoutText(sample, text::uiStyle(px), width, 1);
                const QRect ink = text::rasterInk(t, 0, px);
                if (ink.isNull()) return;
                const double baseline = t.geometry().baseline();
                above = std::max(above, static_cast<int>(std::ceil(baseline - ink.top())));
                below = std::max(below, static_cast<int>(std::ceil(ink.bottom() + 1 - baseline)));
            }
        };
        const QString am = str(Str::TimeAm), pm = str(Str::TimePm);
        for (const bool compact : {true, false}) {
            const int px = look.textPx(compact ? 58 : 88);
            Union u;
            auto both = [&](const QString& clock) {
                u.take(text::ltrIsolate(text::toArabicIndic(clock)) + QLatin1Char(' ') + am, px);
                u.take(text::ltrIsolate(text::toArabicIndic(clock)) + QLatin1Char(' ') + pm, px);
            };
            for (int hour = 1; hour <= 12; ++hour) {   // the 12-hour form, both letters: every hour at :00 and at :44 ...
                both(QStringLiteral("%1:00").arg(hour));
                both(QStringLiteral("%1:44").arg(hour));
            }
            for (int minute = 0; minute < 60; ++minute) both(QStringLiteral("12:%1").arg(minute, 2, 10, QLatin1Char('0')));   // ... and every minute of one hour
            for (const char* clock : {"00:00", "09:59", "12:30", "17:45", "23:59"})   // the 24-hour form: a few
                u.take(text::ltrIsolate(text::toArabicIndic(QString::fromLatin1(clock))), px);
            const int inkHeight = u.above + u.below;
            const int box = s->clockTimeBoxHeight(compact);
            const QString why = QStringLiteral("time line, %1: box %2 px, ink of the times it can show %3 px (above the baseline %4, below %5)").arg(compact ? "compact" : "large").arg(box).arg(inkHeight).arg(u.above).arg(u.below);
            QVERIFY2(box >= inkHeight, qPrintable(why + QStringLiteral(": the box is smaller than the ink")));
            QVERIFY2(box <= inkHeight + 2, qPrintable(why + QStringLiteral(": the box is more than 2 px taller than the ink")));
        }
        {
            const int px = look.textPx(s->clockDateDesignPx());
            Union u;
            for (int weekday = 0; weekday < 7; ++weekday)
                for (int month = 1; month <= 12; ++month) u.take(weekdayName(weekday) + QStringLiteral(" ") + text::toArabicIndic(QStringLiteral("28")) + QStringLiteral(" ") + monthName(month) + QStringLiteral(" ") + text::toArabicIndic(QStringLiteral("2025")), px);
            u.take(text::toArabicIndic(QStringLiteral("0123456789")), px);
            const int inkHeight = u.above + u.below;
            const int box = s->clockDateBoxHeight();
            const QString why = QStringLiteral("date line: box %1 px, ink of every date it can show %2 px (above the baseline %3, below %4)").arg(box).arg(inkHeight).arg(u.above).arg(u.below);
            QVERIFY2(box >= inkHeight, qPrintable(why + QStringLiteral(": the box is smaller than the ink")));
            QVERIFY2(box <= inkHeight + 2, qPrintable(why + QStringLiteral(": the box is more than 2 px taller than the ink")));
        }
    }

    // 1.0.12, finding 32: the settings' own sentences stand in lines of 1.7 em, without the room for full tashkeel, and none of their ink leaves its line.
    void theSentencesStandCloseAndNoneOfTheirInkIsCut_data() {
        QTest::addColumn<QByteArray>("textSizeName");
        for (const char* text : {"normal", "large", "x-large"}) QTest::newRow(text) << QByteArray(text);
    }
    void theSentencesStandCloseAndNoneOfTheirInkIsCut() {
        QFETCH(QByteArray, textSizeName);
        SettingsFixture f;
        f.startSettings();
        f.rt->host().theme.setTextSize(QString::fromLatin1(textSizeName));
        const kit::Look look(&f.rt->host().theme, f.win().size());
        FakePort port;
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        int sentences = 0;
        for (const FitVariant variant : {FitVariant::Plain, FitVariant::ZoneWarning}) {
            port.reading = fitReading(variant, true, false);
            s->model()->refreshClock();
            for (int tab = 0; tab < kTabCount; ++tab)
                for (const Row& r : s->model()->rows(static_cast<Tab>(tab))) {
                    if (r.kind != RowKind::Info || !r.label.isEmpty() || r.id == QLatin1String("time.contact")) continue;
                    ++sentences;
                    const text::TextStyle st = kit::noteStyle(look, r.lead ? kit::kRowText : kit::kNoteText, look.pal.textMuted);
                    const text::LaidText t = text::layoutText(r.hint, st, 700);
                    QVERIFY(t.geometry().pitch <= 1.75 * st.pixelSize + 1);
                    for (int line = 0; line < t.lineCount(); ++line) {
                        const QRectF ink = t.inkBounds(line), box = t.lineBox(line);
                        QVERIFY2(ink.top() >= box.top() && ink.bottom() <= box.bottom(), qPrintable(r.id + QStringLiteral(": ") + t.lineText(line)));
                    }
                }
        }
        QVERIFY(sentences >= 6);
    }

    /// Only a sentence of the app's own words is set close: a dua and the salawat (readingStyle), a title, a label and typed words keep the room for their marks.
    void nothingButTheAppsOwnSentencesIsSetClose() {
        SettingsFixture f;
        f.startSettings();
        const kit::Look look(&f.rt->host().theme, f.win().size());
        QVERIFY(!text::TextStyle().snug);
        QVERIFY(!text::readingStyle(96).snug);
        QVERIFY(!text::uiStyle(40).snug);
        QVERIFY(!kit::style(look, kit::kRowText, look.pal.textPrimary).snug);
        QVERIFY(!kit::titleStyle(look, kit::kRowText, look.pal.textPrimary).snug);
        QVERIFY(kit::noteStyle(look, kit::kNoteText, look.pal.textMuted).snug);
        QVERIFY(kit::linePitch(look, kit::kNoteText, true) < kit::linePitch(look, kit::kNoteText));
        // the line of the support contact holds the words somebody typed: its lines keep the full room
        f.rt->host().theme.setTextSize(QStringLiteral("large"));
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), time::kTimeWarningBeforeBuild, time::TimeQuestion::None);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->grab();
        int contact = 0, own = 0;
        for (const SettingsOverlay::RowReport& r : s->rowReports()) {
            if (r.id == QLatin1String("time.contact")) contact = r.linePitch;
            if (r.id == QLatin1String("time.battery")) own = r.linePitch;
        }
        QVERIFY2(own > 0 && contact > own, qPrintable(QStringLiteral("%1 %2").arg(contact).arg(own)));
    }

private:
    HeavyTiming timing_;
};

QTEST_MAIN(TestSettingsInkBox)
#include "test_settings_inkbox.moc"
