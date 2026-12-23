// The ink of every text the painter draws stays inside the box the layout gave it: all scenes x sizes (the order's three, a 4:3 panel, a
// 1440 / 1439 pair around the old narrow breakpoint (now five cells everywhere), a 4K, and M-G2's 5:4 1280x1024 and 1600x900) x the three text sizes x
// with and without banner and logo, plus the five cells with no time («--:--»). This proves the five times' 0.25 em band below the baseline (M-G2 D3).
// And no text ink is under the «القائمة» pill: once the wall gives the pill's room up (ruling 864) the night cell sits under the pill's top edge (by up to
// 9.8 design px in R4's corner, stage 7); its name and time must stay clear of it.
#include <QtTest>

#include "fonts/font_set.h"
#include "shell/floating_menu.h"
#include "wall/wall_strings.h"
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
        {   // the five cells with no time: the model's «--:--» and no suffix (wall_model.cpp, a prayer with no instant)
            Scene s = scenes.first();
            s.name = QStringLiteral("no-times");
            for (wall::PrayerCell& c : s.state.cells) {
                c.digits = c.time = wall::strings::noTime();
                c.suffix.clear();
            }
            scenes << s;
        }
        const QSize sizes[] = {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), QSize(1024, 768), QSize(1440, 900), QSize(1439, 810), QSize(2560, 1440),
                               QSize(1280, 1024), QSize(1600, 900), QSize(3840, 2160)};
        int renders = 0, nightUnderPill = 0;
        QStringList bad, underPill;
        QStringList seen;
        for (const Scene& base : scenes) {
            if (seen.contains(base.name)) continue;   // the same state with a golden at another size: every size is drawn here anyway
            seen << base.name;
            for (const QSize& sz : sizes)
                for (double scale : {1.0, 1.25, 1.5})
                    for (int variant = 0; variant < 4; ++variant) {
                        if (sz.width() == 3840 && (scale < 1.4 || (variant != 0 && variant != 3))) continue;   // 4K at the biggest text, bare and full: each render is slow
                        Scene s = base;
                        s.textScale = scale;
                        s.banner = (variant & 1) || base.banner;
                        s.logo = (variant & 2) || base.logo;
                        if (s.banner && s.state.announcement.isEmpty()) s.state.announcement = QStringLiteral("اجتماع بعد صلاة المغرب والعشاء");
                        QStringList overflows;
                        Drawn drawn;
                        render(s, sz, &overflows, &drawn);
                        ++renders;
                        const QString where = QStringLiteral("%1 %2x%3 scale %4 banner %5 logo %6").arg(s.name).arg(sz.width()).arg(sz.height()).arg(scale).arg(s.banner).arg(s.logo);
                        for (const QString& o : overflows) bad << QStringLiteral("%1: %2").arg(where, o);
                        const QRectF pill(shell::menuPillRect(sz));
                        const wall::WallLayout& L = drawn.layout;
                        if (!L.cells.isEmpty() && L.cells.last().intersects(pill)) ++nightUnderPill;   // the case this check is for: the night cell reaches under the pill
                        for (const auto& ink : drawn.inks)
                            if (ink.second.intersects(pill))
                                underPill << QStringLiteral("%1 stage %2: «%3» ink %4,%5 %6x%7 under the pill").arg(where).arg(L.stage).arg(ink.first.left(30))
                                                 .arg(ink.second.x()).arg(ink.second.y()).arg(ink.second.width()).arg(ink.second.height());
                    }
        }
        QVERIFY(renders > 500);
        QVERIFY2(bad.isEmpty(), qPrintable(QStringLiteral("%1 of %2 renders overflow; first:\n%3").arg(bad.size()).arg(renders).arg(bad.mid(0, 12).join(QLatin1Char('\n')))));
        // nightUnderPill may be 0 since 1.0.6: the one-line wall needs less room, so even menu-faded keeps its night cell at the pill's top edge
        QVERIFY2(underPill.isEmpty(), qPrintable(QStringLiteral("%1 texts under the pill; first:\n%2").arg(underPill.size()).arg(underPill.mid(0, 12).join(QLatin1Char('\n')))));
        qInfo("%d renders, %d with the night cell reaching under the pill", renders, nightUnderPill);
    }
};

QTEST_MAIN(TestWallOverflow)
#include "test_wall_overflow.moc"
