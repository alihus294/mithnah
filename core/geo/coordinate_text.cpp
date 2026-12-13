#include "geo/coordinate_text.h"

#include <QRegularExpression>
#include <QStringList>
#include <QUrl>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

namespace mithnah::geo {

namespace {

using Answer = common::Result<LatLng>;

Answer fail(const char* code, const std::string& why) { return common::Error{code, why}; }

constexpr int kMaxInputChars = 512;  // after trimming; a map link with every parameter stays well below it

const QString kOlcAlphabet = QStringLiteral("23456789CFGHJMPQRVWX");

/// Arabic-Indic and Extended Arabic-Indic digits to ASCII, the Arabic decimal and separators to '.' and ',', the minus sign to '-',
/// bidi controls removed.
QString normalised(const QString& in) {
    QString out;
    out.reserve(in.size());
    for (QChar ch : in) {
        const ushort u = ch.unicode();
        if (u >= 0x0660 && u <= 0x0669) out.append(QChar('0' + (u - 0x0660)));
        else if (u >= 0x06F0 && u <= 0x06F9) out.append(QChar('0' + (u - 0x06F0)));
        else if (u == 0x066B) out.append(QLatin1Char('.'));
        else if (u == 0x060C || u == 0x066C) out.append(QLatin1Char(','));
        else if (u == 0x2212) out.append(QLatin1Char('-'));
        else if (u == 0x061C || u == 0x200E || u == 0x200F || (u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069) || u == 0xFEFF) continue;
        else if (u == 0x00A0) out.append(QLatin1Char(' '));
        else out.append(ch);
    }
    return out.trimmed();
}

Answer checked(double lat, double lng, const QString& from) {
    if (!std::isfinite(lat) || !std::isfinite(lng) || lat < -90 || lat > 90 || lng < -180 || lng > 180)
        return fail(errors::kOutOfRange, "outside latitude/longitude range: " + from.left(80).toStdString());
    return LatLng{lat, lng};
}

/// "lat,lng" (optionally "loc:" first, spaces or a '+' around the comma, anything after the pair ignored), or nothing.
std::optional<LatLng> pairIn(const QString& value) {
    static const QRegularExpression re(QStringLiteral("^\\s*(?:loc:)?\\s*([-+]?\\d{1,3}(?:\\.\\d+)?)\\s*[,+ ]\\s*\\+?([-+]?\\d{1,3}(?:\\.\\d+)?)(?![\\d.])"),
                                       QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = re.match(value);
    if (!m.hasMatch()) return std::nullopt;
    return LatLng{m.captured(1).toDouble(), m.captured(2).toDouble()};
}

bool isShortLinkHost(const QString& host, const QString& path) {
    // Written with a leading '.' (compared with "." + host): a bare "goo.gl" would read as an error code to the catalogue's scan.
    static const QStringList hosts = {QStringLiteral(".goo.gl"),     QStringLiteral(".maps.app.goo.gl"), QStringLiteral(".g.co"),
                                      QStringLiteral(".bit.ly"),     QStringLiteral(".tinyurl.com"),     QStringLiteral(".t.co"),
                                      QStringLiteral(".maps.apple"), QStringLiteral(".apple.co"),        QStringLiteral(".share.google"),
                                      QStringLiteral(".ow.ly"),      QStringLiteral(".is.gd")};
    QString h = host.toLower();
    if (h.startsWith(QLatin1String("www."))) h = h.mid(4);
    h.prepend(QLatin1Char('.'));
    if (hosts.contains(h)) return true;
    if ((h == QLatin1String(".osm.org") || h == QLatin1String(".openstreetmap.org")) && path.startsWith(QLatin1String("/go/"))) return true;
    if (h == QLatin1String(".waze.com") && path.startsWith(QLatin1String("/ul/h"))) return true;
    return false;
}

Answer fromGeoUri(const QString& t) {
    // geo:<lat>,<lng>[,<alt>][;params][?q=<lat>,<lng>(label)]
    const QString body = t.mid(4);
    const int q = body.indexOf(QLatin1Char('?'));
    const QString path = (q < 0 ? body : body.left(q)).section(QLatin1Char(';'), 0, 0);
    const QString query = q < 0 ? QString() : QUrl::fromPercentEncoding(body.mid(q + 1).toUtf8());
    std::optional<LatLng> fromQuery;
    for (const QString& kv : query.split(QLatin1Char('&'))) {
        if (kv.startsWith(QLatin1String("q="), Qt::CaseInsensitive)) fromQuery = pairIn(kv.mid(2));
    }
    const std::optional<LatLng> fromPath = pairIn(path);
    // geo:0,0?q=... is how Android shares a searched place: the query holds the point.
    if (fromQuery && (!fromPath || (fromPath->lat == 0 && fromPath->lng == 0))) return checked(fromQuery->lat, fromQuery->lng, t);
    if (fromPath) return checked(fromPath->lat, fromPath->lng, t);
    return fail(errors::kNoCoordinates, "geo: link without coordinates");
}

Answer fromLink(const QString& raw) {
    QString t = raw;
    if (!t.contains(QLatin1String("://"))) t.prepend(QLatin1String("https://"));
    const int hostStart = t.indexOf(QLatin1String("://")) + 3;
    int hostEnd = t.size();
    for (QChar stop : {QLatin1Char('/'), QLatin1Char('?'), QLatin1Char('#')}) {
        const int i = t.indexOf(stop, hostStart);
        if (i >= 0 && i < hostEnd) hostEnd = i;
    }
    const QString host = t.mid(hostStart, hostEnd - hostStart);
    const QString rest = t.mid(hostEnd);
    const QString restDecoded = QUrl::fromPercentEncoding(rest.toUtf8());
    const int qi = restDecoded.indexOf(QLatin1Char('?'));
    const int hi = restDecoded.indexOf(QLatin1Char('#'));
    const QString path = restDecoded.left(qi >= 0 ? qi : (hi >= 0 ? hi : restDecoded.size()));
    if (isShortLinkHost(host, path)) return fail(errors::kShortLink, "short link needs the internet: " + host.toStdString());

    // 1. Google's exact pin.
    static const QRegularExpression pin(QStringLiteral("!3d([-+]?\\d{1,3}(?:\\.\\d+)?)!4d([-+]?\\d{1,3}(?:\\.\\d+)?)"));
    if (const QRegularExpressionMatch m = pin.match(restDecoded); m.hasMatch()) return checked(m.captured(1).toDouble(), m.captured(2).toDouble(), raw);

    // 2. A query value that is a pair; 3. OpenStreetMap's marker.
    const QString query = qi >= 0 ? restDecoded.mid(qi + 1, hi > qi ? hi - qi - 1 : -1) : QString();
    QString mlat;
    QString mlon;
    static const QStringList pairKeys = {QStringLiteral("q"),     QStringLiteral("query"),       QStringLiteral("ll"),
                                         QStringLiteral("sll"),   QStringLiteral("coordinate"),  QStringLiteral("daddr"),
                                         QStringLiteral("destination"), QStringLiteral("center"), QStringLiteral("saddr")};
    std::optional<LatLng> best;
    int bestRank = pairKeys.size();
    for (const QString& kv : query.split(QLatin1Char('&'))) {
        const int eq = kv.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        const QString k = kv.left(eq).toLower();
        const QString v = kv.mid(eq + 1);
        if (k == QLatin1String("mlat")) mlat = v;
        if (k == QLatin1String("mlon") || k == QLatin1String("mlng")) mlon = v;
        const int rank = pairKeys.indexOf(k);
        if (rank >= 0 && rank < bestRank) {
            if (const std::optional<LatLng> p = pairIn(v)) {
                best = p;
                bestRank = rank;
            }
        }
    }
    if (best) return checked(best->lat, best->lng, raw);
    static const QRegularExpression num(QStringLiteral("^[-+]?\\d{1,3}(?:\\.\\d+)?$"));
    if (num.match(mlat).hasMatch() && num.match(mlon).hasMatch()) return checked(mlat.toDouble(), mlon.toDouble(), raw);

    // 4. "@lat,lng" (Google's view centre); 5. "/search/lat,lng" or "/place/lat,lng".
    static const QRegularExpression at(QStringLiteral("@([-+]?\\d{1,3}(?:\\.\\d+)?),([-+]?\\d{1,3}(?:\\.\\d+)?)"));
    if (const QRegularExpressionMatch m = at.match(path); m.hasMatch()) return checked(m.captured(1).toDouble(), m.captured(2).toDouble(), raw);
    static const QRegularExpression seg(QStringLiteral("/(?:search|place)/([^/]+)"));
    if (const QRegularExpressionMatch m = seg.match(path); m.hasMatch()) {
        if (const std::optional<LatLng> p = pairIn(m.captured(1).replace(QLatin1Char('+'), QLatin1Char(' ')))) return checked(p->lat, p->lng, raw);
    }

    // 6. OpenStreetMap's "#map=zoom/lat/lng".
    static const QRegularExpression osm(QStringLiteral("#map=\\d+(?:\\.\\d+)?/([-+]?\\d{1,3}(?:\\.\\d+)?)/([-+]?\\d{1,3}(?:\\.\\d+)?)"));
    if (const QRegularExpressionMatch m = osm.match(restDecoded); m.hasMatch()) return checked(m.captured(1).toDouble(), m.captured(2).toDouble(), raw);

    return fail(errors::kNoCoordinates, "link without coordinates: " + host.toStdString());
}

/// Degrees-minutes-seconds with hemisphere letters, both coordinates: 25°21'52.8"N 49°35'15.5"E (order free; the letters decide).
std::optional<Answer> fromDms(const QString& t) {
    static const QRegularExpression re(
        QStringLiteral("(\\d{1,3})\\s*°\\s*(\\d{1,2})\\s*['′’]\\s*(?:(\\d{1,2}(?:\\.\\d+)?)\\s*(?:\"|″|''|”)?)?\\s*([NSEW])"),
        QRegularExpression::CaseInsensitiveOption);
    std::optional<double> lat;
    std::optional<double> lng;
    int count = 0;
    for (QRegularExpressionMatchIterator it = re.globalMatch(t); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        ++count;
        const double minutes = m.captured(2).toDouble();
        const double seconds = m.captured(3).toDouble();
        if (minutes >= 60 || seconds >= 60) return fail(errors::kOutOfRange, "minutes and seconds are below 60");
        double v = m.captured(1).toDouble() + minutes / 60.0 + seconds / 3600.0;
        const QChar h = m.captured(4).at(0).toUpper();
        if (h == QLatin1Char('S') || h == QLatin1Char('W')) v = -v;
        if (h == QLatin1Char('N') || h == QLatin1Char('S')) lat = v;
        else lng = v;
    }
    if (count == 0) return std::nullopt;
    if (count != 2 || !lat || !lng) return fail(errors::kNoCoordinates, "degrees/minutes/seconds need one latitude and one longitude");
    return checked(*lat, *lng, t);
}

/// Two decimal numbers, with optional degree signs and hemisphere letters.
Answer fromNumbers(const QString& t) {
    static const QRegularExpression re(QStringLiteral("([-+]?\\d+(?:\\.\\d+)?)\\s*°?\\s*([NSEW](?![A-Z]))?"),
                                       QRegularExpression::CaseInsensitiveOption);
    struct Num {
        double v;
        QChar hemi;
    };
    QVector<Num> nums;
    for (QRegularExpressionMatchIterator it = re.globalMatch(t); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        nums.push_back({m.captured(1).toDouble(), m.captured(2).isEmpty() ? QChar() : m.captured(2).at(0).toUpper()});
    }
    // Only separators and degree/hemisphere marks may stand between and around the two numbers.
    static const QRegularExpression shape(
        QStringLiteral("^\\s*[-+]?\\d+(?:\\.\\d+)?\\s*°?\\s*[NSEW]?\\s*[,; ]\\s*[-+]?\\d+(?:\\.\\d+)?\\s*°?\\s*[NSEW]?\\s*$"),
        QRegularExpression::CaseInsensitiveOption);
    if (nums.size() != 2 || !shape.match(t).hasMatch()) return fail(errors::kNoCoordinates, "no coordinate pair in the text");
    Num a = nums[0];
    Num b = nums[1];
    auto isLng = [](QChar h) { return h == QLatin1Char('E') || h == QLatin1Char('W'); };
    auto isLat = [](QChar h) { return h == QLatin1Char('N') || h == QLatin1Char('S'); };
    if (isLng(a.hemi) || isLat(b.hemi)) std::swap(a, b);  // "49.58E 25.36N"
    if ((!a.hemi.isNull() && !isLat(a.hemi)) || (!b.hemi.isNull() && !isLng(b.hemi)))
        return fail(errors::kNoCoordinates, "hemisphere letters do not name one latitude and one longitude");
    // A minus sign and a hemisphere letter on one number say the direction twice; refuse rather than guess which one is meant.
    if ((!a.hemi.isNull() && a.v < 0) || (!b.hemi.isNull() && b.v < 0))
        return fail(errors::kNoCoordinates, "a minus sign together with a hemisphere letter");
    double lat = a.v;
    double lng = b.v;
    if (a.hemi == QLatin1Char('S')) lat = -std::fabs(lat);
    if (b.hemi == QLatin1Char('W')) lng = -std::fabs(lng);
    return checked(lat, lng, t);
}

}  // namespace

Answer decodePlusCode(const QString& input) {
    const QString code = input.trimmed().toUpper();
    const int plus = code.indexOf(QLatin1Char('+'));
    if (plus != 8 || code.count(QLatin1Char('+')) != 1) return fail(errors::kShortPlusCode, "not a full plus code");
    QString digits = code.left(8);
    const QString after = code.mid(9);
    // Padding: "8FVC0000+" (an even count of '0' at the end of the first eight, nothing after '+').
    const int pad = digits.indexOf(QLatin1Char('0'));
    if (pad >= 0) {
        if (pad < 2 || pad % 2 || !after.isEmpty() || digits.mid(pad) != QString(8 - pad, QLatin1Char('0')))
            return fail(errors::kNoCoordinates, "malformed plus code padding");
        digits = digits.left(pad);
    } else if (after.size() == 1) {
        return fail(errors::kNoCoordinates, "a plus code has none or at least two characters after '+'");
    }
    digits += after;
    for (QChar ch : digits) {
        if (!kOlcAlphabet.contains(ch)) return fail(errors::kNoCoordinates, "not a plus code character");
    }
    if (kOlcAlphabet.indexOf(digits.at(0)) > 8 || kOlcAlphabet.indexOf(digits.at(1)) > 17)
        return fail(errors::kOutOfRange, "plus code outside the globe");
    // Steps in degrees: pairs 20, 1, 0.05, 0.0025, 0.000125; then each grid digit divides latitude by 5 and longitude by 4.
    double lat = -90;
    double lng = -180;
    double latRes = 400;  // so the first pair step is 20 degrees
    double lngRes = 400;
    const int pairDigits = std::min<int>(digits.size(), 10);
    for (int i = 0; i < pairDigits; i += 2) {
        latRes /= 20;
        lngRes /= 20;
        lat += kOlcAlphabet.indexOf(digits.at(i)) * latRes;
        if (i + 1 < pairDigits) lng += kOlcAlphabet.indexOf(digits.at(i + 1)) * lngRes;
    }
    for (int i = 10; i < digits.size() && i < 15; ++i) {  // grid refinement: 4 columns x 5 rows per digit (at most 5 used)
        latRes /= 5;
        lngRes /= 4;
        const int idx = kOlcAlphabet.indexOf(digits.at(i));
        lat += (idx / 4) * latRes;
        lng += (idx % 4) * lngRes;
    }
    const double centreLat = std::min(90.0, lat + latRes / 2);
    const double centreLng = lng + lngRes / 2;
    return checked(centreLat, centreLng, input);
}

Answer parseCoordinateText(const QString& text) {
    const QString t = normalised(text);
    if (t.isEmpty()) return fail(errors::kEmpty, "nothing pasted");
    if (t.size() > kMaxInputChars) return fail(errors::kTooLong, "pasted text longer than " + std::to_string(kMaxInputChars) + " characters");
    const QString lower = t.toLower();
    if (lower.startsWith(QLatin1String("geo:"))) return fromGeoUri(t);
    static const QRegularExpression linkLike(
        QStringLiteral("^(?:[a-z][a-z0-9+.-]*://|www\\.|[a-z0-9-]+(?:\\.[a-z0-9-]+)*\\.[a-z]{2,}(?:/|$))"),
        QRegularExpression::CaseInsensitiveOption);
    if (linkLike.match(t).hasMatch()) return fromLink(t);

    // Plus codes: a full one (eight digits before '+'), else a short one (needs a reference place): refused.
    static const QRegularExpression fullCode(QStringLiteral("^([23456789CFGHJMPQRVWX]{8}\\+[23456789CFGHJMPQRVWX]*|[23456789CFGHJMPQRVWX0]{8}\\+)(?:\\s|,|$)"),
                                             QRegularExpression::CaseInsensitiveOption);
    if (const QRegularExpressionMatch m = fullCode.match(t); m.hasMatch()) return decodePlusCode(m.captured(1));
    static const QRegularExpression shortCode(QStringLiteral("^[23456789CFGHJMPQRVWX]{2,7}\\+[23456789CFGHJMPQRVWX]*(?:\\s|,|$)"),
                                              QRegularExpression::CaseInsensitiveOption);
    if (shortCode.match(t).hasMatch()) return fail(errors::kShortPlusCode, "short plus code needs a reference place");

    if (const std::optional<Answer> dms = fromDms(t)) return *dms;
    return fromNumbers(t);
}

}  // namespace mithnah::geo
