#include "content/deck_builder.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace mithnah::content {

QString customDeckSubtitle() { return QStringLiteral("دعاء مضاف من القائم"); }

QString customDeckIdFor(const QString& storeId) {
    QString rest = storeId;
    if (rest.startsWith(QLatin1String("custom:"))) rest.remove(0, 7);
    QString kept;
    for (QChar c : rest.toLower()) {
        const ushort u = c.unicode();
        if ((u >= 'a' && u <= 'z') || (u >= '0' && u <= '9')) kept.append(c);
    }
    if (kept.isEmpty() || kept.size() > 73) {
        kept = QString::fromLatin1(QCryptographicHash::hash(storeId.toUtf8(), QCryptographicHash::Sha256).toHex()).left(32);
    }
    return QStringLiteral("custom-") + kept;
}

common::Result<Deck> buildCustomDeck(const CustomItem& given) {
    const CustomItem item = normalizedItem(given);
    const common::Status valid = validateCustomItem(item);
    if (!valid.ok()) return valid.error();

    Deck d;
    d.kind = DeckKind::Custom;
    d.id = customDeckIdFor(item.id);
    d.title = item.title;
    d.source = item.source;
    Slide title;
    title.kind = QStringLiteral("title");
    title.ar = item.title;
    title.subtitle = customDeckSubtitle();
    d.slides.append(title);
    const QStringList lines = item.body.split(QLatin1Char('\n'));
    for (const QString& raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        Slide s;
        s.kind = QStringLiteral("text");
        s.ar = line;
        d.slides.append(s);
    }
    if (d.slides.size() < 2) return common::Error{kErrBodyEmpty, "custom item has no non-empty line"};
    return d;
}

common::Result<TasbihData> parseTasbihJson(const QByteArray& json) {
    const common::Error bad{tasbih_errors::kBad, "tasbih data"};
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject()) return bad;
    const QJsonValue tv = doc.object().value(QLatin1String("tasbih"));
    if (!tv.isObject()) return bad;
    const QJsonObject t = tv.toObject();
    TasbihData d;
    d.id = t.value(QLatin1String("id")).toString();
    d.title = t.value(QLatin1String("title")).toString();
    d.subtitle = t.value(QLatin1String("subtitle")).toString();
    d.source = t.value(QLatin1String("source")).toString();
    d.note = t.value(QLatin1String("note")).toString();
    d.totalCount = t.value(QLatin1String("totalCount")).toInt();
    const QJsonObject virtue = t.value(QLatin1String("virtue")).toObject();
    d.virtueText = virtue.value(QLatin1String("text")).toString();
    d.virtueAttribution = virtue.value(QLatin1String("attribution")).toString();
    d.virtueSource = virtue.value(QLatin1String("source")).toString();
    const QJsonValue pv = t.value(QLatin1String("phrases"));
    if (d.id.isEmpty() || d.title.isEmpty() || !pv.isArray()) return bad;
    for (const QJsonValue& v : pv.toArray()) {
        if (!v.isObject()) return bad;
        const QJsonObject o = v.toObject();
        TasbihPhrase p;
        p.order = o.value(QLatin1String("order")).toInt();
        p.count = o.value(QLatin1String("count")).toInt();
        p.phrase = o.value(QLatin1String("phrase")).toString();
        p.phraseLatin = o.value(QLatin1String("phraseLatin")).toString();
        p.meaning = o.value(QLatin1String("meaning")).toString();
        if (p.count <= 0 || p.count > 1000 || p.phrase.isEmpty()) return bad;
        d.phrases.append(p);
    }
    if (d.phrases.isEmpty()) return bad;
    return d;
}

QString arabicIndicDigits(int number) {
    QString s = QString::number(number);
    for (QChar& c : s) {
        if (c.unicode() >= '0' && c.unicode() <= '9') c = QChar(static_cast<ushort>(0x0660 + (c.unicode() - '0')));
    }
    return s;
}

Deck buildTasbihDeck(const TasbihData& data) {
    Deck d;
    d.kind = DeckKind::Tasbih;
    d.id = data.id;
    d.title = data.title;
    d.subtitle = data.subtitle;
    d.source = data.source;
    Slide title;
    title.kind = QStringLiteral("title");
    title.ar = data.title;
    title.subtitle = data.subtitle;
    d.slides.append(title);
    QStringList lines;
    for (const TasbihPhrase& p : data.phrases) lines.append(arabicIndicDigits(p.count) + QStringLiteral(" × ") + p.phrase);
    Slide text;
    text.kind = QStringLiteral("text");
    text.ar = lines.join(QLatin1Char('\n'));
    text.keepTogether = true;
    d.slides.append(text);
    return d;
}

}  // namespace mithnah::content
