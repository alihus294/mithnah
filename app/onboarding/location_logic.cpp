#include "onboarding/location_logic.h"

#include <cmath>

#include "config/region_profile.h"

namespace mithnah::onboarding {

std::optional<double> parseDecimal(const QString& text) {
    QString ascii;
    bool sawDot = false;
    int digits = 0;
    for (const QChar c : text.trimmed()) {
        const ushort u = c.unicode();
        if (u >= '0' && u <= '9') {
            ascii += c;
            ++digits;
        } else if (u >= 0x0660 && u <= 0x0669) {
            ascii += QChar(static_cast<ushort>('0' + (u - 0x0660)));
            ++digits;
        } else if (u >= 0x06F0 && u <= 0x06F9) {
            ascii += QChar(static_cast<ushort>('0' + (u - 0x06F0)));
            ++digits;
        } else if (u == '.' || u == 0x066B || u == ',' || u == 0x060C) {
            if (sawDot) return std::nullopt;
            sawDot = true;
            ascii += QLatin1Char('.');
        } else if (u == '-' || u == 0x2212 || u == 0x2013) {
            if (!ascii.isEmpty()) return std::nullopt;
            ascii += QLatin1Char('-');
        } else if (u == '+') {
            if (!ascii.isEmpty()) return std::nullopt;
        } else if (u == 0x00B0 || u == 0x200E || u == 0x200F || u == 0x2066 || u == 0x2067 || u == 0x2068 || u == 0x2069) {
            continue;  // degree sign and bidi marks (the text is trimmed: a space inside the number is a mistake)
        } else {
            return std::nullopt;
        }
    }
    if (digits == 0) return std::nullopt;
    bool ok = false;
    const double v = ascii.toDouble(&ok);
    if (!ok || !std::isfinite(v)) return std::nullopt;
    return v;
}

std::optional<double> parseLatitude(const QString& text) {
    const auto v = parseDecimal(text);
    return v && *v >= -90.0 && *v <= 90.0 ? v : std::nullopt;
}

std::optional<double> parseLongitude(const QString& text) {
    const auto v = parseDecimal(text);
    return v && *v >= -180.0 && *v <= 180.0 ? v : std::nullopt;
}

QString isoUtc(const common::Clock& clock) {
    const common::CivilDateTime t = common::utcFieldsFromUtcMs(clock.read().utc);
    return QStringLiteral("%1-%2-%3T%4:%5:%6Z")
        .arg(t.date.y, 4, 10, QLatin1Char('0'))
        .arg(t.date.m, 2, 10, QLatin1Char('0'))
        .arg(t.date.d, 2, 10, QLatin1Char('0'))
        .arg(t.hour, 2, 10, QLatin1Char('0'))
        .arg(t.minute, 2, 10, QLatin1Char('0'))
        .arg(t.second, 2, 10, QLatin1Char('0'));
}

common::Status applyLocation(config::ConfigStore& store, const common::Clock& clock, const LocationChoice& choice, bool firstRun,
                             const prayer::RegionTable* regions) {
    const QString fixedAt = isoUtc(clock);
    const std::string method = (firstRun && regions) ? regions->defaultMethodFor(choice.lat, choice.lng) : std::string();
    const auto r = store.update(
        [&](config::Config& c) {
            c.location.lat = choice.lat;
            c.location.lng = choice.lng;
            c.location.name = choice.name;
            if (!choice.zone.isEmpty()) c.zone = choice.zone;
            c.locationSource = choice.source;
            c.locationFixedAt = fixedAt;
            c.locationAccuracyMeters.reset();  // a city or a typed point has no GPS accuracy
            if (firstRun) {
                if (!method.empty()) c.method = QString::fromStdString(method);
                c.onboardingCompleted = true;
            }
        },
        config::Origin::Wall);
    if (!r.ok()) return common::Status::failure(r.error().code, r.error().message);
    return common::Status();
}

common::Status skipOnboarding(config::ConfigStore& store) {
    const auto r = store.update([](config::Config& c) { c.onboardingCompleted = true; }, config::Origin::Wall);
    if (!r.ok()) return common::Status::failure(r.error().code, r.error().message);
    return common::Status();
}

void applyRegionDefault(config::Config& c) {
    const config::RegionProfile& r = config::buildRegion();
    if (std::abs(c.location.lat - r.lat) > 1e-9 || std::abs(c.location.lng - r.lng) > 1e-9) c.method = r.method;
    c.location.lat = r.lat;
    c.location.lng = r.lng;
    c.location.name = r.placeNameAr;
    c.zone = r.zone;
    c.locationAccuracyMeters.reset();
}

common::Status confirmDefaultLocation(config::ConfigStore& store, const common::Clock& clock) {
    const QString fixedAt = isoUtc(clock);
    const auto r = store.update(
        [&](config::Config& c) {
            applyRegionDefault(c);
            c.locationSource = QStringLiteral("city");
            c.locationFixedAt = fixedAt;
            c.onboardingCompleted = true;
        },
        config::Origin::Wall);
    if (!r.ok()) return common::Status::failure(r.error().code, r.error().message);
    return common::Status();
}

}  // namespace mithnah::onboarding
