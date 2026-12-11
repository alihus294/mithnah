#include "prayer/regions.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QString>

#include <map>
#include <set>

#include "prayer/detail/js_math.h"
#include "prayer/methods.h"

namespace mithnah::prayer {

namespace {

using common::Error;
using common::Result;

Error fail(const std::string& code, const std::string& message) { return Error{"regions." + code, message}; }

bool isConcreteMethod(const std::string& id) { return methodParameters(id).has_value(); }

bool readString(const QJsonObject& o, const char* key, std::string& out) {
    const QJsonValue v = o.value(QLatin1String(key));
    if (!v.isString()) return false;
    out = v.toString().toStdString();
    return !out.empty();
}

bool readFinite(const QJsonObject& o, const char* key, double& out) {
    const QJsonValue v = o.value(QLatin1String(key));
    if (!v.isDouble()) return false;
    out = v.toDouble();
    return js::isFinite(out);
}

}  // namespace

Result<RegionTable> RegionTable::fromJson(const QByteArray& json) {
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return fail("json", "regions.json is not a JSON object");
    }
    const QJsonObject root = doc.object();
    if (root.value(QLatin1String("schema")).toString() != QLatin1String("mithnah-data-regions/1")) {
        return fail("schema", "regions.json schema is not mithnah-data-regions/1");
    }

    const QJsonValue regionsValue = root.value(QLatin1String("regions"));
    if (!regionsValue.isArray()) return fail("regions", "regions is not an array");
    std::map<std::string, Region> byId;
    for (const QJsonValue& rv : regionsValue.toArray()) {
        if (!rv.isObject()) return fail("regions", "region entry is not an object");
        const QJsonObject o = rv.toObject();
        Region r;
        if (!readString(o, "id", r.id)) return fail("regions", "region without a string id");
        if (!readString(o, "method", r.method) || !isConcreteMethod(r.method)) {
            return fail("method", "region " + r.id + " has no valid concrete method");
        }
        if (!readString(o, "fiqh", r.fiqh)) return fail("regions", "region " + r.id + " has no fiqh");
        if (!readFinite(o, "latMin", r.latMin) || !readFinite(o, "latMax", r.latMax) || !readFinite(o, "lngMin", r.lngMin) ||
            !readFinite(o, "lngMax", r.lngMax)) {
            return fail("box", "region " + r.id + " has a missing or non-finite bound");
        }
        if (!(r.latMin <= r.latMax) || !(r.lngMin <= r.lngMax)) {
            return fail("box", "region " + r.id + " has min > max");
        }
        if (!byId.emplace(r.id, r).second) return fail("regions", "duplicate region id " + r.id);
    }

    const QJsonValue priorityValue = root.value(QLatin1String("priority"));
    if (!priorityValue.isArray()) return fail("priority", "priority is not an array");
    RegionTable table;
    std::set<std::string> used;
    for (const QJsonValue& pv : priorityValue.toArray()) {
        if (!pv.isString()) return fail("priority", "priority entry is not a string");
        const std::string id = pv.toString().toStdString();
        const auto it = byId.find(id);
        if (it == byId.end()) return fail("priority", "priority names unknown region " + id);
        if (!used.insert(id).second) return fail("priority", "priority names region " + id + " twice");
        table.regions_.push_back(it->second);
    }
    if (used.size() != byId.size()) return fail("priority", "a region is missing from priority");

    const QJsonValue fallbackValue = root.value(QLatin1String("fallback"));
    if (!fallbackValue.isObject() || !readString(fallbackValue.toObject(), "method", table.fallbackMethod_) ||
        !isConcreteMethod(table.fallbackMethod_)) {
        return fail("fallback", "fallback.method is not a concrete method id");
    }
    return table;
}

std::optional<Region> RegionTable::detectRegion(double lat, double lng) const {
    for (const Region& r : regions_) {
        if (lat >= r.latMin && lat <= r.latMax && lng >= r.lngMin && lng <= r.lngMax) {
            return r;
        }
    }
    return std::nullopt;
}

std::string RegionTable::defaultMethodFor(double lat, double lng) const {
    const std::optional<Region> region = detectRegion(lat, lng);
    return region ? region->method : fallbackMethod_;
}

}  // namespace mithnah::prayer
