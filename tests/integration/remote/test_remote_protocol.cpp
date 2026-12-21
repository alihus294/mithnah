// The C++ validator against the protocol contract: every example file, the strict JSON rules, and drift between the code's tables and the
// schema / README (order 5A check 1; README S12).
#include <QtTest>

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include "remote/protocol/time_sync_reply.h"
#include "remote/server/protocol.h"
#include "remote/server/remote_server.h"
#include "remote/server/schema_validator.h"
#include "remote/server/strict_json.h"

using namespace mithnah::remote;

namespace {

QByteArray readAll(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) qFatal("cannot read %s", qPrintable(path));
    return f.readAll();
}

const QString kProtocolDir = QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/");

struct Example {
    QString file;
    QByteArray frame;
    bool client = true;
    QJsonObject whole;
};

QVector<Example> examples(const QString& folder) {
    QVector<Example> out;
    const QDir dir(kProtocolDir + QStringLiteral("examples/") + folder);
    for (const QString& name : dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        Example e;
        e.file = name;
        e.whole = QJsonDocument::fromJson(readAll(dir.filePath(name))).object();
        e.client = e.whole.value(QStringLiteral("direction")) == QLatin1String("client");
        if (e.whole.contains(QStringLiteral("raw"))) {
            e.frame = e.whole.value(QStringLiteral("raw")).toString().toUtf8();
        } else {
            const QJsonValue m = e.whole.value(QStringLiteral("message"));
            // Through an array, so that a message that is not an object stays what it is.
            e.frame = QJsonDocument(QJsonArray{m}).toJson(QJsonDocument::Compact);
            e.frame = e.frame.mid(1, e.frame.size() - 2);
        }
        out.append(e);
    }
    return out;
}

/// remote/protocol/vectors.json, the example data shared with the page, the mock and the real server's test (ruling 404).
QJsonObject protocolVectors() { return QJsonDocument::fromJson(readAll(kProtocolDir + QStringLiteral("vectors.json"))).object(); }

/// A vector's `parts` ([[text, repeat], ...]) as the text it stands for.
QString expandParts(const QJsonArray& parts) {
    QString out;
    for (const QJsonValue& part : parts) {
        const QJsonArray pair = part.toArray();
        for (int i = 0; i < pair.at(1).toInt(); ++i) out += pair.at(0).toString();
    }
    return out;
}

/// The frame the README means when a command carries `payload`.
QByteArray frame(const QByteArray& type, const QByteArray& payload) { return "{\"v\":1,\"type\":\"" + type + "\",\"id\":\"t1\",\"payload\":" + payload + "}"; }

QByteArray named(const std::optional<ErrorCode>& e) { return e ? QByteArray(codeName(*e)) : QByteArray("ok"); }

}  // namespace

