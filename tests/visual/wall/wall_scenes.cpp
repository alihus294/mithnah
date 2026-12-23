#include "wall_scenes.h"

#include <QPainter>

#include <utility>

#include "common/civil_date.h"
#include "hijri/hijri_calendar.h"
#include "shell/floating_menu.h"
#include "time/time_source.h"
#include "time/zone.h"
#include "wall/wall_format.h"
#include "wall/wall_model.h"
#include "../../unit/wall/wall_test_support.h"

namespace wallscenes {

using walltest::baghdadUtc;

namespace {

Scene scene(const QString& name, const config::Config& cfg, common::UtcMs t, unsigned warnings = 0, wall::UpdateNote note = wall::UpdateNote::None, bool securityFile = false) {
    Scene s;
    s.name = name;
    wall::WallContext ctx = walltest::contextFor(cfg);
    ctx.updateNote = note;   // through the model, so that what it hides is hidden here too
    ctx.securityFile = securityFile;
    s.state = wall::computeWall(ctx, walltest::momentAt(t, warnings)).state;
    return s;
}

}  // namespace

QVector<QSize> goldenSizes() { return {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}; }

QVector<Scene> occasionScenes() {
    const config::Config cfg = walltest::najafConfig();
    return {
        scene(QStringLiteral("normal"), cfg, baghdadUtc(2027, 3, 15, 10, 0)),
        scene(QStringLiteral("shahadah"), cfg, baghdadUtc(2027, 1, 3, 10, 0)),
        scene(QStringLiteral("wiladah"), cfg, baghdadUtc(2027, 1, 12, 10, 0)),
        scene(QStringLiteral("eid"), cfg, baghdadUtc(2027, 3, 9, 10, 0)),
    };
}

QVector<Scene> extraScenes() {
    QVector<Scene> out;
    {   // crowded: banner, logo, both warnings, a long vocalised title, 24 h clock and the biggest text size
        config::Config cfg = config::defaultConfig();   // factory location: default-location warning
        cfg.mosqueName = QStringLiteral("مسجد ومجمع الإمام الحسين عليه السلام الثقافي في المدينة");
        cfg.features.announcementBanner = true;
        cfg.announcementText = QStringLiteral("يُقام مجلس العزاء بعد صلاة المغرب والعشاء — الدعوة عامة");
        cfg.textSize = QStringLiteral("x-large");
        cfg.clockFormat = QStringLiteral("24");
        Scene s = scene(QStringLiteral("crowded"), cfg, baghdadUtc(2027, 1, 23, 18, 30, 5), time::kTimeWarningOsOffsetDisagrees);
        s.textScale = 1.5;
        s.banner = true;
        s.logo = true;
        out.push_back(s);
    }
    {   // no prayer times at this latitude
        config::Config cfg = walltest::najafConfig();
        cfg.location.lat = 78.2;
        cfg.location.lng = 15.6;
        Scene s = scene(QStringLiteral("unavailable"), cfg, baghdadUtc(2027, 6, 21, 12, 0));
        s.logo = true;
        out.push_back(s);
    }
    {   // the last minutes before a prayer: seconds in the countdown, the next cell highlighted
        config::Config cfg = walltest::najafConfig();
        const auto day = wall::computeWall(walltest::contextFor(cfg), walltest::momentAt(baghdadUtc(2027, 3, 15, 10, 0)));
        Scene s = scene(QStringLiteral("countdown"), cfg, common::plusMs(day.schedule.maghrib.value(), -(7 * 60000 + 9500)));
        s.textScale = 1.0;
        out.push_back(s);
    }
    {   // the settings were restored from a backup (or the defaults): all three warning rows at once, the hardest case at 720p
        config::Config cfg = config::defaultConfig();   // factory location: default-location warning
        Scene s = scene(QStringLiteral("restored"), cfg, baghdadUtc(2027, 1, 23, 9, 15, 5), time::kTimeWarningBeforeLastSeen);
        s.state.restoreWarning = true;
        s.logo = true;
        out.push_back(s);
    }
    {   // ruling 110: a restore was cut off. One row, "run it again"; the older-backup warning is on too and must give way to it
        config::Config cfg = config::defaultConfig();
        Scene s = scene(QStringLiteral("restore-incomplete"), cfg, baghdadUtc(2027, 1, 23, 9, 15, 5), time::kTimeWarningBeforeLastSeen);
        s.state.restoreWarning = true;
        s.state.restoreIncomplete = true;
        s.logo = true;
        s.goldenSize = QSize(1280, 720);
        out.push_back(s);
    }
    {   // B11: all five prayer cells on a 1366x768 panel (this width used to drop sunrise); maghrib is the highlighted next one
        const config::Config cfg = walltest::najafConfig();
        Scene s = scene(QStringLiteral("five-cells"), cfg, baghdadUtc(2027, 3, 15, 14, 30));
        s.goldenSize = QSize(1366, 768);
        out.push_back(s);
    }
    // Phase 2: what the wall says when the time cannot be trusted, each at the three sizes (ruling 628). A state that is not the one a name says
    // is caught by test_wall_model (the table of the bits).
    const std::pair<const char*, unsigned> clocks[] = {{"clock-unset", time::kTimeWarningBeforeBuild},
                                                       {"clock-doubt", time::kTimeWarningCorrectionUnconfirmed | time::kTimeWarningBeforeLastSeen},
                                                       {"zone-only", time::kTimeWarningOsOffsetDisagrees}};
    for (const auto& [name, bits] : clocks)
        for (const QSize& size : goldenSizes()) {
            Scene s = scene(QString::fromLatin1(name), walltest::najafConfig(), baghdadUtc(2027, 3, 15, 10, 0), bits);
            s.goldenSize = size;
            out.push_back(s);
        }
    // D8 (plan B4, ruling 569): what the wall says a day after an update or a rollback, each at the three sizes.
    {   // an ordinary wall: nothing else is wrong
        for (const QSize& size : goldenSizes()) {
            Scene s = scene(QStringLiteral("updated"), walltest::najafConfig(), baghdadUtc(2027, 3, 15, 10, 0), 0, wall::UpdateNote::Updated);
            s.goldenSize = size;
            out.push_back(s);
        }
    }
    {   // the crowded case, with the longer sentence: banner, logo, the default-location row, a long vocalised name, 24 h clock, the biggest text size.
        // The time row is not there: a warning about the time hides the note (computeWall), so this is the most rows the note can meet.
        config::Config cfg = config::defaultConfig();   // factory location: default-location warning
        cfg.mosqueName = QStringLiteral("مسجد ومجمع الإمام الحسين عليه السلام الثقافي في المدينة");
        cfg.features.announcementBanner = true;
        cfg.announcementText = QStringLiteral("يُقام مجلس العزاء بعد صلاة المغرب والعشاء — الدعوة عامة");
        cfg.textSize = QStringLiteral("x-large");
        cfg.clockFormat = QStringLiteral("24");
        for (const QSize& size : goldenSizes()) {
            Scene s = scene(QStringLiteral("rolled-back"), cfg, baghdadUtc(2027, 1, 23, 18, 30, 5), 0, wall::UpdateNote::RolledBack);
            s.textScale = 1.5;
            s.banner = true;
            s.logo = true;
            s.goldenSize = size;
            out.push_back(s);
        }
    }
    // UX-B6 (ruling 817): the security file cannot be read. At the three sizes: an ordinary wall, and the crowded one with a time warning beside it (both rows
    // drawn, the time row in its place), the banner, the logo, the default-location row and the biggest text.
    for (const QSize& size : goldenSizes()) {
        Scene s = scene(QStringLiteral("security-file"), walltest::najafConfig(), baghdadUtc(2027, 3, 15, 10, 0), 0, wall::UpdateNote::None, true);
        s.goldenSize = size;
        out.push_back(s);
    }
    {
        config::Config cfg = config::defaultConfig();   // factory location: default-location warning
        cfg.mosqueName = QStringLiteral("مسجد ومجمع الإمام الحسين عليه السلام الثقافي في المدينة");
        cfg.features.announcementBanner = true;
        cfg.announcementText = QStringLiteral("يُقام مجلس العزاء بعد صلاة المغرب والعشاء — الدعوة عامة");
        cfg.textSize = QStringLiteral("x-large");
        cfg.clockFormat = QStringLiteral("24");
        for (const QSize& size : goldenSizes()) {
            Scene s = scene(QStringLiteral("security-file-crowded"), cfg, baghdadUtc(2027, 1, 23, 18, 30, 5), time::kTimeWarningOsOffsetDisagrees, wall::UpdateNote::None, true);
            s.textScale = 1.5;
            s.banner = true;
            s.logo = true;
            s.goldenSize = size;
            out.push_back(s);
        }
    }
    // M-G2 row 25 (addendum section 5.2): the notice rows on a shahadah day keep their fixed tokens (noticeText, noticeFill), not the occasion's red accent: the
    // default location and the unreadable security file, at the three sizes.
    for (const QSize& size : goldenSizes()) {
        Scene s = scene(QStringLiteral("notice-shahadah"), config::defaultConfig(), baghdadUtc(2027, 1, 3, 10, 0), 0, wall::UpdateNote::None, true);
        s.goldenSize = size;
        out.push_back(s);
    }
    // M-G2 B15 and D20: the faded pill on the wall that gives its room up the most, R4's corner (stage 7: event today, the security file, the default location and
    // a time warning, the banner, the logo, the biggest text, 12 h): the night cell sits nearest the pill there (up to 9.8 design px under its top edge), and
    // nothing of its text may be under it.
    {
        config::Config cfg = config::defaultConfig();   // factory location: default-location warning
        cfg.features.announcementBanner = true;
        cfg.announcementText = QStringLiteral("يُقام مجلس العزاء بعد صلاة المغرب والعشاء — الدعوة عامة");
        cfg.textSize = QStringLiteral("x-large");
        cfg.clockFormat = QStringLiteral("12");
        for (const QSize& size : goldenSizes()) {
            Scene s = scene(QStringLiteral("menu-faded"), cfg, baghdadUtc(2027, 1, 3, 10, 0), time::kTimeWarningOsOffsetDisagrees, wall::UpdateNote::None, true);
            s.textScale = 1.5;
            s.banner = true;
            s.logo = true;
            s.goldenSize = size;
            out.push_back(s);
        }
    }
    // M-G2 B16 (addendum section 5.2): the next block names a time that is not a prayer: between fajr and sunrise (sunrise next), and between maghrib and the
    // night's middle (midnight next). The label is the model's (WallState::nextLabel); in 1.0.4 it is always «الصلاة القادمة» (B16 moved to 1.0.5, ruling 871 A), so these scenes cover the block's place only.
    for (const QSize& size : goldenSizes()) {
        Scene s = scene(QStringLiteral("next-sunrise"), walltest::najafConfig(), baghdadUtc(2027, 3, 15, 5, 40));
        s.goldenSize = size;
        out.push_back(s);
    }
    for (const QSize& size : goldenSizes()) {
        Scene s = scene(QStringLiteral("next-midnight"), walltest::najafConfig(), baghdadUtc(2027, 3, 15, 21, 0));
        s.goldenSize = size;
        out.push_back(s);
    }
    // 1.0.6, the wall's question (PLAN-106 section 5): an ordinary 10:00 two days before an event (the scene "shahadah" is on 2027-01-03).
    for (const QSize& size : goldenSizes()) {
        Scene s = scene(QStringLiteral("near-event"), walltest::najafConfig(), baghdadUtc(2027, 1, 1, 10, 0));
        s.goldenSize = size;
        out.push_back(s);
    }
    // option (c) of the question: the strip on the ordinary wall too, whatever the days left (kEventStripDays leaves it out). A picture for the owner only.
    for (const QSize& size : goldenSizes()) {
        Scene s = scene(QStringLiteral("option-c-strip-always"), walltest::najafConfig(), baghdadUtc(2027, 3, 15, 10, 0));
        const auto up = events::upcomingEvents(*walltest::data().events, walltest::jafari(), common::CivilDate{2027, 3, 15});
        if (up.ok() && !up.value().empty()) {
            const events::UpcomingEvent& u = up.value().front();
            s.state.hasEvent = true;
            s.state.event.today = false;
            s.state.event.title = u.event.titleAr;
            s.state.event.honorific = wall::isHonorific(u.event.titleAr);
            s.state.event.daysLabel = wall::daysLabel(u.daysAway);
        }
        s.goldenSize = size;
        out.push_back(s);
    }
    // the clock is not set and no phone is paired (E Missed 3), and the last minutes of the day (W-4: the fajr cell shows tomorrow's)
    for (const QSize& size : goldenSizes()) {
        Scene s = scene(QStringLiteral("clock-unset-no-phone"), walltest::najafConfig(), baghdadUtc(2027, 3, 15, 10, 0), time::kTimeWarningBeforeBuild);
        s.phonePaired = false;
        s.goldenSize = size;
        out.push_back(s);
    }
    // 1.0.6, for the owner: the polished wall at 4K too (the ordinary day, an occasion, two days before one, and the most crowded wall at the largest text), and
    // the clock at a time of wide digits and at a one-digit hour, at every size.
    const QSize uhd(3840, 2160);
    const std::pair<const char*, common::UtcMs> days[] = {{"normal", baghdadUtc(2027, 3, 15, 10, 0)}, {"shahadah", baghdadUtc(2027, 1, 3, 10, 0)}, {"near-event", baghdadUtc(2027, 1, 1, 10, 0)}};
    for (const auto& [name, at] : days) {
        Scene s = scene(QString::fromLatin1(name), walltest::najafConfig(), at);
        s.goldenSize = uhd;
        out.push_back(s);
    }
    {
        config::Config cfg = config::defaultConfig();   // the scene "menu-faded": event today, three warning rows, the banner, the logo, the biggest text
        cfg.features.announcementBanner = true;
        cfg.announcementText = QStringLiteral("يُقام مجلس العزاء بعد صلاة المغرب والعشاء — الدعوة عامة");
        cfg.textSize = QStringLiteral("x-large");
        cfg.clockFormat = QStringLiteral("12");
        Scene s = scene(QStringLiteral("most-crowded"), cfg, baghdadUtc(2027, 1, 3, 10, 0), time::kTimeWarningOsOffsetDisagrees, wall::UpdateNote::None, true);
        s.textScale = 1.5;
        s.banner = true;
        s.logo = true;
        s.goldenSize = uhd;
        out.push_back(s);
    }
    const std::pair<const char*, common::UtcMs> times[] = {{"clock-1258", baghdadUtc(2027, 3, 15, 12, 58)}, {"clock-435", baghdadUtc(2027, 3, 15, 16, 35)}};
    for (const auto& [name, at] : times)
        for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), uhd}) {
            Scene s = scene(QString::fromLatin1(name), walltest::najafConfig(), at);
            s.goldenSize = size;
            out.push_back(s);
        }
    {
        Scene s = scene(QStringLiteral("after-midnight-time"), walltest::najafConfig(), baghdadUtc(2027, 3, 15, 23, 50));
        s.goldenSize = QSize(1366, 768);
        out.push_back(s);
    }
    // M-G2 B14 and ruling 383.1 (addendum section 5.2): times made of zeros, where the colon and the zeros have the same shape: the cells at ٥:٠٠ ص, ٦:٠٠ ص,
    // ١٢:٠٠ م, ٦:٠٠ م, ١٠:٠٠ م and the clock at ١٠:٠٠ (the normal scene's instant), at the three sizes, the smallest too.
    {
        const QString digits[] = {QStringLiteral("٥:٠٠"), QStringLiteral("٦:٠٠"), QStringLiteral("١٢:٠٠"), QStringLiteral("٦:٠٠"), QStringLiteral("١٠:٠٠")};
        const QString suffix[] = {QStringLiteral("ص"), QStringLiteral("ص"), QStringLiteral("م"), QStringLiteral("م"), QStringLiteral("م")};
        for (const QSize& size : goldenSizes()) {
            Scene s = scene(QStringLiteral("zeros"), walltest::najafConfig(), baghdadUtc(2027, 3, 15, 10, 0));
            for (int i = 0; i < s.state.cells.size() && i < 5; ++i) {
                s.state.cells[i].digits = digits[i];
                s.state.cells[i].suffix = suffix[i];
                s.state.cells[i].time = digits[i] + QLatin1Char(' ') + suffix[i];
            }
            s.goldenSize = size;
            out.push_back(s);
        }
    }
    return out;
}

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

