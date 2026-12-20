#include "remote/server/schema_validator.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include <cmath>

#include "common/wall_text.h"
#include "remote/server/web_assets.h"

namespace mithnah::remote {

namespace {

bool isInteger(double d) { return std::isfinite(d) && std::floor(d) == d; }

/// JSON equality by value: QJsonValue may hold the same number as an integer or as a double.
bool sameJson(const QJsonValue& a, const QJsonValue& b) {
    if (a.isDouble() && b.isDouble()) return !(a.toDouble() < b.toDouble()) && !(a.toDouble() > b.toDouble());
    return a.type() == b.type() && a == b;
}

int codePoints(const QString& s) {
    int n = 0;
    for (const QChar c : s) n += c.isLowSurrogate() ? 0 : 1;
    return n;
}

QString join(const QString& path, const QString& name) { return path.isEmpty() ? name : path + QLatin1Char('.') + name; }

bool isPlainWord(const QString& name) {
    if (name.isEmpty() || name.size() > 24) return false;
    for (const QChar c : name) {
        const ushort u = c.unicode();
        const bool ok = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == '_' || u == '-';
        if (!ok) return false;
    }
    return true;
}

/// ECMAScript pattern -> PCRE. nullopt: it uses something this translation does not cover.
std::optional<QRegularExpression> translatePattern(const QString& js) {
    QString out;
    bool inClass = false;
    for (int i = 0; i < js.size(); ++i) {
        const QChar c = js.at(i);
        if (c == QLatin1Char('\\')) {
            if (i + 1 >= js.size()) return std::nullopt;
            const QChar e = js.at(++i);
            if (e == QLatin1Char('u')) {
                const QString hex = js.mid(i + 1, 4);
                bool ok = false;
                hex.toUInt(&ok, 16);
                if (!ok || hex.size() != 4) return std::nullopt;
                out += QStringLiteral("\\x{%1}").arg(hex);
                i += 4;
            } else if (e.isLetterOrNumber()) {
                return std::nullopt;  // \d, \s, \p ...: engines disagree on them; the schema uses explicit ranges only
            } else {
                out += c;
                out += e;
            }
            continue;
        }
        if (c == QLatin1Char('[')) inClass = true;
        if (c == QLatin1Char(']')) inClass = false;
        if (c == QLatin1Char('$') && !inClass) {
            if (i + 1 != js.size()) return std::nullopt;
            out += QStringLiteral("\\z");
            continue;
        }
        out += c;
    }
    QRegularExpression re(out, QRegularExpression::DontCaptureOption);
    if (!re.isValid()) return std::nullopt;
    return re;
}

}  // namespace

common::Result<SchemaValidator> SchemaValidator::compile(const QByteArray& schemaJson) {
    constexpr char kCode[] = "remote.schema_invalid";
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(schemaJson, &parse);
    if (!doc.isObject()) return common::Error{kCode, "the schema is not a JSON object"};
    const QJsonObject defs = doc.object().value(QStringLiteral("$defs")).toObject();
    if (defs.isEmpty()) return common::Error{kCode, "the schema has no $defs"};

    SchemaValidator v;
    QString error;
    for (auto it = defs.begin(); it != defs.end(); ++it) {
        const int node = v.add(it.value(), it.key(), error);
        if (node < 0) return common::Error{kCode, error.toStdString()};
        v.defs_.insert(it.key(), node);
    }
    if (!v.defs_.contains(QStringLiteral("WallText"))) return common::Error{kCode, "no $defs/WallText"};
    v.nodes_[v.defs_.value(QStringLiteral("WallText"))].wallText = true;
    for (Node& n : v.nodes_) {
        if (n.ref.isEmpty()) continue;
        n.refNode = v.defs_.value(n.ref, -1);
        if (n.refNode < 0) return common::Error{kCode, "unresolved $ref " + n.ref.toStdString()};
    }
    return v;
}

const SchemaValidator& SchemaValidator::builtIn() {
    static const SchemaValidator validator = [] {
        ensureRemoteResources();
        QFile file(QStringLiteral(":/mithnah/remote/protocol/schema.json"));
        const bool open = file.open(QIODevice::ReadOnly);
        common::Result<SchemaValidator> r = compile(open ? file.readAll() : QByteArray());
        if (!r.ok()) qFatal("remote schema: %s", r.error().message.c_str());
        return std::move(r).value();
    }();
    return validator;
}

int SchemaValidator::add(const QJsonValue& schema, const QString& where, QString& error) {
    const int index = nodes_.size();
    nodes_.append(Node());
    if (schema.isBool()) {
        nodes_[index].never = !schema.toBool();
        return index;
    }
    if (!schema.isObject()) {
        error = where + QStringLiteral(": not a schema");
        return -1;
    }
    Node n;
    const QJsonObject o = schema.toObject();
    const bool isWallText = where == QLatin1String("WallText");
    const auto sub = [&](const QJsonValue& s, const QString& name) { return add(s, where + QLatin1Char('/') + name, error); };
    const auto subs = [&](const QJsonValue& list, const QString& name, QVector<int>& out) {
        for (const QJsonValue& s : list.toArray()) {
            const int i = sub(s, name);
            if (i < 0) return false;
            out.append(i);
        }
        return !out.isEmpty();
    };
    for (auto it = o.begin(); it != o.end(); ++it) {
        const QString k = it.key();
        const QJsonValue x = it.value();
        bool ok = true;
        if (k == QLatin1String("description") || k == QLatin1String("$comment")) {
            // annotation only ($comment: ruling 558, P1; nothing is enforced from it)
        } else if (k == QLatin1String("type")) {
            static const QHash<QString, unsigned> kTypes = {
                {QStringLiteral("object"), kObject}, {QStringLiteral("array"), kArray},     {QStringLiteral("string"), kString},
                {QStringLiteral("number"), kNumber}, {QStringLiteral("integer"), kInteger}, {QStringLiteral("boolean"), kBoolean},
                {QStringLiteral("null"), kNull}};
            n.types = kTypes.value(x.toString(), 0);
            ok = n.types != 0;
        } else if (k == QLatin1String("const")) {
            n.constant = x;
        } else if (k == QLatin1String("enum")) {
            n.hasAllowed = true;
            for (const QJsonValue& e : x.toArray()) n.allowed.append(e);
            ok = !n.allowed.isEmpty();
        } else if (k == QLatin1String("minimum")) {
            n.minimum = x.toDouble();
            ok = x.isDouble();
        } else if (k == QLatin1String("maximum")) {
            n.maximum = x.toDouble();
            ok = x.isDouble();
        } else if (k == QLatin1String("exclusiveMinimum")) {
            n.exclusiveMinimum = x.toDouble();
            ok = x.isDouble();
        } else if (k == QLatin1String("exclusiveMaximum")) {
            n.exclusiveMaximum = x.toDouble();
            ok = x.isDouble();
        } else if (k == QLatin1String("minLength")) {
            n.minLength = x.toInt(-1);
            ok = *n.minLength >= 0;
        } else if (k == QLatin1String("maxLength")) {
            n.maxLength = x.toInt(-1);
            ok = *n.maxLength >= 0;
        } else if (k == QLatin1String("maxProperties")) {
            n.maxProperties = x.toInt(-1);
            ok = *n.maxProperties >= 0;
        } else if (k == QLatin1String("maxItems")) {
            n.maxItems = x.toInt(-1);
            ok = *n.maxItems >= 0;
        } else if (k == QLatin1String("pattern")) {
            if (!isWallText) {  // WallText: common::isWallText, generated from the same table
                n.pattern = translatePattern(x.toString());
                ok = n.pattern.has_value();
            }
        } else if (k == QLatin1String("required")) {
            for (const QJsonValue& r : x.toArray()) n.required.append(r.toString());
        } else if (k == QLatin1String("properties")) {
            const QJsonObject p = x.toObject();
            for (auto m = p.begin(); ok && m != p.end(); ++m) {
                const int i = sub(m.value(), m.key());
                ok = i >= 0;
                n.properties.insert(m.key(), i);
            }
        } else if (k == QLatin1String("additionalProperties")) {
            n.closed = true;
            ok = x.isBool() && !x.toBool();
        } else if (k == QLatin1String("items")) {
            n.items = sub(x, k);
            ok = n.items >= 0;
        } else if (k == QLatin1String("not")) {
            n.negated = sub(x, k);
            ok = n.negated >= 0;
        } else if (k == QLatin1String("if")) {
            n.condition = sub(x, k);
            ok = n.condition >= 0;
        } else if (k == QLatin1String("then")) {
            n.consequent = sub(x, k);
            ok = n.consequent >= 0;
        } else if (k == QLatin1String("else")) {
            n.alternative = sub(x, k);
            ok = n.alternative >= 0;
        } else if (k == QLatin1String("allOf")) {
            ok = subs(x, k, n.allOf);
        } else if (k == QLatin1String("anyOf")) {
            ok = subs(x, k, n.anyOf);
        } else if (k == QLatin1String("oneOf")) {
            ok = subs(x, k, n.oneOf);
        } else if (k == QLatin1String("$ref")) {
            const QString prefix = QStringLiteral("#/$defs/");
            n.ref = x.toString().mid(prefix.size());
            ok = x.toString().startsWith(prefix) && !n.ref.isEmpty();
        } else {
            ok = false;
        }
        if (!ok) {
            if (error.isEmpty()) error = where + QStringLiteral(": unsupported or malformed keyword ") + k;
            return -1;
        }
    }
    nodes_[index] = n;
    return index;
}

bool SchemaValidator::valid(int index, const QJsonValue& value, const QString& path, QString* failedAt) const {
    const Node& n = nodes_.at(index);
    const auto fail = [&](const QString& at) {
        if (failedAt) *failedAt = at;
        return false;
    };
    if (n.never) return fail(path);

    if (n.types != 0) {
        unsigned have = 0;
        switch (value.type()) {
            case QJsonValue::Object: have = kObject; break;
            case QJsonValue::Array: have = kArray; break;
            case QJsonValue::String: have = kString; break;
            case QJsonValue::Bool: have = kBoolean; break;
            case QJsonValue::Null: have = kNull; break;
            case QJsonValue::Double:
                if (std::isfinite(value.toDouble())) have = kNumber;
                if (isInteger(value.toDouble())) have |= kInteger;
                break;
            case QJsonValue::Undefined: break;
        }
        if ((n.types & have) == 0) return fail(path);
    }
    if (n.constant && !sameJson(*n.constant, value)) return fail(path);
    if (n.hasAllowed) {
        bool found = false;
        for (const QJsonValue& a : n.allowed) found = found || sameJson(a, value);
        if (!found) return fail(path);
    }
    if (value.isDouble()) {
        const double d = value.toDouble();
        if (n.minimum && !(d >= *n.minimum)) return fail(path);
        if (n.maximum && !(d <= *n.maximum)) return fail(path);
        if (n.exclusiveMinimum && !(d > *n.exclusiveMinimum)) return fail(path);
        if (n.exclusiveMaximum && !(d < *n.exclusiveMaximum)) return fail(path);
    }
    if (value.isString()) {
        const QString s = value.toString();
        if (n.minLength || n.maxLength) {
            const int length = codePoints(s);
            if (n.minLength && length < *n.minLength) return fail(path);
            if (n.maxLength && length > *n.maxLength) return fail(path);
        }
        if (n.pattern && !n.pattern->match(s).hasMatch()) return fail(path);
        if (n.wallText && !common::isWallText(s)) return fail(path);
    }
    if (value.isArray()) {
        const QJsonArray a = value.toArray();
        if (n.maxItems && a.size() > *n.maxItems) return fail(path);
        for (int i = 0; n.items >= 0 && i < a.size(); ++i) {
            if (!valid(n.items, a.at(i), join(path, QString::number(i)), failedAt)) return false;
        }
    }
    if (value.isObject()) {
        const QJsonObject o = value.toObject();
        if (n.maxProperties && o.size() > *n.maxProperties) return fail(path);
        for (auto it = o.begin(); it != o.end(); ++it) {
            const auto p = n.properties.constFind(it.key());
            if (p != n.properties.constEnd()) continue;
            if (n.closed) return fail(isPlainWord(it.key()) ? join(path, it.key()) : path);
        }
        for (const QString& r : n.required) {
            if (!o.contains(r)) return fail(join(path, r));
        }
        for (auto p = n.properties.begin(); p != n.properties.end(); ++p) {
            const auto it = o.constFind(p.key());
            if (it != o.constEnd() && !valid(p.value(), it.value(), join(path, p.key()), failedAt)) return false;
        }
    }
    if (n.refNode >= 0 && !valid(n.refNode, value, path, failedAt)) return false;
    for (const int i : n.allOf) {
        if (!valid(i, value, path, failedAt)) return false;
    }
    if (!n.anyOf.isEmpty()) {
        bool any = false;
        for (const int i : n.anyOf) any = any || valid(i, value, path, nullptr);
        if (!any) return fail(path);
    }
    if (!n.oneOf.isEmpty()) {
        int matches = 0;
        for (const int i : n.oneOf) matches += valid(i, value, path, nullptr) ? 1 : 0;
        if (matches != 1) return fail(path);
    }
    if (n.negated >= 0 && valid(n.negated, value, path, nullptr)) return fail(path);
    if (n.condition >= 0) {
        const int branch = valid(n.condition, value, path, nullptr) ? n.consequent : n.alternative;
        if (branch >= 0 && !valid(branch, value, path, failedAt)) return false;
    }
    return true;
}

std::optional<Violation> SchemaValidator::check(const QString& definition, const QJsonValue& value) const {
    const auto it = defs_.constFind(definition);
    if (it == defs_.constEnd()) return Violation{};
    QString at;
    if (valid(it.value(), value, QString(), &at)) return std::nullopt;
    return Violation{at};
}

QStringList SchemaValidator::enumStrings(const QString& definition) const {
    QStringList out;
    const auto it = defs_.constFind(definition);
    if (it == defs_.constEnd()) return out;
    for (const QJsonValue& v : nodes_.at(it.value()).allowed) out.append(v.toString());
    return out;
}

}  // namespace mithnah::remote