class TestRemoteProtocol : public QObject {
    Q_OBJECT
private slots:
    void validExamples_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<bool>("client");
        const QVector<Example> all = examples(QStringLiteral("valid"));
        QVERIFY(all.size() >= 60);
        for (const Example& e : all) QTest::newRow(qPrintable(e.file)) << e.frame << e.client;
    }
    void validExamples() {
        QFETCH(QByteArray, bytes);
        QFETCH(bool, client);
        if (client) QCOMPARE(named(checkClientMessage(bytes)), QByteArray("ok"));
        else QCOMPARE(checkServerMessage(bytes).value_or(QStringLiteral("ok")), QStringLiteral("ok"));
    }

    void invalidExamples_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<bool>("client");
        QTest::addColumn<bool>("strictJson");
        const QVector<Example> all = examples(QStringLiteral("invalid"));
        QVERIFY(all.size() >= 60);
        for (const Example& e : all) {
            const bool strict = e.file.startsWith(QLatin1String("dup-")) || e.file.contains(QLatin1String("surrogate"));
            QTest::newRow(qPrintable(e.file)) << e.frame << e.client << strict;
        }
    }
    void invalidExamples() {
        QFETCH(QByteArray, bytes);
        QFETCH(bool, client);
        QFETCH(bool, strictJson);
        if (!client) {
            QVERIFY(checkServerMessage(bytes).has_value());
            return;
        }
        const auto refused = checkClientMessage(bytes);
        QVERIFY(refused.has_value());
        if (strictJson) QCOMPARE(named(refused), QByteArray("bad_json"));
        else QVERIFY(*refused != ErrorCode::BadJson || !QJsonDocument::fromJson(bytes).isObject());
    }

    /// The staged checks (JSON, envelope, type, payload) must accept exactly what the one-piece $defs/ClientMessage accepts.
    void stagedCheckEqualsTheSchema() {
        for (const QString& folder : {QStringLiteral("valid"), QStringLiteral("invalid")}) {
            for (const Example& e : examples(folder)) {
                if (!e.client) continue;
                const StrictJson json = parseStrictJsonUtf8(e.frame, 64);
                const bool whole = json.ok && !SchemaValidator::builtIn().check(QStringLiteral("ClientMessage"), json.value).has_value();
                QVERIFY2(whole == !checkClientMessage(e.frame).has_value(), qPrintable(e.file));
            }
        }
    }

    void frames_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QByteArray>("expected");
        const auto row = [](const char* name, const QByteArray& bytes, const char* expected) { QTest::newRow(name) << bytes << QByteArray(expected); };
        row("empty", "", "bad_json");
        row("text after", frame("state.get", "{}") + "x", "bad_json");
        row("trailing comma", "{\"v\":1,\"type\":\"state.get\",\"id\":\"a\",\"payload\":{},}", "bad_json");
        row("single quotes", "{'v':1}", "bad_json");
        row("comment", "/**/" + frame("state.get", "{}"), "bad_json");
        row("bom", "\xEF\xBB\xBF" + frame("state.get", "{}"), "bad_json");
        row("bad utf8", "{\"v\":1,\"type\":\"state.get\",\"id\":\"\xFF\",\"payload\":{}}", "bad_json");
        row("overlong utf8", "{\"v\":1,\"type\":\"state.get\",\"id\":\"\xC0\xAF\",\"payload\":{}}", "bad_json");
        row("utf8 surrogate", "{\"v\":1,\"type\":\"state.get\",\"id\":\"\xED\xA0\x80\",\"payload\":{}}", "bad_json");
        row("raw newline in string", "{\"v\":1,\"type\":\"state.get\",\"id\":\"a\nb\",\"payload\":{}}", "bad_json");
        row("leading zero", "{\"v\":01,\"type\":\"state.get\",\"id\":\"a\",\"payload\":{}}", "bad_json");
        row("plus", "{\"v\":+1,\"type\":\"state.get\",\"id\":\"a\",\"payload\":{}}", "bad_json");
        row("NaN", "{\"v\":NaN,\"type\":\"state.get\",\"id\":\"a\",\"payload\":{}}", "bad_json");
        row("dup after unescape", "{\"v\":1,\"type\":\"state.get\",\"t\\u0079pe\":\"app.quit\",\"id\":\"a\",\"payload\":{}}", "bad_json");
        row("dup nested", frame("slideshow.goto", "{\"page\":1,\"page\":2}"), "bad_json");
        row("dup in unknown payload", frame("state.get", "{\"a\":{\"b\":1,\"b\":1}}"), "bad_json");
        row("unfinished", "{\"v\":1", "bad_json");
        row("array", "[]", "bad_envelope");
        row("null", "null", "bad_envelope");
        row("number", "7", "bad_envelope");
        row("deep", frame("state.get", QByteArray(2000, '[').replace("[", "{\"a\":") + "1" + QByteArray(2000, '}')), "bad_envelope");
        row("deep brackets", QByteArray(8000, '['), "bad_json");
        row("v 2", "{\"v\":2,\"type\":\"state.get\",\"id\":\"a\",\"payload\":{}}", "unsupported_version");
        row("v string", "{\"v\":\"1\",\"type\":\"state.get\",\"id\":\"a\",\"payload\":{}}", "bad_envelope");
        row("v 1.0 is 1", "{\"v\":1.0,\"type\":\"state.get\",\"id\":\"a\",\"payload\":{}}", "ok");
        row("no id", "{\"v\":1,\"type\":\"state.get\",\"payload\":{}}", "bad_envelope");
        row("empty id", "{\"v\":1,\"type\":\"state.get\",\"id\":\"\",\"payload\":{}}", "bad_envelope");
        row("id newline", "{\"v\":1,\"type\":\"state.get\",\"id\":\"a\\n\",\"payload\":{}}", "bad_envelope");
        row("id 37", "{\"v\":1,\"type\":\"state.get\",\"id\":\"" + QByteArray(37, 'a') + "\",\"payload\":{}}", "bad_envelope");
        row("payload array", "{\"v\":1,\"type\":\"state.get\",\"id\":\"a\",\"payload\":[]}", "bad_envelope");
        row("type number", "{\"v\":1,\"type\":5,\"id\":\"a\",\"payload\":{}}", "bad_envelope");
        row("token field", "{\"v\":1,\"type\":\"state.get\",\"id\":\"a\",\"payload\":{},\"token\":\"x\"}", "bad_envelope");
        row("unknown", frame("state.gett", "{}"), "unknown_type");
        row("case", frame("State.Get", "{}"), "unknown_type");
        row("goto float", frame("slideshow.goto", "{\"page\":1.5}"), "invalid_payload");
        row("goto 2.0", frame("slideshow.goto", "{\"page\":2.0}"), "ok");
        row("goto huge", frame("slideshow.goto", "{\"page\":1e999}"), "invalid_payload");
        row("goto null", frame("slideshow.goto", "{\"page\":null}"), "invalid_payload");
        row("goto true", frame("slideshow.goto", "{\"page\":true}"), "invalid_payload");
        row("extra member", frame("slideshow.next", "{\"index\":3}"), "invalid_payload");
        row("code newline", frame("auth.pair", "{\"method\":\"code\",\"code\":\"123456\\n\",\"deviceName\":\"a\"}"), "invalid_payload");
        row("code ok", frame("auth.pair", "{\"method\":\"code\",\"code\":\"123456\",\"deviceName\":\"a\"}"), "ok");
        row("deck id newline", frame("library.open", "{\"kind\":\"dua\",\"id\":\"kumayl\\n\"}"), "invalid_payload");
        row("announcement 240 astral", frame("announcement.set", "{\"text\":\"" + QByteArray("a") + QString::fromUtf8("\xF0\x9F\x95\x8C").repeated(239).toUtf8() + "\"}"), "ok");
        row("announcement 241 astral", frame("announcement.set", "{\"text\":\"" + QByteArray("a") + QString::fromUtf8("\xF0\x9F\x95\x8C").repeated(240).toUtf8() + "\"}"), "invalid_payload");
    }
    void frames() {
        QFETCH(QByteArray, bytes);
        QFETCH(QByteArray, expected);
        const auto refused = checkClientMessage(bytes);
        QCOMPARE(named(refused), expected);
    }

    /// X1: what the schema alone says about each announcement vector. It counts code points, so it is the outer bound; the wall's own UTF-16
    /// bound is the real server's test (test_remote_server.cpp) and the page's (tests/e2e/unit/core.test.mjs), from the same file.
    void announcementVectorsAgainstTheSchema_data() {
        QTest::addColumn<QJsonObject>("vector");
        const QJsonObject section = protocolVectors().value(QStringLiteral("announcement")).toObject();
        QCOMPARE(section.value(QStringLiteral("maxUtf16Units")).toInt(), 240);
        const QJsonArray vectors = section.value(QStringLiteral("vectors")).toArray();
        QVERIFY(vectors.size() >= 8);
        for (const QJsonValue& v : vectors) QTest::newRow(qPrintable(v.toObject().value(QStringLiteral("name")).toString())) << v.toObject();
    }
    void announcementVectorsAgainstTheSchema() {
        QFETCH(QJsonObject, vector);
        const QString text = expandParts(vector.value(QStringLiteral("parts")).toArray());
        QCOMPARE(text.size(), vector.value(QStringLiteral("utf16Units")).toInt());          // QString counts UTF-16 units, as core/config does
        QCOMPARE(text.toUcs4().size(), vector.value(QStringLiteral("codePoints")).toInt());
        const QByteArray bytes = frame("announcement.set", QJsonDocument(QJsonObject{{"text", text}}).toJson(QJsonDocument::Compact));
        QCOMPARE(named(checkClientMessage(bytes)), QByteArray(vector.value(QStringLiteral("schemaAccepts")).toBool() ? "ok" : "invalid_payload"));
        // a text the schema refuses is never one the wall would ack; the other way round is the point of the vectors
        if (!vector.value(QStringLiteral("schemaAccepts")).toBool()) QCOMPARE(vector.value(QStringLiteral("reply")).toString(), QStringLiteral("invalid_payload"));
    }

    /// X2: the schema refuses exactly the point (0, 0) and names the field (the same file is run against the real server and the page).
    void coordinateVectorsAgainstTheSchema_data() {
        QTest::addColumn<QJsonObject>("vector");
        const QJsonArray vectors = protocolVectors().value(QStringLiteral("coordinates")).toObject().value(QStringLiteral("vectors")).toArray();
        QVERIFY(vectors.size() >= 5);
        for (const QJsonValue& v : vectors) QTest::newRow(qPrintable(v.toObject().value(QStringLiteral("name")).toString())) << v.toObject();
    }
    void coordinateVectorsAgainstTheSchema() {
        QFETCH(QJsonObject, vector);
        const QJsonObject payload{{"lat", vector.value(QStringLiteral("lat")).toDouble()}, {"lng", vector.value(QStringLiteral("lng")).toDouble()}, {"source", "manual"}};
        const bool accepts = vector.value(QStringLiteral("schemaAccepts")).toBool();
        QCOMPARE(named(checkClientMessage(frame("location.setCoords", QJsonDocument(payload).toJson(QJsonDocument::Compact)))), QByteArray(accepts ? "ok" : "invalid_payload"));
        const std::optional<QString> field = checkClientPayload(QStringLiteral("location.setCoords"), payload);
        QCOMPARE(field.has_value(), !accepts);
        if (field) QCOMPARE(*field, vector.value(QStringLiteral("field")).toString());
        QCOMPARE(vector.value(QStringLiteral("reply")).toString(), QString::fromLatin1(accepts ? "ack" : "invalid_payload"));
    }

    void fieldNames() {
        const auto field = [](const char* type, const QJsonObject& payload) { return checkClientPayload(QString::fromLatin1(type), payload).value_or(QStringLiteral("(valid)")); };
        QCOMPARE(field("slideshow.goto", {{"page", -1}}), QStringLiteral("page"));
        QCOMPARE(field("slideshow.goto", {}), QStringLiteral("page"));
        QCOMPARE(field("hijri.correction.set", {{"delta", 1}, {"forMonth", QJsonObject{{"year", 1355}, {"month", 1}}}}), QStringLiteral("forMonth.year"));
        QCOMPARE(field("slideshow.next", {{"index", 1}}), QStringLiteral("index"));
        // A name made of anything unusual is not echoed back.
        const QString odd = field("slideshow.next", {{QStringLiteral("<b>x</b>"), 1}});
        QVERIFY2(!odd.contains(QLatin1Char('<')), qPrintable(odd));
    }

    void errorCodesMatchTheSchema() {
        const QStringList wire = SchemaValidator::builtIn().enumStrings(QStringLiteral("ErrorCode"));
        QCOMPARE(wire.size(), kErrorCodeCount);
        QStringList mine;
        for (int i = 0; i < kErrorCodeCount; ++i) {
            const auto code = static_cast<ErrorCode>(i);
            mine << QString::fromLatin1(codeName(code));
            const QString text = messageAr(code);
            QVERIFY(!text.isEmpty() && text.size() <= 200);
            QVERIFY2(!text.contains(QRegularExpression(QStringLiteral("[A-Za-z0-9_]"))), codeName(code));
            // UX-C10: the page's refresh button asks the wall for its state; it does not reload the page. A message that needs a reload says close and reopen.
            QVERIFY2(!text.contains(QStringLiteral("حدّث الصفحة")), codeName(code));
        }
        QCOMPARE(QSet<QString>(mine.begin(), mine.end()), QSet<QString>(wire.begin(), wire.end()));
    }

    /// Ruling 858 (S2; glossary G01, G02, G03, G25, G39): no text the page shows for an error holds a word 1.0.4 retired, so a copied line cannot bring it back.
    void noMessageUsesARetiredWord() {
        const QStringList retired = {QStringLiteral("هاتف"), QStringLiteral("هواتف"), QStringLiteral("اقتران"), QStringLiteral("الاقتران"), QStringLiteral("أعد المحاولة"),
                                     QStringLiteral("رمز الاقتران"), QStringLiteral("متابعة الركعات")};
        QStringList texts;
        for (int i = 0; i < kErrorCodeCount; ++i) texts << messageAr(static_cast<ErrorCode>(i));
        for (const ErrorReason r : {ErrorReason::HijriMonthEdge, ErrorReason::Restarting, ErrorReason::PairingClosed, ErrorReason::WrongCode}) texts << messageAr(r);
        for (const QString& text : texts)
            for (const QString& word : retired) QVERIFY2(!text.contains(word), qPrintable(text + QStringLiteral(" / ") + word));
    }

    /// UX-C11 (rulings 414 Q4b, 442): the page adds the support contact to every message that says to call support, and it knows which those
    /// are from vectors.json. This is the proof that the list is the server's: a messageAr that starts or stops saying «الدعم» fails here until the
    /// vector list (and with it the page's `SUPPORT_CODES`) is changed in the same commit.
    void theMessagesThatPointToSupportAreTheVectorsList() {
        const QJsonArray listed = protocolVectors().value(QStringLiteral("supportContact")).toObject().value(QStringLiteral("codesThatPointToSupport")).toArray();
        QSet<QString> expected;
        for (const QJsonValue& v : listed) expected.insert(v.toString());
        QVERIFY(!expected.isEmpty());
        QSet<QString> mine;
        for (int i = 0; i < kErrorCodeCount; ++i) {
            const auto code = static_cast<ErrorCode>(i);
            if (messageAr(code).contains(QStringLiteral("الدعم"))) mine.insert(QString::fromLatin1(codeName(code)));
        }
        QCOMPARE(mine, expected);
        // a reason replaces the code's text (README section 6): none of those may point to support, the page would not add the contact to it
        for (const ErrorReason r : {ErrorReason::HijriMonthEdge, ErrorReason::Restarting, ErrorReason::PairingClosed, ErrorReason::WrongCode}) QVERIFY2(!messageAr(r).contains(QStringLiteral("الدعم")), reasonName(r));
    }

    /// S11: the dispatch table plus the two auth types are exactly $defs/ClientType.
    void dispatchTableMatchesTheSchema() {
        QStringList mine = RemoteServer::dispatchedTypes();
        for (const QString& t : mine) QCOMPARE(static_cast<int>(classifyType(t)), static_cast<int>(TypeClass::Command));
        mine << QStringLiteral("auth.pair") << QStringLiteral("auth.resume");
        QStringList wire = SchemaValidator::builtIn().enumStrings(QStringLiteral("ClientType"));
        mine.sort();
        wire.sort();
        QCOMPARE(mine, wire);
        for (const QString& t : wire) QVERIFY2(SchemaValidator::builtIn().hasDefinition(QStringLiteral("ClientPayload.") + t), qPrintable(t));
    }

    void wallOnlyNamesMatchTheReadme() {
        const QString readme = QString::fromUtf8(readAll(kProtocolDir + QStringLiteral("README.md")));
        const int from = readme.indexOf(QStringLiteral("<!-- wallonly:begin -->"));
        const int to = readme.indexOf(QStringLiteral("<!-- wallonly:end -->"));
        QVERIFY(from > 0 && to > from);
        QSet<QString> names;
        auto it = QRegularExpression(QStringLiteral("`([a-z]+\\.[A-Za-z.]+)`")).globalMatch(readme.mid(from, to - from));
        while (it.hasNext()) names.insert(it.next().captured(1));
        names.remove(QStringLiteral("device.forget"));  // named in a "why" cell, not reserved
        const QStringList mine = wallOnlyTypes();
        QCOMPARE(QSet<QString>(mine.begin(), mine.end()), names);
        for (const QString& n : names) QCOMPARE(static_cast<int>(classifyType(n)), static_cast<int>(TypeClass::WallOnly));
    }

    void timeSyncOutcomesAreSchemaValues() {
        using mithnah::time::ProposalOutcome;
        for (const ProposalOutcome o : {ProposalOutcome::IgnoredSmall, ProposalOutcome::NeedsConfirmation, ProposalOutcome::Suppressed}) {
            const auto r = timeSyncReply(o);
            QVERIFY(r.synced);
            const QByteArray offset = o == ProposalOutcome::IgnoredSmall ? "-5" : "3600000";
            const QByteArray reply = "{\"v\":1,\"type\":\"time.synced\",\"id\":\"s1\",\"re\":\"c1\",\"payload\":{\"offsetMs\":" + offset + ",\"outcome\":\"" + r.value + "\"}}";
            QCOMPARE(checkServerMessage(reply).value_or(QStringLiteral("ok")), QStringLiteral("ok"));
        }
        for (const ProposalOutcome o : {ProposalOutcome::RejectedBeforeBuild, ProposalOutcome::RejectedOutOfRange}) QVERIFY(!timeSyncReply(o).synced);
    }

    /// Ruling 544: the schema requires a small offset only for `ignored`. `wall_confirm` and `suppressed` are valid at any offset (the wall's time in
    /// Doubt asks even under 2 minutes); what decides it is the wall's state, which the server test pins.
    void timeSyncedOffsetsFollowRuling544() {
        const auto check = [](const char* offset, const char* outcome) {
            const QByteArray reply = QByteArray("{\"v\":1,\"type\":\"time.synced\",\"id\":\"s1\",\"re\":\"c1\",\"payload\":{\"offsetMs\":") + offset + ",\"outcome\":\"" + outcome + "\"}}";
            return checkServerMessage(reply).value_or(QStringLiteral("ok"));
        };
        for (const char* offset : {"0", "-5", "119999", "-119999", "120000", "-120000", "3600000"}) {
            QCOMPARE(check(offset, "wall_confirm"), QStringLiteral("ok"));
            QCOMPARE(check(offset, "suppressed"), QStringLiteral("ok"));
        }
        for (const char* offset : {"0", "119999", "-119999"}) QCOMPARE(check(offset, "ignored"), QStringLiteral("ok"));
        for (const char* offset : {"120000", "-120000", "3600000"}) QVERIFY2(check(offset, "ignored") != QStringLiteral("ok"), offset);
    }

    void schemaCompilerRefusesWhatItDoesNotKnow() {
        QVERIFY(!SchemaValidator::compile("{").ok());
        QVERIFY(!SchemaValidator::compile("{\"$defs\":{\"A\":{\"type\":\"string\",\"contentMediaType\":\"x\"}}}").ok());
        QVERIFY(!SchemaValidator::compile("{\"$defs\":{\"A\":{\"$ref\":\"#/$defs/B\"}}}").ok());
        QVERIFY(SchemaValidator::builtIn().check(QStringLiteral("NoSuchDefinition"), QJsonValue(1)).has_value());
    }

    /// Ruling 6: the settings PIN is never accepted from the network, so nothing under remote/server may even name the PIN gate.
    void noPathToThePinGate() {
        const QDir dir(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/server"));
        const QStringList files = dir.entryList({QStringLiteral("*.cpp"), QStringLiteral("*.h")}, QDir::Files);
        QVERIFY(files.size() > 20);
        const QRegularExpression gate(QStringLiteral("\\b(authorize|setPin|clearPin|pinState|PinState|PinResult|hashPin|verifyPin|importSettings|exportSettings)\\b"));
        for (const QString& f : files) QVERIFY2(!QString::fromUtf8(readAll(dir.filePath(f))).contains(gate), qPrintable(f));
    }
};

QTEST_GUILESS_MAIN(TestRemoteProtocol)
#include "test_remote_protocol.moc"
