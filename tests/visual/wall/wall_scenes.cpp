#include "wall_scenes.h"

#include <QPainter>

#include "common/civil_date.h"
#include "shell/floating_menu.h"
#include "time/time_source.h"
#include "wall/wall_format.h"
#include "wall/wall_model.h"
#include "../../unit/wall/wall_test_support.h"

namespace wallscenes {

using walltest::baghdadUtc;

namespace {

const QSize k720(1280, 720), k768(1366, 768), k1080(1920, 1080), k54(1280, 1024), k43(1024, 768), k4K(3840, 2160);

Scene scene(const QString& name, const config::Config& cfg, common::UtcMs t, const QVector<QSize>& sizes, unsigned warnings = 0, wall::UpdateNote note = wall::UpdateNote::None,
            bool securityFile = false) {
    Scene s;
    s.name = name;
    s.sizes = sizes;
    wall::WallContext ctx = walltest::contextFor(cfg);
    ctx.updateNote = note;   // through the model, so that what it hides is hidden here too
    ctx.securityFile = securityFile;
    s.state = wall::computeWall(ctx, walltest::momentAt(t, warnings)).state;
    return s;
}

config::Config withAnnouncement(config::Config cfg, const QString& text) {
    cfg.features.announcementBanner = true;
    cfg.announcementText = text;
    return cfg;
}

QString longName() { return QStringLiteral("مسجد ومجمع الإمام الحسين عليه السلام الثقافي"); }
QString oneLine() { return QStringLiteral("يُقام مجلس العزاء بعد صلاة المغرب والعشاء، والدعوة عامة"); }
QString threePages() {
    return QStringLiteral("يُقام مجلس العزاء بعد صلاة المغرب والعشاء في القاعة الكبيرة من المسجد، والدعوة عامة للرجال والنساء، ويبدأ المجلس بقراءة القرآن الكريم ثم كلمة الخطيب، "
                          "ويليها العشاء في الساحة الخارجية، ونرجو من الإخوة إيقاف السيارات في المواقف المخصصة خلف المسجد");
}

common::UtcMs march15(int hour, int minute) { return baghdadUtc(2027, 3, 15, hour, minute); }

}  // namespace

QVector<Scene> approvedScenes() {
    const config::Config cfg = walltest::najafConfig();
    config::Config named = withAnnouncement(cfg, oneLine());
    named.mosqueName = longName();
    QVector<Scene> out = {
        scene(QStringLiteral("day"), cfg, march15(10, 24), {k1080, k720, k768, k54, k43}),
        scene(QStringLiteral("maghrib"), cfg, march15(17, 30), {k1080, k768}),
        scene(QStringLiteral("night"), cfg, march15(20, 41), {k1080, k720}),
        scene(QStringLiteral("mourning"), cfg, baghdadUtc(2027, 1, 3, 10, 0), {k1080, k768, k43}),
        scene(QStringLiteral("notice"), named, march15(10, 24), {k1080, k768, k54}),
        scene(QStringLiteral("salawat"), cfg, march15(10, 24), {k1080, k720}),
    };
    // whose turn it is follows the minute; the pictures were approved at one minute, so it is set here
    for (Scene& s : out) s.state.secondTurn = s.name == QLatin1String("salawat");
    out[4].banner = true;
    return out;
}

QVector<Scene> extraScenes() {
    QVector<Scene> out;
    const config::Config cfg = walltest::najafConfig();
    const config::Config factory = config::defaultConfig();   // factory location: the default-location warning
    const QVector<QSize> usual = {k1080, k720}, hard = {k1080, k720, k43};
    // the time is doubtful, unset, or Windows' zone is another: no time counts down then
    out << scene(QStringLiteral("clock-doubt"), cfg, march15(10, 24), usual, time::kTimeWarningCorrectionUnconfirmed | time::kTimeWarningBeforeLastSeen)
        << scene(QStringLiteral("clock-unset"), cfg, march15(10, 24), usual, time::kTimeWarningBeforeBuild)
        << scene(QStringLiteral("zone-only"), cfg, march15(10, 24), {k768}, time::kTimeWarningOsOffsetDisagrees);
    // one notice alone, on the bottom line's place: a warning, and the news of an update
    out << scene(QStringLiteral("security-file"), cfg, march15(10, 24), {k768}, 0, wall::UpdateNote::None, true)
        << scene(QStringLiteral("updated"), cfg, march15(10, 24), {k1080}, 0, wall::UpdateNote::Updated)
        << scene(QStringLiteral("rolled-back"), cfg, march15(10, 24), {k720}, 0, wall::UpdateNote::RolledBack)
        << scene(QStringLiteral("default-location"), factory, march15(10, 24), {k1080});
    {   // the settings were restored from a backup: with the warning about the time and the default location, the three rows
        Scene s = scene(QStringLiteral("restored"), factory, baghdadUtc(2027, 1, 23, 9, 15), usual, time::kTimeWarningBeforeLastSeen);
        s.state.restoreWarning = true;
        s.state.minorNoticeTurn = false;
        s.logo = true;
        out << s;
    }
    {   // a restore was cut off (ruling 110): the row says that instead
        Scene s = scene(QStringLiteral("restore-incomplete"), factory, baghdadUtc(2027, 1, 23, 9, 15), {k720}, time::kTimeWarningBeforeLastSeen);
        s.state.restoreWarning = s.state.restoreIncomplete = true;
        s.state.minorNoticeTurn = false;
        out << s;
    }
    {   // everything at once, at the largest text: the three notices, a martyrdom, an announcement of more than two lines, the logo, a long name
        config::Config c = withAnnouncement(factory, threePages());
        c.mosqueName = QStringLiteral("مسجد ومجمع الإمام الحسين عليه السلام الثقافي في المدينة");
        c.clockFormat = QStringLiteral("24");
        Scene s = scene(QStringLiteral("crowded"), c, baghdadUtc(2027, 1, 3, 15, 30), {k1080, k720, k54, k43}, time::kTimeWarningOsOffsetDisagrees, wall::UpdateNote::None, true);
        s.textScale = 1.5;
        s.banner = s.logo = true;
        s.state.secondTurn = s.state.minorNoticeTurn = false;
        out << s;
        s.name = QStringLiteral("crowded-second-turn");
        s.state.secondTurn = s.state.minorNoticeTurn = true;
        s.sizes = {k1080};
        out << s;
    }
    {   // no prayer times at this latitude, and an install that cannot read its data
        config::Config c = cfg;
        c.location.lat = 78.2;
        c.location.lng = 15.6;
        Scene s = scene(QStringLiteral("unavailable"), c, baghdadUtc(2027, 6, 21, 12, 0), hard);
        s.logo = true;
        out << s;
    }
    {   // the logo beside a short name and beside a long one
        Scene s = scene(QStringLiteral("logo"), cfg, march15(10, 24), {k1080});
        s.logo = true;
        out << s;
        config::Config c = cfg;
        c.mosqueName = longName();
        s = scene(QStringLiteral("logo-long-name"), c, march15(10, 24), {k768});
        s.logo = true;
        out << s;
        c.mosqueName = QStringLiteral("مسجد ومجمع الإمام الحسين عليه السلام الثقافي للرجال والنساء في حي الأندلس بمدينة الهفوف");   // more than two lines at the nominal size
        out << scene(QStringLiteral("longest-name"), c, march15(10, 24), usual);
    }
    {   // an announcement in two lines, and the second page of a longer one
        config::Config c = withAnnouncement(cfg, QStringLiteral("يُقام مجلس العزاء بعد صلاة المغرب والعشاء في القاعة الكبيرة من المسجد، والدعوة عامة للرجال والنساء"));
        Scene s = scene(QStringLiteral("notice-two-lines"), c, march15(10, 24), hard);
        s.banner = true;
        out << s;
        s = scene(QStringLiteral("notice-page-2"), withAnnouncement(cfg, threePages()), march15(10, 24), {k768});
        s.banner = true;
        s.page = 1;
        out << s;
    }
    // the three text sizes ("large" is every other scene), and the longest remaining time
    for (double scale : {1.0, 1.5}) {
        Scene s = scene(scale < 1.25 ? QStringLiteral("text-normal") : QStringLiteral("text-x-large"), cfg, march15(10, 24), usual);
        s.textScale = scale;
        out << s;
    }
    {
        Scene s = scene(QStringLiteral("longest-remaining"), cfg, baghdadUtc(2027, 12, 20, 23, 20), {k1080, k43});
        s.state.countdown = wall::remainingText(common::UtcMs{0}, common::UtcMs{(11 * 60 + 59) * 60000LL});
        s.textScale = 1.5;
        out << s;
    }
    // the wide column on the other times
    out << scene(QStringLiteral("next-sunrise"), cfg, march15(5, 40), {k768}) << scene(QStringLiteral("next-midnight"), cfg, march15(21, 0), {k720})
        << scene(QStringLiteral("next-fajr"), cfg, march15(23, 50), {k1080}) << scene(QStringLiteral("eid"), cfg, baghdadUtc(2027, 3, 9, 10, 0), {k1080, k768})
        << scene(QStringLiteral("wiladah"), cfg, baghdadUtc(2027, 1, 12, 10, 0), {k720});
    {
        Scene s = scene(QStringLiteral("4k"), cfg, march15(10, 24), {k4K});
        s.state.secondTurn = false;
        out << s;
    }
    return out;
}

QVector<Scene> allScenes() { return approvedScenes() + extraScenes(); }

QImage testLogo() {
    QImage img(256, 256, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x2d, 0x8a, 0x82));
    p.drawEllipse(QRectF(8, 8, 240, 240));
    p.setBrush(QColor(0xf5, 0xec, 0xd2));
    p.drawEllipse(QRectF(88, 40, 80, 80));
    p.drawRect(QRectF(60, 140, 136, 70));
    return img;
}

QImage render(const Scene& scene, const QSize& size, bool flat, QStringList* overflows, Drawn* drawn) {
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::black);
    wall::WallPainter painter;
    painter.setFlatPlate(flat);
    painter.setReportOverflow(overflows != nullptr || drawn != nullptr);
    if (scene.logo) painter.setLogo(testLogo());
    const wall::WallLayout layout = painter.layoutFor(wall::layoutInputFor(scene.state, size, scene.textScale, scene.banner, scene.logo), scene.state.announcement);
    wall::BannerFrame banner;
    banner.visible = scene.banner;
    banner.text = scene.state.announcement;
    banner.page = scene.page;
    QPainter p(&img);
    painter.paint(&p, scene.state, layout, banner);
    shell::paintMenuLabel(&p, QRectF(shell::menuPillRect(size)), wall::wallPalette(scene.state.look).soft, scene.textScale);
    p.end();
    if (overflows) *overflows = painter.overflows();
    if (drawn) {
        drawn->layout = layout;
        drawn->inks = painter.inks();
    }
    return img;
}

}  // namespace wallscenes
