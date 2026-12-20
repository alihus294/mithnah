// The device's half of the package rules (docs/rebuild/UPDATE-PACKAGE-RULES.md, rulings 446, 447): the shared vectors tests/data/update_package_rules.json
// through core/update, and the launcher's rule beside it where a whole range is compared. The launcher's own run of the vectors is
// tests/unit/launcher/test_launcher_rules.cpp, the builder's tests/unit/update/test_update_tools.py.
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QtTest>

#include "launcher/core/formats.h"
#include "update/feed.h"
#include "update/manifest.h"
#include "update/path_rules.h"
#include "update/update_errors.h"
#include "update/zip_reader.h"

using namespace mithnah;
using namespace mithnah::update;

namespace {

QByteArray rowBytes(const QJsonObject& row) {
    if (row.contains(QStringLiteral("path"))) return row.value(QStringLiteral("path")).toString().toUtf8();
    return QByteArray::fromHex(row.value(QStringLiteral("utf8_hex")).toString().toLatin1());
}

/// A signed-manifest document that names `paths`, one byte each.
QByteArray manifestOf(const QJsonArray& paths, const QJsonValue& size = 1) {
    QJsonArray files;
    for (const QJsonValue& p : paths) {
        files.append(QJsonObject{{QStringLiteral("path"), p}, {QStringLiteral("size"), size}, {QStringLiteral("sha512"), QString(128, QLatin1Char('a'))},
                                 {QStringLiteral("source"), QStringLiteral("package")}});
    }
    const QJsonObject o{{QStringLiteral("format"), 1}, {QStringLiteral("product"), QStringLiteral("mithnah")}, {QStringLiteral("version"), QStringLiteral("1.2.3")},
                        {QStringLiteral("kind"), QStringLiteral("full")}, {QStringLiteral("files"), files}};
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

bool launcherTakes(const QString& path) { return launcher::isSafeRelativePath(path.toUtf8().toStdString()); }

}  // namespace

class TestUpdateRules : public QObject {
    Q_OBJECT

private:
    QJsonObject v_;

private slots:
    void initTestCase() {
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/data/update_package_rules.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        v_ = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(v_.value(QStringLiteral("format")).toInt(), 1);
        QVERIFY(v_.value(QStringLiteral("paths")).toArray().size() > 100);
        QVERIFY(v_.value(QStringLiteral("trees")).toArray().size() > 10);
        QVERIFY(v_.value(QStringLiteral("released")).toObject().value(QStringLiteral("paths")).toArray().size() >= 411);
    }

    void vectorsDevice() {
        const QJsonArray rows = v_.value(QStringLiteral("paths")).toArray();
        for (const QJsonValue& r : rows) {
            const QJsonObject row = r.toObject();
            const QByteArray bytes = rowBytes(row);
            const bool accept = row.value(QStringLiteral("device")).toString() == QLatin1String("accept");
            const QByteArray what = row.value(QStringLiteral("rule")).toString().toLatin1() + ' ' + bytes.toPercentEncoding();
            const auto got = validatePackagePathUtf8(bytes);
            QVERIFY2(got.ok() == accept, what.constData());
            if (!accept) QCOMPARE(got.error().code, std::string(errors::kBadPath));
            QVERIFY2(launcher::isSafeRelativePath(bytes.toStdString()) == accept, what.constData());
            // The same path in a signed manifest. (Bytes that are not UTF-8 cannot stand in a JSON text.)
            if (row.contains(QStringLiteral("path"))) QVERIFY2(parseManifest(manifestOf({row.value(QStringLiteral("path"))})).ok() == accept, what.constData());
        }
    }

    void vectorsTrees() {
        const QJsonArray rows = v_.value(QStringLiteral("trees")).toArray();
        for (const QJsonValue& r : rows) {
            const QJsonObject row = r.toObject();
            const QByteArray json = manifestOf(row.value(QStringLiteral("paths")).toArray());
            const bool accept = row.value(QStringLiteral("device")).toString() == QLatin1String("accept");
            const auto got = parseManifest(json);
            QVERIFY2(got.ok() == accept, json.constData());
            if (!accept) QCOMPARE(got.error().code, std::string(errors::kBadPath));
        }
    }

