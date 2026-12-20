// The ink of every text the painter draws stays inside the box the layout gave it: all scenes x sizes (the order's three, a 4:3 panel, a
// 1440 / 1439 pair around the old narrow breakpoint (now five cells everywhere), a 4K) x the three text sizes x with and without banner and logo.
#include <QtTest>

#include "fonts/font_set.h"
#include "wall_scenes.h"

using namespace mithnah;
using namespace wallscenes;

class TestWallOverflow : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }

    void noInkLeavesItsBox() {
        QVector<Scene> scenes = occasionScenes();
        scenes += extraScenes();
        const QSize sizes[] = {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), QSize(1024, 768), QSize(1440, 900), QSize(1439, 810), QSize(2560, 1440)};
        int renders = 0;
        QStringList bad;
        QStringList seen;
        for (const Scene& base : scenes) {
            if (seen.contains(base.name)) continue;   // the same state with a golden at another size: every size is drawn here anyway
            seen << base.name;
            for (const QSize& sz : sizes)
                for (double scale : {1.0, 1.25, 1.5})
                    for (int variant = 0; variant < 4; ++variant) {
                        Scene s = base;
                        s.textScale = scale;
                        s.banner = (variant & 1) || base.banner;
                        s.logo = (variant & 2) || base.logo;
                        if (s.banner && s.state.announcement.isEmpty()) s.state.announcement = QStringLiteral("اجتماع بعد صلاة المغرب والعشاء");
                        QStringList overflows;
                        render(s, sz, &overflows);
                        ++renders;
                        for (const QString& o : overflows)
                            bad << QStringLiteral("%1 %2x%3 scale %4 banner %5 logo %6: %7").arg(s.name).arg(sz.width()).arg(sz.height()).arg(scale).arg(s.banner).arg(s.logo).arg(o);
                    }
        }
        QVERIFY(renders > 500);
        QVERIFY2(bad.isEmpty(), qPrintable(QStringLiteral("%1 of %2 renders overflow; first:\n%3").arg(bad.size()).arg(renders).arg(bad.mid(0, 12).join(QLatin1Char('\n')))));
    }
};

QTEST_MAIN(TestWallOverflow)
#include "test_wall_overflow.moc"
