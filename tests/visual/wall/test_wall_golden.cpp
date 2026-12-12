// Screenshot goldens of the wall (work order 4-2): 3 sizes x 4 occasions of the order, plus the crowded, unavailable and countdown scenes at
// one size each. Offscreen, bundled fonts only, fixed instants and a fake clock (no wall-clock time reaches the painter), so the images
// are deterministic. MITHNAH_UPDATE_GOLDENS=1 rewrites the files; a failure writes <name>-actual.png and <name>-diff.png to
// <temp>/mithnah-wall-golden/ and says where.
//
// Tolerance: a pixel differs when any channel differs by more than 24; the test fails above 0.2 % differing pixels. On the Linux CI image the
// images are expected to match exactly; the margin is for the other platforms' anti-aliasing.
#include <QtTest>

#include <QDir>

#include "fonts/font_set.h"
#include "wall_scenes.h"

using namespace mithnah;
using namespace wallscenes;

namespace {

QString goldenPath(const QString& name) { return QStringLiteral(MITHNAH_SOURCE_DIR "/tests/visual/wall/golden/") + name + QStringLiteral(".png"); }

QImage diffImage(const QImage& a, const QImage& b, int* differing) {
    QImage d(a.size(), QImage::Format_ARGB32);
    d.fill(Qt::black);
    *differing = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            const int m = std::max({std::abs(qRed(p) - qRed(q)), std::abs(qGreen(p) - qGreen(q)), std::abs(qBlue(p) - qBlue(q))});
            if (m > 24) {
                ++*differing;
                d.setPixel(x, y, qRgb(255, 0, 0));
            } else if (m > 0) {
                d.setPixel(x, y, qRgb(80, 80, 0));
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
        QVERIFY2(scenes[0].state.hasEvent && !scenes[0].state.event.today, "the normal day shows an upcoming event");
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
            const QSize sz = sizes[i % 3];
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
        if (qEnvironmentVariableIntValue("MITHNAH_UPDATE_GOLDENS") == 1) {   // written even if the overflow check below would fail: look at it
            QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
            QVERIFY(actual.save(path, "PNG"));
            if (!overflows.isEmpty()) qWarning("%s", qPrintable(overflows.join(QLatin1Char('\n'))));
            QSKIP("golden written");
        }
        QVERIFY2(overflows.isEmpty(), qPrintable(overflows.join(QLatin1Char('\n'))));
        QImage golden(path);
        QVERIFY2(!golden.isNull(), qPrintable(QStringLiteral("missing golden %1 (run with MITHNAH_UPDATE_GOLDENS=1)").arg(path)));
        golden = golden.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QCOMPARE(golden.size(), actual.size());
        int differing = 0;
        const QImage diff = diffImage(actual, golden, &differing);
        const double fraction = double(differing) / (double(width) * height);
        if (fraction > 0.002) {
            const QString dir = QDir::tempPath() + QStringLiteral("/mithnah-wall-golden");
            QDir().mkpath(dir);
            actual.save(dir + QLatin1Char('/') + name + QStringLiteral("-actual.png"));
            diff.save(dir + QLatin1Char('/') + name + QStringLiteral("-diff.png"));
            QFAIL(qPrintable(QStringLiteral("%1: %2 pixels differ (%3 %); see %4").arg(name).arg(differing).arg(fraction * 100).arg(dir)));
        }
    }
};

QTEST_MAIN(TestWallGolden)
#include "test_wall_golden.moc"
