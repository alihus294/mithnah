// Screenshot goldens of the wall: the six approved pictures and every state they do not show (wall_scenes.cpp), offscreen, bundled fonts only, fixed instants
// and no clock, so the images are deterministic. The goldens are drawn on the look's flat ground colour, because a painted plate would put 1 MB in each;
// the plates have their own test (test_wall_plates) and `day-plate` etc. keep one small picture of each look with its plate. MITHNAH_UPDATE_GOLDENS=1 rewrites
// the files and writes every scene WITH its plate to tests/visual/wall/pictures/ (never committed; CI hands them out in goldens-evidence). A failure writes
// <name>-actual.png and <name>-diff.png to <temp>/mithnah-wall-golden/ and says where.
//
// Exact comparison, like the other golden suites (slideshow, tracker, library): the images are compared only in the pinned Linux environment
// (/.dockerenv) or with MITHNAH_GOLDENS=1; elsewhere the test skips, because Windows pixels are NOT verified (no Windows golden run exists).
// A tolerance was tried and rejected: a wrong digit in a prayer cell or a dropped honorific mark is only a few hundred pixels.
#include <QtTest>

#include <QDir>
#include <QFile>

#include "config/region_profile.h"
#include "fonts/font_set.h"
#include "wall/wall_layout.h"
#include "wall_scenes.h"

using namespace mithnah;
using namespace wallscenes;

namespace {

bool goldensEnabled() { return qEnvironmentVariableIntValue("MITHNAH_GOLDENS") == 1 || QFile::exists(QStringLiteral("/.dockerenv")); }
bool updateMode() { return qEnvironmentVariableIntValue("MITHNAH_UPDATE_GOLDENS") == 1; }

QString goldenPath(const QString& name) { return QStringLiteral(MITHNAH_SOURCE_DIR "/tests/visual/wall/golden/") + name + QStringLiteral(".png"); }

QImage diffImage(const QImage& a, const QImage& b, int* differing) {
    QImage d(a.size(), QImage::Format_ARGB32);
    d.fill(Qt::black);
    *differing = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            const int m = std::max({std::abs(qRed(p) - qRed(q)), std::abs(qGreen(p) - qGreen(q)), std::abs(qBlue(p) - qBlue(q))});
            if (m > 0) {
                ++*differing;
                d.setPixel(x, y, qRgb(255, 0, 0));
            }
        }
    return d;
}

}  // namespace

