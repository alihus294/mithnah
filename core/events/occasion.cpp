#include "events/occasion.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>

#include <algorithm>
#include <cmath>

namespace mithnah::events {

namespace {

using common::Result;

Result<AutoContentRules> fieldError(const std::string& what) {
    return Result<AutoContentRules>::failure("autocontent.field_invalid", what);
}

bool readDeck(const QJsonValue& v, DeckRef& out) {
    if (!v.isObject()) return false;
    const QJsonObject o = v.toObject();
    const QJsonValue kind = o.value(QStringLiteral("kind"));
    const QJsonValue id = o.value(QStringLiteral("id"));
    if (!kind.isString() || !id.isString() || kind.toString().isEmpty() || id.toString().isEmpty()) return false;
    out.kind = kind.toString().toStdString();
    out.id = id.toString().toStdString();
    return true;
}

}  // namespace

OccasionOverride parseOccasionOverride(const std::string& text) {
    if (text == "normal") return OccasionOverride::Normal;
    if (text == "shahadah") return OccasionOverride::Shahadah;
    if (text == "wiladah") return OccasionOverride::Wiladah;
    if (text == "eid") return OccasionOverride::Eid;
    return OccasionOverride::Auto;
}

const char* occasionToString(Occasion occasion) {
    switch (occasion) {
    case Occasion::Normal: return "normal";
    case Occasion::Shahadah: return "shahadah";
    case Occasion::Wiladah: return "wiladah";
    case Occasion::Eid: return "eid";
    }
    return "normal";
}

Occasion occasionFor(const std::vector<Event>& todaysEvents, OccasionOverride override) {
    switch (override) {
    case OccasionOverride::Normal: return Occasion::Normal;
    case OccasionOverride::Shahadah: return Occasion::Shahadah;
    case OccasionOverride::Wiladah: return Occasion::Wiladah;
    case OccasionOverride::Eid: return Occasion::Eid;
    case OccasionOverride::Auto: break;
    }
    bool eid = false;
    bool wiladah = false;
    for (const Event& e : todaysEvents) {
        if (e.kind == EventKind::Shahadah) return Occasion::Shahadah;
        if (e.kind == EventKind::Eid) eid = true;
        if (e.kind == EventKind::Wiladah) wiladah = true;
    }
    if (eid) return Occasion::Eid;
    if (wiladah) return Occasion::Wiladah;
    return Occasion::Normal;
}

Result<AutoContentRules> parseAutoContent(const QByteArray& json) {
    QJsonParseError perr{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject())
        return Result<AutoContentRules>::failure("autocontent.json_invalid", "auto-content file is not a JSON object");
    const QJsonObject root = doc.object();
    AutoContentRules rules;

    const QJsonValue e2d = root.value(QStringLiteral("eventToDeck"));
    if (!e2d.isObject()) return fieldError("eventToDeck is not an object");
    const QJsonObject e2dObj = e2d.toObject();
    for (auto it = e2dObj.begin(); it != e2dObj.end(); ++it) {
        DeckRef d;
        if (!readDeck(it.value(), d)) return fieldError("eventToDeck." + it.key().toStdString() + " is not a {kind,id} deck");
        rules.eventToDeck[it.key().toStdString()] = d;
    }

    const QJsonValue wf = root.value(QStringLiteral("weekdayFallback"));
    if (!wf.isObject()) return fieldError("weekdayFallback is not an object");
    const QJsonObject wfObj = wf.toObject();
    for (auto it = wfObj.begin(); it != wfObj.end(); ++it) {
        const QString key = it.key();
        if (key.size() != 1 || key[0] < QLatin1Char('0') || key[0] > QLatin1Char('6'))
            return fieldError("weekdayFallback key " + key.toStdString() + " is not 0..6");
        DeckRef d;
        if (!readDeck(it.value(), d)) return fieldError("weekdayFallback." + key.toStdString() + " is not a {kind,id} deck");
        rules.weekdayFallback[key[0].unicode() - '0'] = d;
    }

    const QJsonValue r = root.value(QStringLiteral("rules"));
    if (!r.isObject()) return fieldError("rules is not an object");
    const QJsonObject rObj = r.toObject();
    const QJsonValue kp = rObj.value(QStringLiteral("kindPriority"));
    if (!kp.isArray()) return fieldError("rules.kindPriority is not an array");
    for (const QJsonValue& k : kp.toArray()) {
        if (!k.isString()) return fieldError("rules.kindPriority holds a non-string");
        rules.kindPriority.push_back(k.toString().toStdString());
    }
    const QJsonValue ram = rObj.value(QStringLiteral("ramadan"));
    if (!ram.isObject()) return fieldError("rules.ramadan is not an object");
    const QJsonValue month = ram.toObject().value(QStringLiteral("month"));
    const double md = month.isDouble() ? month.toDouble() : 0.0;
    if (!month.isDouble() || !std::isfinite(md) || md != std::floor(md) || md < 1 || md > 12)
        return fieldError("rules.ramadan.month is not an integer 1..12");
    rules.ramadanMonth = static_cast<int>(md);
    if (!readDeck(ram.toObject().value(QStringLiteral("deck")), rules.ramadanDeck)) return fieldError("rules.ramadan.deck is not a {kind,id} deck");
    return rules;
}

Result<AutoContentRules> loadAutoContent(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return Result<AutoContentRules>::failure("autocontent.read_failed", "cannot open " + path.toStdString());
    return parseAutoContent(f.readAll());
}

std::optional<DeckRef> pickAutoDeck(const AutoContentRules& rules, const std::vector<Event>& todaysEvents,
                                    std::optional<hijri::HijriDate> hijriToday, int weekday) {
    auto rank = [&rules](const Event& e) {
        const auto it = std::find(rules.kindPriority.begin(), rules.kindPriority.end(), e.kindText);
        return it == rules.kindPriority.end() ? 99 : static_cast<int>(it - rules.kindPriority.begin());
    };
    std::vector<const Event*> sorted;
    for (const Event& e : todaysEvents) sorted.push_back(&e);
    std::stable_sort(sorted.begin(), sorted.end(), [&rank](const Event* a, const Event* b) { return rank(*a) < rank(*b); });
    for (const Event* e : sorted) {
        const auto it = rules.eventToDeck.find(e->id);
        if (it != rules.eventToDeck.end()) return it->second;
    }
    if (hijriToday && hijriToday->m == rules.ramadanMonth) return rules.ramadanDeck;
    const auto it = rules.weekdayFallback.find(weekday);
    if (it != rules.weekdayFallback.end()) return it->second;
    return std::nullopt;
}

}  // namespace mithnah::events
