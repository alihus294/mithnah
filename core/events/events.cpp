#include "events/events.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>

#include <cmath>
#include <set>

namespace mithnah::events {

namespace {

using common::Result;

Result<EventTable> fieldError(int index, const char* what) {
    return Result<EventTable>::failure("events.field_invalid", "event #" + std::to_string(index) + ": " + what);
}

// A JSON number that is an exact integer in [lo, hi].
bool readInt(const QJsonValue& v, int lo, int hi, int& out) {
    if (!v.isDouble()) return false;
    const double d = v.toDouble();
    if (!std::isfinite(d) || d != std::floor(d) || d < lo || d > hi) return false;
    out = static_cast<int>(d);
    return true;
}

EventKind kindFrom(const std::string& k) {
    if (k == "shahadah") return EventKind::Shahadah;
    if (k == "wiladah") return EventKind::Wiladah;
    if (k == "eid") return EventKind::Eid;
    if (k == "significant") return EventKind::Significant;
    return EventKind::Other;
}

bool shownOn(const Event& e, const hijri::HijriDate& h, int monthLength) {
    if (e.month != h.m) return false;
    if (e.day == h.d) return true;
    return kDay30Rule == Day30Rule::ShowOnDay29 && e.day == 30 && h.d == 29 && monthLength == 29;
}

}  // namespace

Result<EventTable> parseEvents(const QByteArray& json) {
    QJsonParseError perr{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject())
        return Result<EventTable>::failure("events.json_invalid", "events file is not a JSON object");
    const QJsonValue list = doc.object().value(QStringLiteral("events"));
    if (!list.isArray()) return Result<EventTable>::failure("events.json_invalid", "\"events\" is not an array");
    EventTable table;
    std::set<std::string> ids;
    int index = 0;
    for (const QJsonValue& v : list.toArray()) {
        if (!v.isObject()) return fieldError(index, "not an object");
        const QJsonObject o = v.toObject();
        Event e;
        const QJsonValue id = o.value(QStringLiteral("id"));
        if (!id.isString() || id.toString().isEmpty()) return fieldError(index, "id missing or not a string");
        e.id = id.toString().toStdString();
        if (!readInt(o.value(QStringLiteral("month")), 1, 12, e.month)) return fieldError(index, "month not an integer 1..12");
        if (!readInt(o.value(QStringLiteral("day")), 1, 30, e.day)) return fieldError(index, "day not an integer 1..30");
        const QJsonValue kind = o.value(QStringLiteral("kind"));
        if (kind.isUndefined() || kind.isNull()) {
            e.kindText = "significant";
        } else if (kind.isString()) {
            e.kindText = kind.toString().toStdString();
        } else {
            return fieldError(index, "kind not a string");
        }
        e.kind = kindFrom(e.kindText);
        const QJsonValue title = o.value(QStringLiteral("title_ar"));
        if (!title.isString() || title.toString().isEmpty()) return fieldError(index, "title_ar missing or not a string");
        e.titleAr = title.toString();
        const QJsonValue figure = o.value(QStringLiteral("figure"));
        if (!figure.isUndefined() && !figure.isString()) return fieldError(index, "figure not a string");
        e.figure = figure.toString();
        const QJsonValue desc = o.value(QStringLiteral("description_ar"));
        if (!desc.isUndefined() && !desc.isString()) return fieldError(index, "description_ar not a string");
        e.descriptionAr = desc.toString();
        if (!ids.insert(e.id).second) return Result<EventTable>::failure("events.duplicate_id", "duplicate event id " + e.id);
        table.events.push_back(std::move(e));
        ++index;
    }
    return table;
}

Result<EventTable> loadEvents(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return Result<EventTable>::failure("events.read_failed", "cannot open " + path.toStdString());
    return parseEvents(f.readAll());
}

Result<std::vector<Event>> eventsOn(const EventTable& table, const hijri::HijriCalendar& calendar, const common::CivilDate& day) {
    const Result<hijri::HijriDate> h = calendar.toHijri(day);
    if (!h) return h.error();
    const Result<int> len = calendar.monthLength(h.value().y, h.value().m);
    if (!len) return len.error();
    std::vector<Event> out;
    for (const Event& e : table.events)
        if (shownOn(e, h.value(), len.value())) out.push_back(e);
    return out;
}

Result<std::vector<UpcomingEvent>> upcomingEvents(const EventTable& table, const hijri::HijriCalendar& calendar,
                                                  const common::CivilDate& today, int daysAhead, int limit) {
    std::vector<UpcomingEvent> out;
    if (limit <= 0) return out;
    for (int k = 1; k <= daysAhead; ++k) {
        const common::CivilDate day = common::addDays(today, k);
        const Result<hijri::HijriDate> h = calendar.toHijri(day);
        if (!h) return h.error();
        const Result<int> len = calendar.monthLength(h.value().y, h.value().m);
        if (!len) return len.error();
        for (const Event& e : table.events) {
            if (!shownOn(e, h.value(), len.value())) continue;
            out.push_back(UpcomingEvent{e, h.value(), day, k});
            if (static_cast<int>(out.size()) == limit) return out;
        }
    }
    return out;
}

}  // namespace mithnah::events
