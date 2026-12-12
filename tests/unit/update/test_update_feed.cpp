// Signed feed latest.json (core/update/feed.h): signature first, strict parse, package choice.
#include <QJsonArray>
#include <QJsonObject>
#include <QtTest>

#include "update/feed.h"
#include "update/update_errors.h"
#include "update_test_support.h"

using namespace mithnah;
using namespace mithnah::update;
using namespace mithnah::update::test;

namespace {

QJsonObject pkg(const char* kind, const char* url, const char* base = nullptr) {
    QJsonObject p;
    p.insert("kind", kind);
    p.insert("url", url);
    p.insert("size", 1234);
    p.insert("sha512", QString(128, QLatin1Char('a')));
    if (base) p.insert("baseVersion", base);
    return p;
}

QJsonObject feedObject() {
    QJsonObject o;
    o.insert("format", 1);
    o.insert("product", "mithnah");
    o.insert("version", "1.4.0");
    o.insert("packages", QJsonArray{pkg("full", "https://x/full.mup"), pkg("delta", "https://x/d132.mup", "1.3.2")});
    return o;
}

common::Result<Feed> parseSigned(const QJsonObject& o, const char* key = "test-key-a") {
    const QByteArray json = toJson(o);
    return parseSignedFeed(json, ed25519Sign(testSeed(key), json), trustA());
}

}  // namespace

class TestUpdateFeed : public QObject {
    Q_OBJECT

private slots:
    void parsesAndChooses() {
        auto f = parseSigned(feedObject());
        QVERIFY2(f.ok(), f.ok() ? "" : f.error().message.c_str());
        QCOMPARE(f.value().packages.size(), size_t(2));
        auto delta = choosePackage(f.value(), Version{1, 3, 2}, {});
        QVERIFY(delta.ok());
        QCOMPARE(delta.value().kind, PackageKind::Delta);
        auto full = choosePackage(f.value(), Version{1, 2, 0}, {});
        QVERIFY(full.ok());
        QCOMPARE(full.value().kind, PackageKind::Full);
        QCOMPARE(choosePackage(f.value(), Version{1, 4, 0}, {}).error().code, std::string(errors::kNoPackage));
        QCOMPARE(choosePackage(f.value(), Version{2, 0, 0}, {}).error().code, std::string(errors::kNoPackage));
        QCOMPARE(choosePackage(f.value(), Version{1, 3, 2}, {Version{1, 4, 0}}).error().code, std::string(errors::kNoPackage));
    }

    // After a delta was refused on this install (update.wrong_base: an installed file was changed), the caller must be able to get the
    // full package instead; otherwise the same delta would be chosen and refused for ever.
    void fullPackageWhenDeltaDidNotFit() {
        auto f = parseSigned(feedObject());
        QVERIFY(f.ok());
        auto full = choosePackage(f.value(), Version{1, 3, 2}, {}, DeltaPolicy::FullOnly);
        QVERIFY(full.ok());
        QCOMPARE(full.value().kind, PackageKind::Full);
        QJsonObject onlyDelta = feedObject();
        onlyDelta.insert("packages", QJsonArray{pkg("delta", "https://x/d132.mup", "1.3.2")});
        auto d = parseSigned(onlyDelta);
        QVERIFY(d.ok());
        QCOMPARE(choosePackage(d.value(), Version{1, 3, 2}, {}, DeltaPolicy::FullOnly).error().code, std::string(errors::kNoPackage));
    }

    void signatureCheckedFirst() {
        const QByteArray json = toJson(feedObject());
        const QByteArray sig = ed25519Sign(testSeed("test-key-a"), json);
        QByteArray tampered = json;
        tampered.replace("1.4.0", "1.5.0");
        QCOMPARE(parseSignedFeed(tampered, sig, trustA()).error().code, std::string(errors::kBadSignature));
        QCOMPARE(parseSigned(feedObject(), "test-key-b").error().code, std::string(errors::kBadSignature));
        QCOMPARE(parseSignedFeed(json, sig, TrustedKeys{}).error().code, std::string(errors::kNoTrustedKey));
        // Garbage that is validly signed is still refused by the parser (not crashed).
        const QByteArray garbage = "[1,2";
        QCOMPARE(parseSignedFeed(garbage, ed25519Sign(testSeed("test-key-a"), garbage), trustA()).error().code, std::string(errors::kBadFeed));
    }

    void strictParse() {
        QJsonObject o = feedObject();
        o.insert("extra", true);
        QCOMPARE(parseSigned(o).error().code, std::string(errors::kBadFeed));
        o = feedObject();
        o.insert("product", "other");
        QCOMPARE(parseSigned(o).error().code, std::string(errors::kWrongProduct));
        o = feedObject();
        QJsonObject p = pkg("full", "https://x");
        p.insert("size", -1);
        o.insert("packages", QJsonArray{p});
        QCOMPARE(parseSigned(o).error().code, std::string(errors::kBadFeed));
        p = pkg("full", "https://x");
        p.insert("sha512", QString(128, QLatin1Char('A')));
        o.insert("packages", QJsonArray{p});
        QCOMPARE(parseSigned(o).error().code, std::string(errors::kBadFeed));
        o.insert("packages", QJsonArray{pkg("delta", "https://x")});  // delta without base
        QCOMPARE(parseSigned(o).error().code, std::string(errors::kBadFeed));
        o.insert("packages", QJsonArray{});
        QCOMPARE(parseSigned(o).error().code, std::string(errors::kBadFeed));
    }
};

QTEST_APPLESS_MAIN(TestUpdateFeed)
#include "test_update_feed.moc"