    void releasedPathsStayAccepted() {
        const QJsonArray paths = v_.value(QStringLiteral("released")).toObject().value(QStringLiteral("paths")).toArray();
        for (const QJsonValue& p : paths) QVERIFY2(validatePackagePathUtf8(p.toString().toUtf8()).ok(), qPrintable(p.toString()));
        QVERIFY(parseManifest(manifestOf(paths)).ok());
    }

    void limitsMatchHeaders() {
        const QJsonObject l = v_.value(QStringLiteral("limits")).toObject();
        const auto is = [&l](const char* key, qint64 value) { return static_cast<qint64>(l.value(QLatin1String(key)).toDouble(-1)) == value; };
        QCOMPARE(l.size(), 8);
        QVERIFY(is("files", kMaxFiles));
        QVERIFY(is("file_bytes", kMaxFileBytes));
        QVERIFY(is("tree_bytes", kMaxTreeBytes));
        QVERIFY(is("manifest_bytes", kMaxManifestBytes));
        QVERIFY(is("package_bytes", kMaxPackageBytes));
        QVERIFY(is("package_bytes", kMaxZipBytes));
        QVERIFY(is("zip_entries", kMaxZipEntries));
        QVERIFY(is("feed_bytes", kMaxFeedBytes));
        QVERIFY(is("feed_packages", kMaxFeedPackages));
    }

    void limitsAreApplied() {
        QJsonArray many;
        for (int i = 0; i < kMaxFiles; ++i) many.append(QStringLiteral("f%1").arg(i));
        QVERIFY(parseManifest(manifestOf(many)).ok());
        many.append(QStringLiteral("one more"));
        QCOMPARE(parseManifest(manifestOf(many)).error().code, std::string(errors::kTooLarge));
        const double file = static_cast<double>(kMaxFileBytes);
        QVERIFY(parseManifest(manifestOf({QStringLiteral("a")}, file)).ok());
        QVERIFY(!parseManifest(manifestOf({QStringLiteral("a")}, file + 1)).ok());
        QVERIFY(parseManifest(manifestOf({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d")}, file)).ok());  // 1 GiB
        QCOMPARE(parseManifest(manifestOf({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d"), QStringLiteral("e")}, file)).error().code,
                 std::string(errors::kTooLarge));
    }

    void bmpDigitTableMatchesQt() {
        QSet<int> listed, qt;
        const QJsonArray zeros = v_.value(QStringLiteral("bmp_decimal_zeros")).toArray();
        for (const QJsonValue& z : zeros) {
            for (int i = 0; i < 10; ++i) listed.insert(z.toString().toInt(nullptr, 16) + i);
        }
        for (int u = 0; u < 0x10000; ++u) {
            if (QChar(static_cast<ushort>(u)).isDigit()) qt.insert(u);
        }
        QCOMPARE(zeros.size(), 37);
        QCOMPARE(listed, qt);
    }

    // One code point behind "a~" (P10), as a whole name (P3-P9), and inside "con?n$" and "com?" (P11): the launcher says what the device says.
    void launcherEqualsDeviceOnEveryBmpCharacter() {
        QStringList wrong;
        for (int u = 0; u < 0x10000; ++u) {
            const QChar c(static_cast<ushort>(u));
            if (c.isSurrogate()) continue;
            for (const QString& p : {QStringLiteral("a~") + c, QString(c), QStringLiteral("con") + c + QStringLiteral("n$.x"), QStringLiteral("com") + c,
                                     QStringLiteral(".m") + c + QStringLiteral("thnah-tree")}) {
                if (validatePackagePath(p).ok() != launcherTakes(p)) wrong << QString::number(u, 16) + QLatin1Char(' ') + p;
            }
        }
        QVERIFY2(wrong.isEmpty(), qPrintable(wrong.mid(0, 10).join(QStringLiteral(", "))));
    }
};

QTEST_GUILESS_MAIN(TestUpdateRules)
#include "test_update_rules.moc"
