// The one C++ validator of the remote protocol (order 5A; README S12 "rules equal to the schema"). It does not restate the rules: it
// compiles remote/protocol/remote-protocol.schema.json (embedded in the binary) and evaluates that, so the server cannot drift from the
// contract the phone page and tools/protocol/validate.mjs use. Both directions are covered: phone messages in production, the server's
// own messages in the tests and the testhost.
//
// Supported: exactly the JSON Schema keywords the file uses. compile() fails on any other keyword, on an unresolved $ref and on a
// pattern it cannot translate, so a schema edit that this code does not understand fails the build's tests instead of being ignored.
// Differences between ECMAScript and PCRE that matter are handled: `$` means the very end (PCRE would also accept a final newline),
// \uXXXX is translated, and $defs/WallText is checked with common::isWallText (generated from the same code-point table).
//
// String lengths count code points. Integers follow JSON Schema: 5.0 is an integer, 5.5 and 1e999 are not.
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

#include "common/result.h"

namespace mithnah::remote {

struct Violation {
    /// Where: member names joined with '.', array positions as numbers ("payload.forMonth.year"); empty = the value itself. For an
    /// unknown member its own name when that is a plain short word, else the object that holds it. Always matches [A-Za-z0-9_.-]*.
    QString path;
};

class SchemaValidator {
public:
    /// Errors: "remote.schema_invalid" (the message says why).
    static common::Result<SchemaValidator> compile(const QByteArray& schemaJson);
    /// The embedded schema, compiled once. A broken embedded schema is a build error; the process stops (tests cover it).
    static const SchemaValidator& builtIn();

    bool hasDefinition(const QString& name) const { return defs_.contains(name); }
    /// nullopt = valid. `definition` is a name under $defs ("ClientPayload.auth.pair"); an unknown name is a violation.
    std::optional<Violation> check(const QString& definition, const QJsonValue& value) const;
    /// The strings of a definition that is a plain enum ("ClientType", "ErrorCode"); empty otherwise.
    QStringList enumStrings(const QString& definition) const;

private:
    enum Type : unsigned { kObject = 1, kArray = 2, kString = 4, kNumber = 8, kInteger = 16, kBoolean = 32, kNull = 64 };
    struct Node {
        bool never = false;  ///< the schema `false`
        bool wallText = false;
        unsigned types = 0;  ///< 0: any
        std::optional<QJsonValue> constant;
        QVector<QJsonValue> allowed;
        bool hasAllowed = false;
        std::optional<double> minimum, maximum, exclusiveMinimum, exclusiveMaximum;
        std::optional<int> minLength, maxLength, maxProperties, maxItems;
        std::optional<QRegularExpression> pattern;
        QStringList required;
        QMap<QString, int> properties;
        bool closed = false;  ///< additionalProperties: false
        int items = -1, negated = -1, condition = -1, consequent = -1, alternative = -1;
        QVector<int> allOf, anyOf, oneOf;
        QString ref;
        int refNode = -1;
    };

    SchemaValidator() = default;
    int add(const QJsonValue& schema, const QString& where, QString& error);
    bool valid(int node, const QJsonValue& value, const QString& path, QString* failedAt) const;

    QVector<Node> nodes_;
    QHash<QString, int> defs_;
};

}  // namespace mithnah::remote