class TestWallGolden : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }


    /// The pinned dates still mean what the names say (a change in content/data/events.json must fail here, not in the images).
    void theScenesAreWhatTheirNamesSay() {
        QMap<QString, wall::WallState> by;
        for (const Scene& s : allScenes()) {
            QVERIFY2(!by.contains(s.name) && !s.sizes.isEmpty(), qPrintable(s.name));
            by[s.name] = s.state;
        }
        QVERIFY(by["day"].look == wall::Look::Day && by["maghrib"].look == wall::Look::Maghrib && by["night"].look == wall::Look::Night && by["mourning"].look == wall::Look::Mourning);
        QVERIFY(by["eid"].look == wall::Look::Day && by["wiladah"].look == wall::Look::Day);
        for (const char* n : {"mourning", "eid", "wiladah", "crowded"}) QVERIFY2(by[n].hasEvent && by[n].event.today, n);
        QVERIFY(wall::isMartyrdom(by["mourning"].event) && !wall::isMartyrdom(by["eid"].event));
        QVERIFY2(by["day"].hasEvent && !by["day"].event.today, "an ordinary day shows a coming event");
        QVERIFY(by["near-event"].event.daysAway == 7 && by["near-event"].secondTurn);
        QCOMPARE(by["day"].wallClock, QStringLiteral("١٠:٢٤"));
        if (config::buildRegion().cityId == 109571) {   // the times are Al-Ahsa's; the najaf profile's build has its own, and compares no pictures
            QCOMPARE(by["day"].countdown, QStringLiteral("بعد ساعة و ٢٧ دقيقة"));
            QCOMPARE(by["maghrib"].countdown, QStringLiteral("بعد ٣٤ دقيقة"));
        }
        const QPair<const char*, const char*> next[] = {{"day", "dhuhr"}, {"maghrib", "maghrib"}, {"night", "midnight"}, {"next-sunrise", "sunrise"}, {"next-midnight", "midnight"}, {"next-fajr", "fajr"}};
        for (const auto& n : next) {
            QCOMPARE(by[n.first].cells.size(), 5);
            for (const wall::PrayerCell& c : by[n.first].cells) QCOMPARE(c.next, c.key == QLatin1String(n.second));
        }
        QVERIFY(by["clock-unset"].prayers == wall::PrayerAvailability::ClockUnset && by["unavailable"].prayers == wall::PrayerAvailability::UnavailableHere);
        for (const char* n : {"clock-doubt", "clock-unset", "zone-only", "crowded"}) QVERIFY2(by[n].timeWarning != wall::TimeWarning::None, n);
        for (const wall::PrayerCell& c : by["clock-doubt"].cells) QVERIFY(!c.next);
        QVERIFY(wall::noticeRowFor(by["crowded"]) == wall::NoticeRow::Time && wall::noticeRowFor(by["default-location"]) == wall::NoticeRow::DefaultLocation);
        QVERIFY(wall::noticeRowFor(by["clock-unset"]) == wall::NoticeRow::None);   // its sentence stands in the prayers' place
        QVERIFY(wall::noticeRowFor(by["restored"]) == wall::NoticeRow::RestoreWarning && wall::noticeRowFor(by["restore-incomplete"]) == wall::NoticeRow::RestoreIncomplete);
        for (const char* n : {"default-location", "restored", "crowded"}) QVERIFY2(by[n].defaultLocation, n);
    }

    void goldens_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("scene");
        QTest::addColumn<QSize>("size");
        QTest::addColumn<bool>("flat");
        const QVector<Scene> all = allScenes();
        for (int i = 0; i < all.size(); ++i)
            for (const QSize& sz : all[i].sizes) {
                const QString name = QStringLiteral("%1-%2x%3").arg(all[i].name).arg(sz.width()).arg(sz.height());
                QTest::newRow(qPrintable(name)) << name << i << sz << true;
            }
        for (int i = 0; i < 4; ++i) QTest::newRow(qPrintable(all[i].name + QStringLiteral("-plate"))) << all[i].name + QStringLiteral("-plate") << i << QSize(640, 360) << false;
    }

    void goldens() {
        QFETCH(QString, name);
        QFETCH(int, scene);
        QFETCH(QSize, size);
        QFETCH(bool, flat);
        const Scene s = allScenes().at(scene);
        QStringList overflows;
        const QImage actual = render(s, size, flat, &overflows);
        const QString path = goldenPath(name);
        if (updateMode()) {   // written even if the overflow check below would fail: look at it
            QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
            QVERIFY(actual.save(path, "PNG"));
            if (flat) {
                const QString dir = QStringLiteral(MITHNAH_SOURCE_DIR "/tests/visual/wall/pictures/");
                QVERIFY(QDir().mkpath(dir));
                QVERIFY(render(s, size, false).convertToFormat(QImage::Format_RGB32).save(dir + name + QStringLiteral(".jpg"), "JPG", 93));
            }
            if (!overflows.isEmpty()) qWarning("%s", qPrintable(overflows.join(QLatin1Char('\n'))));
            QSKIP("golden written");
        }
        QVERIFY2(overflows.isEmpty(), qPrintable(overflows.join(QLatin1Char('\n'))));
        if (!goldensEnabled()) QSKIP("goldens are compared only in the pinned Linux environment (/.dockerenv) or with MITHNAH_GOLDENS=1; Windows pixels are unverified");
        QImage golden(path);
        QVERIFY2(!golden.isNull(), qPrintable(QStringLiteral("missing golden %1 (run with MITHNAH_UPDATE_GOLDENS=1)").arg(path)));
        golden = golden.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QCOMPARE(golden.size(), actual.size());
        if (actual != golden) {
            int differing = 0;
            const QImage diff = diffImage(actual, golden, &differing);
            const QString dir = QDir::tempPath() + QStringLiteral("/mithnah-wall-golden");
            QDir().mkpath(dir);
            actual.save(dir + QLatin1Char('/') + name + QStringLiteral("-actual.png"));
            diff.save(dir + QLatin1Char('/') + name + QStringLiteral("-diff.png"));
            QFAIL(qPrintable(QStringLiteral("%1: %2 pixels differ; actual and diff written to %3").arg(name).arg(differing).arg(dir)));
        }
    }
};

QTEST_MAIN(TestWallGolden)
#include "test_wall_golden.moc"
