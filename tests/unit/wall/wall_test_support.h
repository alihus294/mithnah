// Shared helpers of the wall tests: the real content data (events, regions, bundled zones), a Najaf config, instants written as local
// Asia/Baghdad wall times (UTC+3, no DST), and a Moment from a UTC instant.
#pragma once

#include <QString>
#include <QtTest>

#include <memory>

#include "common/civil_date.h"
#include "config/schema.h"
#include "hijri/hijri_calendar.h"
#include "time/zone.h"
#include "wall/wall_data.h"
#include "wall/wall_model.h"

namespace walltest {

using namespace mithnah;

inline const wall::WallData& data() {
    static const wall::WallData d = wall::loadWallData(QStringLiteral(MITHNAH_CONTENT_DIR));
    return d;
}

inline const time::Zone& baghdad() {
    static const time::Zone z = [] {
        auto r = time::loadZone(data().tzDir, QStringLiteral("Asia/Baghdad"));
        if (!r.ok()) qFatal("cannot load Asia/Baghdad from %s", qPrintable(data().tzDir));
        return r.value();
    }();
    return z;
}

inline const hijri::HijriCalendar& jafari() {
    static const hijri::HijriCalendar c = [] {
        auto r = hijri::HijriCalendar::create(hijri::CalendarId::Jafari);
        if (!r.ok()) qFatal("calendar");
        return r.value();
    }();
    return c;
}

/// A mosque in Najaf that chose its location (so no default-location warning), 12 h clock, Jafari method.
inline config::Config najafConfig() {
    config::Config c = config::defaultConfig();
    c.onboardingCompleted = true;
    c.locationSource = QStringLiteral("city");
    c.mosqueName = QStringLiteral("مسجد الإمام علي");
    return c;
}

/// UTC instant of a Baghdad wall time.
inline common::UtcMs baghdadUtc(int y, int m, int d, int hh, int mm, int ss = 0, int ms = 0) {
    common::CivilDateTime t;
    t.date = common::CivilDate{y, m, d};
    t.hour = hh;
    t.minute = mm;
    t.second = ss;
    t.millisecond = ms;
    return common::plusMs(common::utcMsFromUtcFields(t), -3 * common::kMsPerHour);
}

inline wall::Moment momentAt(common::UtcMs utc, unsigned warnings = 0) {
    wall::Moment m;
    m.utc = utc;
    m.wall = baghdad().wallAt(utc);
    m.offsetSeconds = baghdad().offsetSecondsAt(utc);
    m.warnings = warnings;
    return m;
}

inline wall::WallContext contextFor(const config::Config& cfg) {
    wall::WallContext ctx;
    ctx.config = cfg;
    ctx.data = &data();
    ctx.calendar = &jafari();
    ctx.zone = &baghdad();
    return ctx;
}

}  // namespace walltest
