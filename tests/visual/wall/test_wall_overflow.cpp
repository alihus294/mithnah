// The ink of every text the painter draws stays inside the box the layout gave it: all scenes x window sizes (16:9, 16:10, 4:3, 5:4, ultra-wide) x the three
// text sizes x with and without an announcement and a logo, plus the five times with no time («--:--»). And no text's ink is under «القائمة» or on another text's.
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
        QVector<Scene> scenes = allScenes();
        {   // the five cells with no time: the model's «--:--» (wall_model.cpp, a prayer with no instant)
            Scene s = scenes.first();
            s.name = QStringLiteral("no-times");
            for (wall::PrayerCell& c : s.state.cells) c.wallTime = wall::strings::noTime();
            scenes << s;
        }
        const QSize sizes[] = {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), QSize(1024, 768), QSize(1440, 900), QSize(1280, 1024), QSize(1600, 900), QSize(2560, 1080)};
        int renders = 0;
        QStringList bad, together;
        for (const Scene& base : scenes)
            for (const QSize& sz : sizes)
                for (double scale : {1.0, 1.25, 1.5})
                    for (int variant = 0; variant < 4; ++variant) {
                        Scene s = base;
                        s.textScale = scale;
                        s.banner = (variant & 1) || base.banner;
                        if (variant & 1) s.state.secondTurn = true;   // its minute; the other variants have the event's
                        s.logo = (variant & 2) || base.logo;
                        if (s.banner && s.state.announcement.isEmpty()) s.state.announcement = QStringLiteral("اجتماع بعد صلاة المغرب والعشاء");
                        QStringList overflows;
                        Drawn drawn;
                        render(s, sz, true, &overflows, &drawn);
                        ++renders;
                        const QString where = QStringLiteral("%1 %2x%3 scale %4 announcement %5 logo %6").arg(s.name).arg(sz.width()).arg(sz.height()).arg(scale).arg(s.banner).arg(s.logo);
                        for (const QString& o : overflows) bad << QStringLiteral("%1: %2").arg(where, o);
                        QVector<QPair<QString, QRectF>> all = drawn.inks;
                        all << qMakePair(QStringLiteral("menu"), QRectF(shell::menuPillRect(sz)));
                        if (!drawn.layout.logo.isEmpty()) all << qMakePair(QStringLiteral("logo"), drawn.layout.logo);
                        for (int i = 0; i < all.size(); ++i)
                            for (int j = i + 1; j < all.size(); ++j) {
                                // two lines of one text may share the depth of their marks; anything more is one text on another
                                const QRectF both = all[i].second.intersected(all[j].second);
                                if (both.width() > 1 && both.height() > 0.12 * std::min(all[i].second.height(), all[j].second.height()))
                                    together << QStringLiteral("%1: «%2» and «%3» by %4 px").arg(where, all[i].first.left(24), all[j].first.left(24)).arg(both.height());
                            }
                    }
        QVERIFY(renders > 500);
        QVERIFY2(bad.isEmpty(), qPrintable(QStringLiteral("%1 overflows in %2 renders; first:\n%3").arg(bad.size()).arg(renders).arg(bad.mid(0, 12).join(QLatin1Char('\n')))));
        QVERIFY2(together.isEmpty(), qPrintable(QStringLiteral("%1 texts on each other; first:\n%2").arg(together.size()).arg(together.mid(0, 12).join(QLatin1Char('\n')))));
        qInfo("%d renders", renders);
    }
};

QTEST_MAIN(TestWallOverflow)
#include "test_wall_overflow.moc"
