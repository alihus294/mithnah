#include "place_confirm/place_card.h"

#include <QPainter>

#include "config/day.h"
#include "config/region_profile.h"
#include "place_confirm/strings_ar.h"
#include "prayer/prayer_service.h"
#include "shell/place_text.h"
#include "text/arabic_digits.h"
#include "theme/tokens.h"
#include "time/zone.h"

namespace mithnah::place_confirm {

namespace kit = mithnah::settings::kit;

QString kmText(double km) {
    const QString n = km < 10 ? QString::number(km, 'f', 1) : QString::number(qRound(km));
    return text::toArabicIndic(n).replace(QLatin1Char('.'), QChar(0x066B));
}

QString nearLineText(const geo::NearPlace& near) {
    QString name = near.nameAr;
    bool latin = false;
    for (const QChar ch : name) latin = latin || (ch.unicode() < 0x250 && ch.isLetter());
    if (latin) name = QChar(0x2066) + name + QChar(0x2069);   // a city with no Arabic name keeps its letters in order
    return str(Str::NearLine).arg(name, kmText(near.distanceKm));
}

namespace {
constexpr double kCardLine = 40;    // the card's lines (design px at 1920x1080)
constexpr double kCardNote = 34;    // the heading of the times
QString clockWords(int hour, int minute, bool twelve) {
    const int h = twelve ? (hour % 12 == 0 ? 12 : hour % 12) : hour;
    QString t = text::arabicIndicPadded(h, 2) + QStringLiteral(":") + text::arabicIndicPadded(minute, 2);
    if (twelve) t += QLatin1Char(' ') + str(hour < 12 ? Str::Am : Str::Pm);
    return t;
}
}  // namespace

// The times are computed here with the same service the wall uses, so a wrong point shows as wrong times before it is saved.
Card buildCard(const PointInput& point, const Sources& sources, const config::Config& c, common::UtcMs now, time::TimeTrust trust) {
    Card card;
    card.name = point.name;
    if (point.showNear) card.coordinates = shell::place::coordinatesText(point.lat, point.lng);
    const QString tzDir = sources.tzDir.isEmpty() ? shell::place::defaultTzDir() : sources.tzDir;
    const QString zoneId = point.zone.isEmpty() ? c.zone : point.zone;
    if (point.showNear) {
        card.near = geo::nearestPlace(point.lat, point.lng, sources.cities, config::buildRegion().places);
        if (card.near) card.nearLine = nearLineText(*card.near);
    }
    std::string method = c.method.toStdString();
    if (point.regionalMethod && sources.regions) method = sources.regions->defaultMethodFor(point.lat, point.lng);
    if (method == "Auto" && !sources.regions) return card;
    auto zone = time::loadZone(tzDir, zoneId);
    if (!zone.ok()) return card;
    if (trust == time::TimeTrust::Unset) {   // a date from before this build gives the times of another year's day
        card.clockUnset = true;
        return card;
    }
    prayer::DayRequest r = config::prayerRequestFor(c, zone.value().wallAt(now).date);   // the wall's own, for the point on the card
    r.latitude = point.lat;
    r.longitude = point.lng;
    r.method = method;
    static const prayer::RegionTable noRegions;
    const auto day = prayer::calculateDay(r, sources.regions ? *sources.regions : noRegions);
    if (!day.ok()) return card;   // no times at this latitude: the card simply has no times row
    const bool twelve = c.clockFormat != QLatin1String("24");
    const common::UtcMs at[5] = {day.value().fajr, day.value().dhuhr, day.value().asr, day.value().maghrib, day.value().isha};
    const Str names[5] = {Str::Fajr, Str::Dhuhr, Str::Asr, Str::Maghrib, Str::Isha};
    for (int i = 0; i < 5; ++i) {
        const common::CivilDateTime w = zone.value().wallAt(at[i]);
        card.times.push_back({str(names[i]), clockWords(w.hour, w.minute, twelve)});
    }
    return card;
}

int paintCard(QPainter* p, const kit::Look& look, const QRect& rect, const Card& card) {
    const int pad = look.px(14);
    kit::drawCard(p, look, rect);
    const QRect inner = rect.adjusted(pad * 2, pad, -pad * 2, -pad);
    int y = inner.top();
    text::TextStyle nameStyle = kit::style(look, theme::type::kTitle, look.pal.accentBright, Qt::AlignHCenter);
    nameStyle.weight = text::kStrong;
    kit::drawLine(p, QRect(inner.left(), y, inner.width(), kit::linePitch(look, theme::type::kTitle)), card.name, nameStyle);
    y += kit::linePitch(look, theme::type::kTitle) + look.px(6);
    if (!card.coordinates.isEmpty()) {   // only a point somebody typed, pasted or proposed (ruling 204)
        const int h = kit::linePitch(look, kCardLine) + look.px(4);
        kit::drawLine(p, QRect(inner.left(), y, inner.width(), h), str(Str::Coords), kit::style(look, kCardLine, look.pal.textMuted, Qt::AlignRight));
        kit::drawLine(p, QRect(inner.left(), y, inner.width(), h), card.coordinates, kit::style(look, kCardLine, look.pal.textPrimary, Qt::AlignLeft));
        y += h;
    }
    if (!card.nearLine.isEmpty()) {
        const int h = kit::linePitch(look, kCardLine) + look.px(4);
        kit::drawLine(p, QRect(inner.left(), y, inner.width(), h), card.nearLine, kit::style(look, kCardLine, look.pal.accentBright, Qt::AlignHCenter));
        y += h;
    }
    if (card.times.isEmpty() && !card.clockUnset) return y;
    y += look.px(8);
    // ruling 203: the times are 40 design px (about 29 px on a 720p screen), names in the normal text colour
    const int th = look.textPx(56);   // tight rows: the pitch of a line allows for tall marks that none of these words has
    if (card.clockUnset) {
        kit::drawLine(p, QRect(inner.left(), y, inner.width(), th), str(Str::ClockUnset), kit::style(look, kCardLine, look.pal.textPrimary, Qt::AlignHCenter));
        return y + th;
    }
    kit::drawLine(p, QRect(inner.left(), y, inner.width(), th), str(Str::TimesToday), kit::style(look, kCardNote, look.pal.textMuted, Qt::AlignHCenter));
    y += th + look.px(8);
    const int cellW = inner.width() / card.times.size();
    const int nh = look.textPx(58);
    const int vh = look.textPx(64);
    for (int i = 0; i < card.times.size(); ++i) {
        const int x = inner.right() + 1 - (i + 1) * cellW;   // the first prayer at the right
        kit::drawLine(p, QRect(x, y, cellW, nh), card.times[i].name, kit::style(look, kTimeNameDesignPx, look.pal.textPrimary, Qt::AlignHCenter));
        kit::drawLine(p, QRect(x, y + nh, cellW, vh), card.times[i].time, kit::style(look, kTimeValueDesignPx, look.pal.textPrimary, Qt::AlignHCenter));
    }
    return y + nh + vh;
}

}  // namespace mithnah::place_confirm
