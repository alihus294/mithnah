// PBKDF2-HMAC-SHA256 against published vectors (RFC 7914 section 11) and against an independent implementation (Python 3
// hashlib.pbkdf2_hmac, values computed once and pasted here), plus the constant-time compare. Also prints the time of the
// production iteration count (120,000) on this machine; it is reported, not asserted.
#include <QtTest>

#include <QElapsedTimer>

#include "security/pbkdf2.h"
#include "security/pin.h"

using namespace mithnah::security;

class TestSecurityPbkdf2 : public QObject {
    Q_OBJECT
private slots:
    void vectors_data() {
        QTest::addColumn<QByteArray>("password");
        QTest::addColumn<QByteArray>("salt");
        QTest::addColumn<int>("iterations");
        QTest::addColumn<int>("length");
        QTest::addColumn<QByteArray>("expectedHex");
        // RFC 7914 section 11 (both 64 bytes: two PRF blocks).
        QTest::newRow("rfc7914-1") << QByteArray("passwd") << QByteArray("salt") << 1 << 64
                                   << QByteArray("55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc"
                                                 "49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783");
        QTest::newRow("rfc7914-2") << QByteArray("Password") << QByteArray("NaCl") << 80000 << 64
                                   << QByteArray("4ddcd8f60b98be21830cee5ef22701f9641a4418d04c0414aeff08876b34ab56"
                                                 "a1d425a1225833549adb841b51c9b3176a272bdebba1d078478f62b397f33c8d");
        // Python hashlib.pbkdf2_hmac('sha256', ...).
        QTest::newRow("c1-32") << QByteArray("password") << QByteArray("salt") << 1 << 32
                               << QByteArray("120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");
        QTest::newRow("c2-32") << QByteArray("password") << QByteArray("salt") << 2 << 32
                               << QByteArray("ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");
        QTest::newRow("c4096-32") << QByteArray("password") << QByteArray("salt") << 4096 << 32
                                  << QByteArray("c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");
        QTest::newRow("c4096-40") << QByteArray("passwordPASSWORDpassword") << QByteArray("saltSALTsaltSALTsaltSALTsaltSALTsalt")
                                  << 4096 << 40
                                  << QByteArray("348c89dbcbd32b2f32d814b8116e84cf2b17347ebc1800181c4e2a1fb8dd53e1c635518c7dac47e9");
        QTest::newRow("nul-bytes") << QByteArray("pass\0word", 9) << QByteArray("sa\0lt", 5) << 4096 << 16
                                   << QByteArray("89b69d0516f829893c696226650a8687");
        QTest::newRow("long-password") << QByteArray(100, 'x') << QByteArray("salt") << 3 << 32
                                       << QByteArray("59bfa49750dd5462ce38370a1e7abe0736ff334cf1c2f0d84f23a03435d660d1");
        QByteArray salt16;
        for (int i = 0; i < 16; ++i) salt16.append(static_cast<char>(i));
        QTest::newRow("pin-120k") << QByteArray("1234") << salt16 << 120000 << 32
                                  << QByteArray("5070321ca34dbdafe9b25371d1c0f83bcafe073fbae1f2274f00a6d6c68e9899");
    }
    void vectors() {
        QFETCH(QByteArray, password);
        QFETCH(QByteArray, salt);
        QFETCH(int, iterations);
        QFETCH(int, length);
        QFETCH(QByteArray, expectedHex);
        QCOMPARE(pbkdf2HmacSha256(password, salt, iterations, length).toHex(), expectedHex);
    }

    void invalidParametersGiveEmpty() {
        QVERIFY(pbkdf2HmacSha256("p", "s", 0, 32).isEmpty());
        QVERIFY(pbkdf2HmacSha256("p", "s", -5, 32).isEmpty());
        QVERIFY(pbkdf2HmacSha256("p", "s", 1, 0).isEmpty());
    }

    void constantTimeCompare() {
        QVERIFY(constantTimeEquals(QByteArray(), QByteArray()));
        QVERIFY(constantTimeEquals(QByteArray("abc"), QByteArray("abc")));
        QVERIFY(!constantTimeEquals(QByteArray("abc"), QByteArray("abd")));
        QVERIFY(!constantTimeEquals(QByteArray("abc"), QByteArray("abcd")));
        QByteArray a(32, '\0');
        for (int i = 0; i < 32; ++i) {
            QByteArray b = a;
            b[i] = static_cast<char>(0x80);  // a difference in any single byte, high bit included
            QVERIFY(!constantTimeEquals(a, b));
        }
    }

    void timing120k() {
        // Reported for the director (work order 3B: "report PBKDF2 120k iteration time"); not a gate.
        const QByteArray salt(16, '\x5a');
        QElapsedTimer t;
        t.start();
        constexpr int kRuns = 3;
        for (int i = 0; i < kRuns; ++i) QCOMPARE(pbkdf2HmacSha256("12345678", salt, kPinIterations, 32).size(), 32);
        qInfo("event=pbkdf2.timing iterations=%d runs=%d mean_ms=%.1f", kPinIterations, kRuns,
              static_cast<double>(t.elapsed()) / kRuns);
    }
};

QTEST_APPLESS_MAIN(TestSecurityPbkdf2)
#include "test_security_pbkdf2.moc"
