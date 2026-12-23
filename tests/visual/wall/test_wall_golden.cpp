// Screenshot goldens of the wall (work order 4-2): 3 sizes x 4 occasions of the order, plus the crowded, unavailable and countdown scenes at
// one size each. Offscreen, bundled fonts only, fixed instants and a fake clock (no wall-clock time reaches the painter), so the images
// are deterministic. MITHNAH_UPDATE_GOLDENS=1 rewrites the files; a failure writes <name>-actual.png and <name>-diff.png to
// <temp>/mithnah-wall-golden/ and says where.
//
// Exact comparison, like the other golden suites (slideshow, tracker, library): the images are compared only in the pinned Linux environment
// (/.dockerenv) or with MITHNAH_GOLDENS=1; elsewhere the test skips, because Windows pixels are NOT verified (no Windows golden run exists).
// A tolerance was tried and rejected: a wrong digit in a prayer cell or a dropped honorific mark is only a few hundred pixels.
#include <QtTest>

#include <QDir>
#include <QFile>

#include "fonts/font_set.h"
#include "wall/wall_format.h"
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
    void pinnedDatesMeanWhatTheNamesSay() {
        const QVector<Scene> scenes = occasionScenes();
        QCOMPARE(scenes.size(), 4);
        QVERIFY(scenes[0].state.occasion == theme::Occasion::Normal);
        QVERIFY(scenes[1].state.occasion == theme::Occasion::Shahadah);
        QVERIFY(scenes[2].state.occasion == theme::Occasion::Wiladah);
        QVERIFY(scenes[3].state.occasion == theme::Occasion::Eid);
        for (int i = 1; i < 4; ++i) {
            QVERIFY2(scenes[i].state.hasEvent && scenes[i].state.event.today, qPrintable(scenes[i].name));
            QCOMPARE(scenes[i].state.autoOccasion, scenes[i].state.occasion);
        }
        QVERIFY2(!scenes[0].state.hasEvent, "the normal day is more than 3 days before its next event");
        int nearScenes = 0;
        for (const Scene& sc : extraScenes()) {
            if (sc.name == QLatin1String("near-event")) {
                ++nearScenes;
                QVERIFY(sc.state.hasEvent && !sc.state.event.today);
                QCOMPARE(sc.state.event.daysLabel, wall::daysLabel(2));
            }
        }
        QCOMPARE(nearScenes, 4);   // the three golden sizes and 3840x2160
    }

    /// B11: the 1366x768 scene really lays out and paints five cells, with the maghrib one highlighted.
    void fiveCellsSceneHasAllFiveCells() {
        const QVector<Scene> extra = extraScenes();
        const Scene* five = nullptr;
        for (const Scene& s : extra)
            if (s.name == QLatin1String("five-cells")) five = &s;
        QVERIFY(five != nullptr);
        QCOMPARE(five->goldenSize, QSize(1366, 768));
        QCOMPARE(five->state.cells.size(), 5);
        QCOMPARE(five->state.cells[1].key, QStringLiteral("sunrise"));
        QVERIFY(five->state.cells[3].next);
        const wall::WallLayout L = wall::computeLayout(wall::layoutInputFor(five->state, five->goldenSize, five->textScale, five->banner, five->logo));
        QCOMPARE(L.cellCount, 5);
        QCOMPARE(L.cells.size(), 5);
    }

    /// D8: the two pictures of the last update are what their names say: the note is on the wall (the model did not hide it), in the one notice row, with
    /// the rest of the crowded case present, and no restore warning or time row beside it.
    void theUpdateScenesShowTheNote() {
        const QVector<Scene> extra = extraScenes();
        QMap<QString, int> sizes;
        for (const Scene& sc : extra) {
            const bool updated = sc.name == QLatin1String("updated"), back = sc.name == QLatin1String("rolled-back");
            if (!updated && !back) continue;
            ++sizes[sc.name];
            QVERIFY2(sc.state.updateNote == (updated ? wall::UpdateNote::Updated : wall::UpdateNote::RolledBack), qPrintable(sc.name));
            QVERIFY(sc.state.timeWarning == wall::TimeWarning::None && sc.state.prayers == wall::PrayerAvailability::Available);
            QVERIFY(!sc.state.restoreWarning && !sc.state.restoreIncomplete);
            QVERIFY(sc.goldenSize.isValid());
            const wall::WallLayout L = wall::computeLayout(wall::layoutInputFor(sc.state, sc.goldenSize, sc.textScale, sc.banner, sc.logo));
            QVERIFY2(!L.restoreWarning.isEmpty() && L.timeWarning.isEmpty(), qPrintable(sc.name));
            if (back) {   // the crowded one: every other row of the masthead is there
                QVERIFY(sc.banner && sc.logo && sc.state.defaultLocation);
                QVERIFY(!L.banner.isEmpty() && !L.defaultWarning.isEmpty() && !L.location.isEmpty() && !L.logo.isEmpty());
            }
        }
        QCOMPARE(sizes.value(QStringLiteral("updated")), 3);
        QCOMPARE(sizes.value(QStringLiteral("rolled-back")), 3);
    }

    /// UX-B6: the two pictures of the unreadable security file show the row, in the notice row; the crowded one has the time row beside it (it keeps its place)
    /// and every other row of the masthead.
    void theSecurityScenesShowTheRow() {
        QMap<QString, int> sizes;
        for (const Scene& sc : extraScenes()) {
            const bool plain = sc.name == QLatin1String("security-file"), crowdedOne = sc.name == QLatin1String("security-file-crowded");
            if (!plain && !crowdedOne) continue;
            ++sizes[sc.name];
            QVERIFY2(sc.state.securityFile, qPrintable(sc.name));
            QVERIFY(wall::noticeRowFor(sc.state) == wall::NoticeRow::SecurityFile);
            QVERIFY(!sc.state.restoreWarning && !sc.state.restoreIncomplete && sc.state.updateNote == wall::UpdateNote::None);
            const wall::WallLayout L = wall::computeLayout(wall::layoutInputFor(sc.state, sc.goldenSize, sc.textScale, sc.banner, sc.logo));
            QVERIFY2(!L.restoreWarning.isEmpty(), qPrintable(sc.name));
            if (crowdedOne) {
                QVERIFY(sc.state.timeWarning != wall::TimeWarning::None && sc.banner && sc.logo && sc.state.defaultLocation);
                QVERIFY(!L.timeWarning.isEmpty() && !L.banner.isEmpty() && !L.defaultWarning.isEmpty() && !L.location.isEmpty() && !L.logo.isEmpty());
            } else {
                QVERIFY(L.timeWarning.isEmpty());
            }
        }
        QCOMPARE(sizes.value(QStringLiteral("security-file")), 3);
        QCOMPARE(sizes.value(QStringLiteral("security-file-crowded")), 3);
    }

    /// M-G2 row 25 and B15 (addendum section 5.2): notice-shahadah is a shahadah day with the default-location row and the security file's row; menu-faded is the most
    /// crowded wall (every secondary text given up to its floor, the pill's room gone) with the faded pill over the corner, the night cell ending at the
    /// pill's top edge. Three sizes each. (1.0.6 needs less room, so that wall no longer reaches the ladder's R4 stage.)
    void theMenuAndNoticeScenesAreWhatTheirNamesSay() {
        QMap<QString, int> sizes;
        for (const Scene& sc : extraScenes()) {
            const bool notice = sc.name == QLatin1String("notice-shahadah"), menu = sc.name == QLatin1String("menu-faded");
            if (!notice && !menu) continue;
            ++sizes[sc.name];
            QVERIFY(sc.goldenSize.isValid());
            QVERIFY2(sc.state.occasion == theme::Occasion::Shahadah && sc.state.hasEvent && sc.state.event.today, qPrintable(sc.name));
            QVERIFY2(sc.state.defaultLocation && sc.state.securityFile, qPrintable(sc.name));
            const wall::WallLayout L = wall::computeLayout(wall::layoutInputFor(sc.state, sc.goldenSize, sc.textScale, sc.banner, sc.logo));
            QVERIFY(!L.restoreWarning.isEmpty() && !L.defaultWarning.isEmpty());
            if (menu) {
                QVERIFY(sc.state.timeWarning != wall::TimeWarning::None && sc.banner && sc.logo && sc.textScale == 1.5);
                QVERIFY2(L.stage >= 5 && !L.pillRoom && L.salawat.bottom() > L.menuPill.top(), qPrintable(QStringLiteral("%1 stage %2").arg(sc.name).arg(L.stage)));
                QVERIFY2(!L.cells.isEmpty() && L.cells.last().bottom() - L.menuPill.top() < 2, "the night cell is at the pill's top edge at most (1.0.6: the lower rows of the one-line wall end above it)");
            }
        }
        QCOMPARE(sizes.value(QStringLiteral("notice-shahadah")), 3);
        QCOMPARE(sizes.value(QStringLiteral("menu-faded")), 3);
    }

    /// M-G2 1A's scenes for B16 and B14: next-sunrise and next-midnight have the next block on that time (and its cell highlighted), zeros has the five times of
    /// zeros and the clock at ١٠:٠٠, in the 12 h form. Three sizes each.
    void theNextAndZerosScenesAreWhatTheirNamesSay() {
        QMap<QString, int> sizes;
        for (const Scene& sc : extraScenes()) {
            const QString want = sc.name == QLatin1String("next-sunrise") ? QStringLiteral("sunrise") : sc.name == QLatin1String("next-midnight") ? QStringLiteral("midnight") : QString();
            if (want.isEmpty() && sc.name != QLatin1String("zeros")) continue;
            ++sizes[sc.name];
            QVERIFY(sc.goldenSize.isValid());
            QCOMPARE(sc.state.cells.size(), 5);
            if (!want.isEmpty()) {
                QVERIFY2(sc.state.hasNext, qPrintable(sc.name));
                int next = -1;
                for (int i = 0; i < 5; ++i)
                    if (sc.state.cells[i].next) next = i;
                QVERIFY2(next >= 0 && sc.state.cells[next].key == want, qPrintable(sc.name));
            } else {
                QCOMPARE(sc.state.clockTime, QStringLiteral("١٠:٠٠"));
                for (const wall::PrayerCell& c : sc.state.cells) QVERIFY2(c.digits.endsWith(QStringLiteral(":٠٠")) && !c.suffix.isEmpty(), qPrintable(c.digits));
            }
        }
        QCOMPARE(sizes.value(QStringLiteral("next-sunrise")), 3);
        QCOMPARE(sizes.value(QStringLiteral("next-midnight")), 3);
        QCOMPARE(sizes.value(QStringLiteral("zeros")), 3);
    }

    void goldens_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("scene");
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        const QVector<Scene> occ = occasionScenes();
        for (int i = 0; i < occ.size(); ++i)
            for (const QSize& sz : goldenSizes())
                QTest::newRow(qPrintable(QStringLiteral("%1-%2x%3").arg(occ[i].name).arg(sz.width()).arg(sz.height())))
                    << QStringLiteral("%1-%2x%3").arg(occ[i].name).arg(sz.width()).arg(sz.height()) << i << sz.width() << sz.height();
        const QVector<Scene> extra = extraScenes();
        const QSize sizes[] = {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)};
        for (int i = 0; i < extra.size(); ++i) {
            const QSize sz = extra[i].goldenSize.isValid() ? extra[i].goldenSize : sizes[i % 3];
            QTest::newRow(qPrintable(QStringLiteral("%1-%2x%3").arg(extra[i].name).arg(sz.width()).arg(sz.height())))
                << QStringLiteral("%1-%2x%3").arg(extra[i].name).arg(sz.width()).arg(sz.height()) << 100 + i << sz.width() << sz.height();
        }
    }

    void goldens() {
        QFETCH(QString, name);
        QFETCH(int, scene);
        QFETCH(int, width);
        QFETCH(int, height);
        const Scene s = scene >= 100 ? extraScenes().at(scene - 100) : occasionScenes().at(scene);
        QStringList overflows;
        const QImage actual = render(s, QSize(width, height), &overflows);
        const QString path = goldenPath(name);
        if (updateMode()) {   // written even if the overflow check below would fail: look at it
            QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
            QVERIFY(actual.save(path, "PNG"));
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
