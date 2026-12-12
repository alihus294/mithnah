#include "remote/server/wire.h"

#include "remote/server/wall_bridge.h"

namespace mithnah::remote {

QString wireText(const QString& text, int maxCodePoints) {
    QString out;
    int n = 0;
    for (int i = 0; i < text.size() && n < maxCodePoints; ++i) {
        const QChar c = text.at(i);
        if (c.unicode() < 0x20 || c.unicode() == 0x7F) continue;
        if (c.isHighSurrogate()) {
            if (i + 1 >= text.size() || !text.at(i + 1).isLowSurrogate()) continue;
            out += c;
            out += text.at(++i);
        } else if (!c.isLowSurrogate()) {
            out += c;
        } else {
            continue;
        }
        ++n;
    }
    return out;
}

namespace {

/// titleAr has minLength 1.
QString titleText(const QString& title, const QString& id) {
    const QString t = wireText(title, 200);
    return t.isEmpty() ? id : t;
}

}  // namespace

QJsonObject slideshowJson(const slideshow::SlideshowSnapshot& s) {
    QJsonObject o;
    o.insert(QStringLiteral("active"), s.active);
    if (s.active) {
        QJsonObject d;
        d.insert(QStringLiteral("kind"), QString::fromLatin1(content::deckKindName(s.deck.kind)));
        d.insert(QStringLiteral("id"), s.deck.id);
        d.insert(QStringLiteral("titleAr"), titleText(s.deck.title, s.deck.id));
        if (!s.deck.subtitle.isEmpty()) d.insert(QStringLiteral("subtitleAr"), wireText(s.deck.subtitle, 200));
        o.insert(QStringLiteral("deck"), d);
    } else {
        o.insert(QStringLiteral("deck"), QJsonValue(QJsonValue::Null));
    }
    o.insert(QStringLiteral("page"), s.page);
    o.insert(QStringLiteral("pageCount"), s.pageCount);
    o.insert(QStringLiteral("blanked"), s.blanked);
    return o;
}

QJsonObject trackerJson(const tracker::TrackerSnapshot& t) {
    QJsonObject o;
    o.insert(QStringLiteral("open"), t.open);
    o.insert(QStringLiteral("rakahs"), t.rakahs);
    o.insert(QStringLiteral("phase"), t.phase == tracker::Phase::Tasbih ? QStringLiteral("tasbih") : QStringLiteral("rakah"));
    o.insert(QStringLiteral("rakah"), t.rakah);
    o.insert(QStringLiteral("displayOnly"), t.displayOnly);
    o.insert(QStringLiteral("prayer"), t.prayer ? QJsonValue(QString::fromLatin1(tracker::prayerKey(*t.prayer))) : QJsonValue(QJsonValue::Null));
    return o;
}

QJsonObject libraryItemJson(const content::LibraryEntry& e) {
    QJsonObject o;
    o.insert(QStringLiteral("kind"), QString::fromLatin1(content::deckKindName(e.kind)));
    o.insert(QStringLiteral("id"), e.id);
    o.insert(QStringLiteral("titleAr"), titleText(e.title, e.id));
    if (!e.subtitle.isEmpty()) o.insert(QStringLiteral("subtitleAr"), wireText(e.subtitle, 200));
    o.insert(QStringLiteral("review"), e.reviewed ? QStringLiteral("reviewed") : QStringLiteral("unreviewed"));
    return o;
}

QJsonObject cityJson(const City& c) {
    QJsonObject o;
    o.insert(QStringLiteral("cityId"), c.id);
    o.insert(QStringLiteral("nameAr"), wireText(c.displayName(), 80));
    o.insert(QStringLiteral("nameEn"), wireText(c.name, 80));
    o.insert(QStringLiteral("countryCode"), c.countryCode);
    o.insert(QStringLiteral("lat"), c.lat);
    o.insert(QStringLiteral("lng"), c.lng);
    o.insert(QStringLiteral("tz"), c.zone);
    return o;
}

}  // namespace mithnah::remote
