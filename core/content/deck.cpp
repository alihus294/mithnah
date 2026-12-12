#include "content/deck.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

namespace mithnah::content {

const char* deckKindName(DeckKind kind) {
    switch (kind) {
        case DeckKind::Dua: return "dua";
        case DeckKind::Ziyarah: return "ziyarah";
        case DeckKind::Taqib: return "taqib";
        case DeckKind::Tasbih: return "tasbih";
        case DeckKind::Custom: return "custom";
    }
    return "dua";
}

std::optional<DeckKind> parseDeckKind(const QString& name) {
    const DeckKind all[] = {DeckKind::Dua, DeckKind::Ziyarah, DeckKind::Taqib, DeckKind::Tasbih, DeckKind::Custom};
    for (DeckKind k : all) {
        if (name == QLatin1String(deckKindName(k))) return k;
    }
    return std::nullopt;
}

bool operator==(const Slide& a, const Slide& b) {
    return a.kind == b.kind && a.ar == b.ar && a.heading == b.heading && a.subtitle == b.subtitle && a.latin == b.latin &&
           a.keepTogether == b.keepTogether;
}

bool operator==(const Deck& a, const Deck& b) {
    return a.kind == b.kind && a.id == b.id && a.title == b.title && a.subtitle == b.subtitle && a.occasion == b.occasion &&
           a.source == b.source && a.hidden == b.hidden && a.reviewed == b.reviewed && a.slides == b.slides;
}

namespace {

common::Error shape(const char* what) { return common::Error{deck_errors::kBadShape, what}; }

// A field that may be absent but, when present, must be a string.
bool optionalString(const QJsonObject& o, const char* key, QString* out) {
    const QJsonValue v = o.value(QLatin1String(key));
    if (v.isUndefined()) return true;
    if (!v.isString()) return false;
    *out = v.toString();
    return true;
}

}  // namespace

common::Result<Deck> parseDeckJson(const QByteArray& json) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        return common::Error{deck_errors::kBadJson, "deck is not a JSON object"};
    }
    const QJsonObject o = doc.object();
    Deck d;
    const QJsonValue id = o.value(QLatin1String("id"));
    const QJsonValue title = o.value(QLatin1String("title"));
    const QJsonValue category = o.value(QLatin1String("category"));
    const QJsonValue slides = o.value(QLatin1String("slides"));
    if (!id.isString() || id.toString().isEmpty()) return shape("id");
    if (!title.isString()) return shape("title");
    if (!category.isString()) return shape("category");
    if (!slides.isArray()) return shape("slides");
    const std::optional<DeckKind> kind = parseDeckKind(category.toString());
    if (!kind || *kind == DeckKind::Tasbih || *kind == DeckKind::Custom) return shape("category");
    d.kind = *kind;
    d.id = id.toString();
    d.title = title.toString();
    if (!optionalString(o, "subtitle", &d.subtitle) || !optionalString(o, "occasion", &d.occasion) ||
        !optionalString(o, "source", &d.source)) {
        return shape("string field");
    }
    const QJsonValue hidden = o.value(QLatin1String("hidden"));
    if (!hidden.isUndefined() && !hidden.isBool()) return shape("hidden");
    d.hidden = hidden.toBool(false);
    const QJsonValue review = o.value(QLatin1String("review"));
    if (review.isObject()) d.reviewed = review.toObject().value(QLatin1String("reviewed")).toBool(false);

    const QJsonArray arr = slides.toArray();
    d.slides.reserve(arr.size());
    for (const QJsonValue& sv : arr) {
        if (!sv.isObject()) return shape("slide");
        const QJsonObject so = sv.toObject();
        Slide s;
        const QJsonValue kindV = so.value(QLatin1String("kind"));
        const QJsonValue arV = so.value(QLatin1String("ar"));
        if (!kindV.isString() || !arV.isString()) return shape("slide kind/ar");
        s.kind = kindV.toString();
        s.ar = arV.toString();
        if (!optionalString(so, "heading", &s.heading) || !optionalString(so, "subtitle", &s.subtitle) ||
            !optionalString(so, "latin", &s.latin)) {
            return shape("slide string field");
        }
        d.slides.append(s);
    }
    return d;
}

}  // namespace mithnah::content