QImage render(const Scene& scene, const QSize& size, QStringList* overflows, Drawn* drawn) {
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::black);
    wall::WallPainter painter;
    painter.setReportOverflow(overflows != nullptr || drawn != nullptr);
    if (scene.logo) painter.setLogo(testLogo());
    wall::LayoutInput in = wall::layoutInputFor(scene.state, size, scene.textScale, scene.banner, scene.logo);
    if (scene.clockMinDesignPx > 0) in.clockMinDesignPx = scene.clockMinDesignPx;
    if (scene.clockEmergencyDesignPx > 0) in.clockEmergencyDesignPx = scene.clockEmergencyDesignPx;
    painter.setClockColonStyle(scene.colon);
    painter.setPhonePaired(scene.phonePaired);
    const wall::WallLayout layout = wall::computeLayout(in);
    wall::BannerFrame banner;
    banner.visible = scene.banner;
    banner.text = scene.state.announcement;
    banner.phase = scene.bannerPhase;
    QPainter p(&img);
    const theme::Palette& pal = theme::paletteFor(scene.state.occasion);
    painter.paint(&p, scene.state, layout, pal, scene.textScale, banner);
    shell::paintMenuPill(&p, QRectF(shell::menuPillRect(size)), pal, theme::Metrics(size, scene.textScale), true);   // the chrome over the wall, as the window stacks it (its label follows the text size, as FloatingMenu::paintEvent)
    p.end();
    if (overflows) *overflows = painter.overflows();
    if (drawn) {
        drawn->layout = layout;
        drawn->inks = painter.inks();
    }
    return img;
}

}  // namespace wallscenes
