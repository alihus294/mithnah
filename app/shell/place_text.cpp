#include "shell/place_text.h"

#include <QCoreApplication>
#include <QDir>

#include <cstdlib>

#include "text/arabic_digits.h"
#include "time/zone.h"

namespace mithnah::shell::place {

QString zoneOffsetText(int offsetSeconds) {
    const int minutes = (std::abs(offsetSeconds) + 30) / 60;   // offsets are whole minutes in the rules; round anything odd
    const int h = minutes / 60, m = minutes % 60;
    QString number = text::toArabicIndic(QString::number(h));
    if (m != 0) number += QLatin1Char(':') + text::toArabicIndic(QStringLiteral("%1").arg(m, 2, 10, QLatin1Char('0')));
    const QString sign = (offsetSeconds < 0 && minutes != 0) ? QStringLiteral("-") : QStringLiteral("+");
    return QStringLiteral("غرينتش ") + sign + number;   // plain right-to-left: read from the right it is the word, the sign, the digits
}

QString zoneValue(const QString& zoneId, const QString& tzDir, common::UtcMs now) {
    if (zoneId.isEmpty() || tzDir.isEmpty()) return QString();
    const auto zone = time::loadZone(tzDir, zoneId);
    if (!zone.ok()) return QString();
    return zoneOffsetText(zone.value().offsetSecondsAt(now));
}

QString zoneLine(const QString& zoneId, const QString& tzDir, common::UtcMs now) {
    const QString v = zoneValue(zoneId, tzDir, now);
    return v.isEmpty() ? QString() : QStringLiteral("التوقيت: ") + v;
}

QString coordinatesText(double lat, double lng) {
    auto one = [](double v) { return text::toArabicIndic(QString::number(v, 'f', 4)).replace(QLatin1Char('.'), QChar(0x066B)); };
    return QStringLiteral("العرض ") + one(lat) + QStringLiteral("، الطول ") + one(lng);
}

QString countryNameAr(const QString& isoCode) {
    Q_UNUSED(isoCode);
    return QString();   // the generated table arrives with the CLDR data (tools/content/build-country-names.py)
}

QString defaultTzDir() {
    const QString env = qEnvironmentVariable("MITHNAH_CONTENT_DIR");
    const QString content = !env.isEmpty() ? QDir::cleanPath(env) : QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/content"));
    return content + QStringLiteral("/tz");
}

}  // namespace mithnah::shell::place
