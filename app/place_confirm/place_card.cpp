#include "place_confirm/place_card.h"

#include <QPainter>

#include <algorithm>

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
    QString t = text::toArabicIndic(text::hourMinute(h, minute));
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
    const common::UtcMs at[] = {day.value().fajr, day.value().sunrise, day.value().dhuhr, day.value().maghrib};   // of the wall's own times only (ruling 896)
    const Str names[] = {Str::Fajr, Str::Sunrise, Str::Dhuhr, Str::Maghrib};
    for (int i = 0; i < 4; ++i) {
        const common::CivilDateTime w = zone.value().wallAt(at[i]);
        card.times.push_back({str(names[i]), clockWords(w.hour, w.minute, twelve)});
    }
    return card;
}

namespace {

CardLayout measureCard(const kit::Look& look, const QRect& room, const Card& card, const QString& note, double spacing, double lineScale, double timeScale) {
    CardLayout l;
    l.spacing = spacing;
    l.lineScale = lineScale;
    l.timeScale = timeScale;
    const int pad = look.px(14);
    // between the closest spacing (spacing 0) and the normal one (1)
    const auto eased = [spacing](int close, int normal) { return close + qRound((normal - close) * spacing); };
    const int left = room.left() + pad * 2;
    const int width = room.width() - pad * 4;
    int y = room.top() + pad;   // in every form: the name never meets the edge
    l.contentBottom = y;
    // one row: at the normal spacing as high as `loose`, at the closest as high as the ink of its own words
    const auto row = [&](QRect& out, kit::InkSpan& ink, double design, const QStringList& words, int loose, int gapAfter) {
        ink = kit::inkSpan(look, design, words);
        const int h = eased(ink.height(), loose);
        out = QRect(left, y, width, h);
        l.contentBottom = y + h;
        y += h + eased(look.px(4), gapAfter);
    };
    const double title = theme::type::kTitle * lineScale;
    const double line = kCardLine * lineScale;
    row(l.name, l.nameInk, title, {card.name}, kit::linePitch(look, title), look.px(6));
    if (!card.coordinates.isEmpty())   // only a point somebody typed, pasted or proposed (ruling 204)
        row(l.coords, l.coordsInk, line, {str(Str::Coords), card.coordinates}, kit::linePitch(look, line) + look.px(4), 0);
    if (!card.nearLine.isEmpty()) row(l.nearLine, l.nearInk, line, {card.nearLine}, kit::linePitch(look, line) + look.px(4), 0);
    if (!card.times.isEmpty() || card.clockUnset) {
        y += eased(0, look.px(8));
        // close rows: the pitch of a line allows for tall marks that none of these words has
        const int headingH = look.textPx(56 * lineScale);
        if (card.clockUnset) {
            row(l.heading, l.headingInk, line, {str(Str::ClockUnset)}, headingH, 0);
        } else {
            row(l.heading, l.headingInk, kCardNote * lineScale, {str(Str::TimesToday)}, headingH, look.px(8));
            QStringList names, values;
            for (const TimeCell& t : card.times) {
                names << t.name;
                values << t.time;
            }
            row(l.names, l.namesInk, kTimeNameDesignPx * timeScale, names, look.textPx(58 * timeScale), 0);
            row(l.values, l.valuesInk, kTimeValueDesignPx * timeScale, values, look.textPx(64 * timeScale), 0);
        }
    }
    if (!note.isEmpty()) {
        y = l.contentBottom + eased(look.px(4), look.px(12));
        const int h = kit::blockHeight(note, kit::style(look, theme::type::kBody * lineScale, look.pal.textSecondary, Qt::AlignHCenter), width);
        l.note = QRect(left, y, width, h);
        l.contentBottom = y + h;
    }
    l.card = QRect(room.left(), room.top(), room.width(), l.contentBottom + eased(look.px(6), pad) - room.top());
    return l;
}

}  // namespace

