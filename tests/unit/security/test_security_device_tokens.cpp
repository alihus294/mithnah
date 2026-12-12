// Device tokens: strict 43-char base64url, SHA-256 of the raw bytes, lookup over every record, id/name rules, sliding expiry.
#include <QtTest>

#include <QCryptographicHash>

#include "security/device_tokens.h"
#include "test_random.h"

using namespace mithnah::security;

namespace {
constexpr std::int64_t kDay = 24LL * 60 * 60 * 1000;
constexpr std::int64_t kT0 = 1767225600000LL;

DeviceRecord rec(const QString& id, const QByteArray& raw, std::int64_t lastSeen) {
    return DeviceRecord{id, QStringLiteral("هاتف"), deviceTokenHash(raw), lastSeen, lastSeen};
}
}  // namespace

class TestSecurityDeviceTokens : public QObject {
    Q_OBJECT
private slots:
    void encodeDecode() {
        test::SeededRandom rnd("tok");
        for (int i = 0; i < 200; ++i) {
            const QByteArray raw = rnd.bytes(32);
            const QString t = encodeDeviceToken(raw);
            QCOMPARE(t.size(), 43);
            QVERIFY(!t.contains(QLatin1Char('=')) && !t.contains(QLatin1Char('+')) && !t.contains(QLatin1Char('/')));
            const auto back = decodeDeviceToken(t);
            QVERIFY(back.has_value());
            QCOMPARE(*back, raw);
        }
    }

    void decodeIsStrict() {
        const QString good = encodeDeviceToken(QByteArray(32, '\x11'));
        QVERIFY(decodeDeviceToken(good));
        QVERIFY(!decodeDeviceToken(good.left(42)));
        QVERIFY(!decodeDeviceToken(good + QLatin1Char('A')));
        QVERIFY(!decodeDeviceToken(good + QLatin1Char('=')));
        QString plus = good;
        plus[3] = QLatin1Char('+');
        QVERIFY(!decodeDeviceToken(plus));
        QString space = good;
        space[0] = QLatin1Char(' ');
        QVERIFY(!decodeDeviceToken(space));
        // Same 32 bytes, non-zero unused low bits in the last char: a second spelling, refused.
        QString alt = good;
        const QString alphabet = QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_");
        const int idx = alphabet.indexOf(good.at(42));
        alt[42] = alphabet.at(idx ^ 1);
        QCOMPARE(QByteArray::fromBase64(alt.toLatin1(), QByteArray::Base64UrlEncoding), QByteArray(32, '\x11'));
        QVERIFY(!decodeDeviceToken(alt));
        QVERIFY(!decodeDeviceToken(QString()));
    }

    void hashIsOfRawBytes() {
        const QByteArray raw(32, '\x42');
        QCOMPARE(deviceTokenHash(raw), QCryptographicHash::hash(raw, QCryptographicHash::Sha256));
        QCOMPARE(deviceTokenHash(raw).size(), 32);
    }

    void findChecksEveryRecord() {
        test::SeededRandom rnd("find");
        QVector<DeviceRecord> devs;
        QVector<QByteArray> raws;
        for (int i = 0; i < 8; ++i) {
            raws.append(rnd.bytes(32));
            devs.append(rec(QStringLiteral("d_%1").arg(i, 16, 10, QLatin1Char('0')), raws.last(), kT0));
        }
        for (int i = 0; i < 8; ++i) QCOMPARE(findDeviceByToken(devs, encodeDeviceToken(raws.at(i))), std::optional<int>(i));
        QVERIFY(!findDeviceByToken(devs, encodeDeviceToken(rnd.bytes(32))));
        QVERIFY(!findDeviceByToken(devs, QStringLiteral("not-a-token")));
        QVERIFY(!findDeviceByToken(devs, QString()));
        // A record whose hash equals the probe used for malformed input must not be matched by malformed input.
        devs.append(rec(QStringLiteral("d_ffffffffffffffff"), QByteArray(32, '\0'), kT0));
        QVERIFY(!findDeviceByToken(devs, QStringLiteral("garbage")));
    }

    void idsAndNames() {
        QVERIFY(isValidDeviceId(QStringLiteral("d_0123456789abcdef")));
        QVERIFY(!isValidDeviceId(QStringLiteral("d_0123456789ABCDEF")));
        QVERIFY(!isValidDeviceId(QStringLiteral("d_0123456789abcde")));
        QVERIFY(!isValidDeviceId(QStringLiteral("x_0123456789abcdef")));
        QVERIFY(isValidDeviceName(QStringLiteral("هاتف الإمام")));
        QVERIFY(isValidDeviceName(QString(40, QLatin1Char('a'))));
        QVERIFY(!isValidDeviceName(QString(41, QLatin1Char('a'))));
        QVERIFY(!isValidDeviceName(QString()));
        QVERIFY(!isValidDeviceName(QStringLiteral("   ")));
        QVERIFY(!isValidDeviceName(QStringLiteral("a‮b")));
    }

    // Decision 6: the order of the records decides, whatever their instants say.
    void leastRecentlyUsedIsTheFirstRecord() {
        QVector<DeviceRecord> devs;
        QSet<QString> connected;
        for (int i = 0; i < kMaxDevices; ++i) {
            QVERIFY(!deviceToEvict(devs, {}).has_value());
            const QString id = QStringLiteral("d_000000000000000%1").arg(i);
            devs.append(rec(id, QByteArray(32, static_cast<char>(i + 1)), kT0 - i * 400 * kDay));  // the first has the NEWEST lastSeen
        }
        QCOMPARE(deviceToEvict(devs, {}).value(), 0);
        connected << devs[0].id << devs[1].id;
        QCOMPARE(deviceToEvict(devs, connected).value(), 2);
        for (const DeviceRecord& d : devs) connected << d.id;
        QCOMPARE(deviceToEvict(devs, connected).value(), 0);
    }
};

QTEST_APPLESS_MAIN(TestSecurityDeviceTokens)
#include "test_security_device_tokens.moc"
