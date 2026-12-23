// M-G5 Phase 3, ruling 749: the time of every clock row lies inside its row, at every window and text size, for the doubt about one time and for a trusted time
// (the ink of the digits and of «م» and «ص» against the row, and against what the tab paints). Its own executable, so that it has its own time limit.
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

class TestSettingsInkOne : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(loadTestFonts()); }
    // the time of each cell and of each test function is printed (TIMING lines): the next run shows where it goes, even when a time limit stops it
    void init() { timing_.begin(); }
    void cleanup() { timing_.end(); }
    void cleanupTestCase() { timing_.print(); }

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
            QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
            f.win().resize(size);
            f.rt->host().theme.setTextSize(QString::fromLatin1(textSizeName));
            FakePort port;
            port.reading = reading;
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            s->grab();
            const QString report = fitReport(s, where), problem = inkProblem(s);   // once each: QVERIFY2 reads its message on a pass too
            qInfo().noquote() << "FITROWS" << report;   // a passing cell prints its numbers too (the windows job's ctest -V shows them)
            QVERIFY2(problem.isEmpty(), qPrintable(report + problem));
        }
    }

private:
    HeavyTiming timing_;
};

QTEST_MAIN(TestSettingsInkOne)
#include "test_settings_inkone.moc"
