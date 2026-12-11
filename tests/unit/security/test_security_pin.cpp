// PIN format (4-8 ASCII digits only), hashing with a stored iteration count, and fail-closed matching of malformed records.
#include <QtTest>

#include "security/pbkdf2.h"
#include "security/pin.h"
#include "test_random.h"

using namespace mithnah::security;

class TestSecurityPin : public QObject {
    Q_OBJECT
private slots:
    void format_data() {
        QTest::addColumn<QString>("pin");
        QTest::addColumn<bool>("valid");
        QTest::newRow("4") << QStringLiteral("0000") << true;
        QTest::newRow("8") << QStringLiteral("12345678") << true;
        QTest::newRow("3") << QStringLiteral("123") << false;
        QTest::newRow("9") << QStringLiteral("123456789") << false;
        QTest::newRow("empty") << QString() << false;
        QTest::newRow("letter") << QStringLiteral("12a4") << false;
        QTest::newRow("space") << QStringLiteral("12 34") << false;
        QTest::newRow("arabic-indic") << QStringLiteral("١٢٣٤") << false;
        QTest::newRow("extended-arabic-indic") << QStringLiteral("۱۲۳۴") << false;
        QTest::newRow("fullwidth") << QStringLiteral("１２３４") << false;
        QTest::newRow("sign") << QStringLiteral("-1234") << false;
    }
    void format() {
        QFETCH(QString, pin);
        QFETCH(bool, valid);
        QCOMPARE(isValidPinFormat(pin), valid);
    }

    void hashAndMatch() {
        test::SeededRandom rnd("pin");
        auto h = makePinHash(QStringLiteral("2468"), rnd, 1000);
        QVERIFY(h.ok());
        QCOMPARE(h.value().iterations, 1000);
        QCOMPARE(h.value().salt.size(), kPinSaltBytes);
        QCOMPARE(h.value().hash, pbkdf2HmacSha256("2468", h.value().salt, 1000, 32));
        QVERIFY(pinMatches(QStringLiteral("2468"), h.value()));
        QVERIFY(!pinMatches(QStringLiteral("2469"), h.value()));
        QVERIFY(!pinMatches(QStringLiteral("02468"), h.value()));
        QVERIFY(!pinMatches(QStringLiteral("٢٤٦٨"), h.value()));
        // A second hash of the same PIN has a different salt and hash.
        auto h2 = makePinHash(QStringLiteral("2468"), rnd, 1000);
        QVERIFY(h2.value().salt != h.value().salt);
        QVERIFY(h2.value().hash != h.value().hash);
    }

    void defaultIterationCount() {
        test::SeededRandom rnd("default");
        auto h = makePinHash(QStringLiteral("1357"), rnd);
        QVERIFY(h.ok());
        QCOMPARE(h.value().iterations, 120000);
    }

    void makeRejects() {
        test::SeededRandom rnd("x");
        QCOMPARE(makePinHash(QStringLiteral("12"), rnd, 10).error().code, std::string(kErrPinFormat));
        QCOMPARE(makePinHash(QStringLiteral("1234"), rnd, 0).error().code, std::string(kErrInternal));
        QCOMPARE(makePinHash(QStringLiteral("1234"), rnd, kPinMaxIterations + 1).error().code, std::string(kErrInternal));
    }

    void malformedRecordNeverMatches() {
        test::SeededRandom rnd("m");
        const PinHash good = makePinHash(QStringLiteral("1111"), rnd, 10).value();
        PinHash bad = good;
        bad.iterations = 0;
        QVERIFY(!pinMatches(QStringLiteral("1111"), bad));
        bad = good;
        bad.iterations = kPinMaxIterations + 1;
        QVERIFY(!pinMatches(QStringLiteral("1111"), bad));
        bad = good;
        bad.salt.chop(1);
        QVERIFY(!pinMatches(QStringLiteral("1111"), bad));
        bad = good;
        bad.hash.clear();
        QVERIFY(!pinMatches(QStringLiteral("1111"), bad));
        QVERIFY(!pinMatches(QStringLiteral("1111"), PinHash()));
        QVERIFY(pinMatches(QStringLiteral("1111"), good));
    }
};

QTEST_APPLESS_MAIN(TestSecurityPin)
#include "test_security_pin.moc"
