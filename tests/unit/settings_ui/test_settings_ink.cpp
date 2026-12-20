// M-G5 Phase 3, ruling 749: the time of every clock row lies inside its row, at every window and text size, for one time and for two (the ink of the digits and of
// «م» and «ص» against the row, and against what the tab paints). Its own executable, so that it has its own time limit.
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

class TestSettingsInk : public QObject {
    Q_OBJECT
private slots:
    // the time each test function takes is printed at the end (TIMING lines): the next run shows where it goes
    void init() { timing_.begin(); }
    void cleanup() { timing_.end(); }
    void cleanupTestCase() { timing_.print(); }

    // 749: the clock row is as tall as its digits' own line; the ink of «م» and «ص» lies inside the row at every window and text size, for both forms.
    void theTimeOfEveryClockRowLiesInsideItsRowWithTwoTimes_data() { fitData(true); }
    void theTimeOfEveryClockRowLiesInsideItsRowWithTwoTimes() {
        QFETCH(int, variantIndex);
        QFETCH(QSize, size);
        QFETCH(QByteArray, textSizeName);
        QFETCH(bool, sameDay);
        const FitVariant variant = static_cast<FitVariant>(variantIndex);
        const QString where = fitWhere(variant, true, size, textSizeName.constData()) + (sameDay ? QStringLiteral(", one day") : QStringLiteral(", two days"));
        // the fit's own readings, and (at the first variant only, so that each cell runs them once) the two forms of the zone question that have no «before» line
        QVector<time::TimeReading> readings{fitReading(variant, true, sameDay)};
        if (variant == FitVariant::Plain && sameDay) {
            readings.push_back(readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::ZoneChanged, wallAt(12, 40)));
            readings.push_back(readingOf(wallAt(12, 0), kDoubtBits | time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::ZoneChanged, wallAt(12, 40)));
        }
        for (const time::TimeReading& reading : readings) {
            SettingsFixture f;
            f.startSettings();
            f.win().resize(size);
            f.rt->host().theme.setTextSize(QString::fromLatin1(textSizeName));
            FakePort port;
            port.reading = reading;
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            s->grab();
            qInfo().noquote() << "FITROWS" << fitReport(s, where);   // a passing cell prints its numbers too (the windows job's ctest -V shows them)
            QVERIFY2(inkProblem(s).isEmpty(), qPrintable(fitReport(s, where) + inkProblem(s)));
        }
    }

    void theTimeOfEveryClockRowLiesInsideItsRowWithOneTime_data() { fitData(false); }
    void theTimeOfEveryClockRowLiesInsideItsRowWithOneTime() {
        QFETCH(int, variantIndex);
        QFETCH(QSize, size);
        QFETCH(QByteArray, textSizeName);
        const FitVariant variant = static_cast<FitVariant>(variantIndex);
        const QString where = fitWhere(variant, false, size, textSizeName.constData());
        QVector<time::TimeReading> readings{fitReading(variant, false, true)};
        if (variant == FitVariant::Plain) readings.push_back(readingOf(wallAt(12, 0), 0, time::TimeQuestion::None));   // a trusted time: the one big clock (88 px)
        for (const time::TimeReading& reading : readings) {
            SettingsFixture f;
            f.startSettings();
            f.win().resize(size);
            f.rt->host().theme.setTextSize(QString::fromLatin1(textSizeName));
            FakePort port;
            port.reading = reading;
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            s->grab();
            qInfo().noquote() << "FITROWS" << fitReport(s, where);   // a passing cell prints its numbers too (the windows job's ctest -V shows them)
            QVERIFY2(inkProblem(s).isEmpty(), qPrintable(fitReport(s, where) + inkProblem(s)));
        }
    }

private:
    HeavyTiming timing_;
};

QTEST_MAIN(TestSettingsInk)
#include "test_settings_ink.moc"
