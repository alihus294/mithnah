#include "place_confirm/place_card.h"

#include <QPainter>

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
QString clockWords(int hour, int minute, bool twelve) {
    const int h = twelve ? (hour % 12 == 0 ? 12 : hour % 12) : hour;
    QString t = text::arabicIndicPadded(h, 2) + QStringLiteral(":") + text::arabicIndicPadded(minute, 2);
    if (twelve) t += QLatin1Char(' ') + str(hour < 12 ? Str::Am : Str::Pm);
    return t;
}
}  // namespace

// The times are computed here with the same service the wall uses, so a wrong point shows as wrong times before it is saved.
Card buildCard(const PointInput& point, const Sources& sources, const config::Config& c, common::UtcMs now) {
    Card card;
    card.name = point.name;
    card.country = shell::place::countryNameAr(point.countryIso);
    card.coordinates = shell::place::coordinatesText(point.lat, point.lng);
    const QString tzDir = sources.tzDir.isEmpty() ? shell::place::defaultTzDir() : sources.tzDir;
    const QString zoneId = point.zone.isEmpty() ? c.zone : point.zone;
    card.zone = shell::place::zoneValue(zoneId, tzDir, now);
    if (point.showNear) {
        card.near = geo::nearestPlace(point.lat, point.lng, sources.cities, config::buildRegion().places);
        if (card.near) card.nearLine = nearLineText(*card.near);
    }
    std::string method = c.method.toStdString();
    if (point.regionalMethod && sources.regions) method = sources.regions->defaultMethodFor(point.lat, point.lng);
    if (method == "Auto" && !sources.regions) return card;
    auto zone = time::loadZone(tzDir, zoneId);
    if (!zone.ok()) return card;
    prayer::DayRequest r;
    r.latitude = point.lat;
    r.longitude = point.lng;
    r.date = zone.value().wallAt(now).date;
    r.method = method;
    r.madhab = c.madhab == QLatin1String("Hanafi") ? prayer::adhan::Madhab::Hanafi : prayer::adhan::Madhab::Shafi;
    r.adjustments.fajr = c.adjustmentsMinutes[0];
    r.adjustments.sunrise = c.adjustmentsMinutes[1];
    r.adjustments.dhuhr = c.adjustmentsMinutes[2];
    r.adjustments.asr = c.adjustmentsMinutes[3];
    r.adjustments.maghrib = c.adjustmentsMinutes[4];
    r.adjustments.isha = c.adjustmentsMinutes[5];
    r.maghribDelayMinutes = c.maghribDelayMinutes;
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

void paintCard(QPainter* p, const kit::Look& look, const QRect& rect, const Card& card) {
    const int pad = look.px(14);
    kit::drawCard(p, look, rect);
    // compact on purpose: the place, its facts, the «قرب» line and the five times all fit a 720 px screen
    const QRect inner = rect.adjusted(pad * 2, pad, -pad * 2, -pad);
    int y = inner.top();
    auto line = [&](const QString& label, const QString& value) {
        const int h = kit::linePitch(look, 34) + look.px(4);
        kit::drawLine(p, QRect(inner.left(), y, inner.width(), h), label, kit::style(look, 34, look.pal.textMuted, Qt::AlignRight));
        kit::drawLine(p, QRect(inner.left(), y, inner.width(), h), value, kit::style(look, 34, look.pal.textPrimary, Qt::AlignLeft));
        y += h;
    };
    kit::drawLine(p, QRect(inner.left(), y, inner.width(), kit::linePitch(look, theme::type::kTitle)), card.name,
                  kit::style(look, theme::type::kTitle, look.pal.accentBright, Qt::AlignHCenter));
    y += kit::linePitch(look, theme::type::kTitle) + look.px(6);
    // ruling 152: no code, no zone id, no Latin comma; a country the table does not know has no line
    if (!card.country.isEmpty()) line(str(Str::Country), card.country);
    line(str(Str::Coords), card.coordinates);
    if (!card.zone.isEmpty()) line(str(Str::Zone), card.zone);
    if (!card.nearLine.isEmpty()) {
        const int h = kit::linePitch(look, 34) + look.px(4);
        kit::drawLine(p, QRect(inner.left(), y, inner.width(), h), card.nearLine, kit::style(look, 34, look.pal.accentBright, Qt::AlignHCenter));
        y += h;
    }
    if (card.times.isEmpty()) return;
    y += look.px(4);
    const int th = look.px(44);   // tight rows: the pitch of a line allows for tall marks that none of these words has
    kit::drawLine(p, QRect(inner.left(), y, inner.width(), th), str(Str::TimesToday), kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter));
    y += th + look.px(10);
    const int cellW = inner.width() / card.times.size();
    const int nh = look.px(44);
    const int vh = look.px(52);
    for (int i = 0; i < card.times.size(); ++i) {
        const int x = inner.right() + 1 - (i + 1) * cellW;   // the first prayer at the right
        kit::drawLine(p, QRect(x, y, cellW, nh), card.times[i].name, kit::style(look, theme::type::kSmall, look.pal.textSecondary, Qt::AlignHCenter));
        kit::drawLine(p, QRect(x, y + nh, cellW, vh), card.times[i].time, kit::style(look, 34, look.pal.textPrimary, Qt::AlignHCenter));
    }
}

}  // namespace mithnah::place_confirm