CardLayout layoutCard(const kit::Look& look, const QRect& room, const Card& card, const QString& note) {
    CardLayout l = measureCard(look, room, card, note, 1, 1, 1);
    if (l.card.height() <= room.height()) return l;
    // ruling 203: the times are not shrunk under 28 px on the screen
    // the small addition: textPx truncates, and 40 * (28.0 / 40) may come out as 27.999...
    const double timeFloor = std::min(1.0, (28.0 + 1e-6) / look.textPx(kTimeValueDesignPx));
    l = measureCard(look, room, card, note, 0, 1, 1);
    if (l.card.height() <= room.height()) {
        // the loosest spacing that fits (the height grows with the spacing): `low` fits, `high` does not
        double low = 0, high = 1;
        for (int i = 0; i < 10; ++i) {
            const double mid = (low + high) / 2;
            const CardLayout at = measureCard(look, room, card, note, mid, 1, 1);
            if (at.card.height() <= room.height()) {
                low = mid;
                l = at;
            } else {
                high = mid;
            }
        }
        return l;
    }
    // too high even with the closest rows: the sizes of the lines give way
    for (int step = 1; step <= 10 && l.card.height() > room.height(); ++step) {
        const double scale = 1.0 - 0.05 * step;
        l = measureCard(look, room, card, note, 0, scale, std::max(scale, timeFloor));
    }
    return l;
}

void paintCard(QPainter* p, const kit::Look& look, const QRect& room, const Card& card, const QString& note) {
    const CardLayout l = layoutCard(look, room, card, note);
    kit::drawCard(p, look, l.card);
    const auto line = [&](const QRect& r, const kit::InkSpan& ink, const QString& s, const text::TextStyle& st) {
        if (l.spacing < 1)   // closer than normal: the ink of the words stands in the middle of its row
            kit::drawInkLine(p, r.translated(0, (r.height() - ink.height()) / 2), s, st, ink);
        else
            kit::drawLine(p, r, s, st);
    };
    const double size = kCardLine * l.lineScale;
    text::TextStyle nameStyle = kit::style(look, theme::type::kTitle * l.lineScale, look.pal.accentBright, Qt::AlignHCenter);
    nameStyle.weight = text::kStrong;
    line(l.name, l.nameInk, card.name, nameStyle);
    if (!l.coords.isEmpty()) {
        line(l.coords, l.coordsInk, str(Str::Coords), kit::style(look, size, look.pal.textMuted, Qt::AlignRight));
        line(l.coords, l.coordsInk, card.coordinates, kit::style(look, size, look.pal.textPrimary, Qt::AlignLeft));
    }
    if (!l.nearLine.isEmpty()) line(l.nearLine, l.nearInk, card.nearLine, kit::style(look, size, look.pal.accentBright, Qt::AlignHCenter));
    if (card.clockUnset) {
        line(l.heading, l.headingInk, str(Str::ClockUnset), kit::style(look, size, look.pal.textPrimary, Qt::AlignHCenter));
    } else if (!card.times.isEmpty()) {
        line(l.heading, l.headingInk, str(Str::TimesToday), kit::style(look, kCardNote * l.lineScale, look.pal.textMuted, Qt::AlignHCenter));
        const int cellW = l.names.width() / static_cast<int>(card.times.size());
        const text::TextStyle nameCell = kit::style(look, kTimeNameDesignPx * l.timeScale, look.pal.textPrimary, Qt::AlignHCenter);
        const text::TextStyle valueCell = kit::style(look, kTimeValueDesignPx * l.timeScale, look.pal.textPrimary, Qt::AlignHCenter);
        for (int i = 0; i < card.times.size(); ++i) {
            const int x = l.names.right() + 1 - (i + 1) * cellW;   // the first prayer at the right
            line(QRect(x, l.names.top(), cellW, l.names.height()), l.namesInk, card.times[i].name, nameCell);
            line(QRect(x, l.values.top(), cellW, l.values.height()), l.valuesInk, card.times[i].time, valueCell);
        }
    }
    if (!l.note.isEmpty())
        kit::drawBlock(p, l.note, note, kit::style(look, theme::type::kBody * l.lineScale, look.pal.textSecondary, Qt::AlignHCenter));
}

}  // namespace mithnah::place_confirm
