// Redaction with secrets in the real formats of this project (remote/protocol/README.md 3.1, DIRECTOR-VERDICT): 6-digit pair codes,
// 4-8 digit PINs in any digit script, 43-char base64url pair/device tokens, 64-hex SHA-256 token hashes and PBKDF2 hashes, the
// "#p=<token>" fragment of the QR URL. Properties: no secret substring survives in any context; things that merely look numeric
// survive; redact() is idempotent.
#include <QtTest>

#include <random>

#include "log/redact.h"

using mithnah::log::isSensitiveKey;
using mithnah::log::redact;

namespace {

// 43-char base64url, exactly like a 256-bit CSPRNG token, from a seeded generator so the test is deterministic.
QStringList makeTokens(int count) {
    std::mt19937 gen(12345);
    QStringList out;
    for (int i = 0; i < count; ++i) {
        QByteArray raw(32, 0);
        for (char& c : raw) c = static_cast<char>(gen() & 0xff);
        out << QString::fromLatin1(raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    }
    return out;
}

QString hex64(unsigned seed) {
    std::mt19937 gen(seed);
    QByteArray raw(32, 0);
    for (char& c : raw) c = static_cast<char>(gen() & 0xff);
    return QString::fromLatin1(raw.toHex());
}

}  // namespace

class TestLogRedact : public QObject {
    Q_OBJECT
private slots:
    void tokenShapeIsGeneratedAsDocumented() {
        const QStringList tokens = makeTokens(3);
        for (const QString& t : tokens) QCOMPARE(t.size(), 43);
    }

    void deviceAndPairTokensNeverSurviveInAnyContext() {
        const QStringList tokens = makeTokens(3000);
        const QStringList templates = {
            QStringLiteral("%1"),
            QStringLiteral("token=%1"),
            QStringLiteral("deviceToken: %1 ok"),
            QStringLiteral("{\"token\":\"%1\",\"x\":1}"),
            QStringLiteral("auth.resume sent %1."),
            QStringLiteral("url http://192.168.1.20:8080/#p=%1"),
            QStringLiteral("open 'http://192.168.1.20:8080/#p=%1' now"),
            QStringLiteral("GET /api/%1/x"),
            QStringLiteral("(%1)"),
            QStringLiteral("Authorization: Bearer %1"),
            QStringLiteral("a,%1,b"),
            QStringLiteral("event=auth.pair method=qr secret=%1 result=ok"),
        };
        int checked = 0;
        for (const QString& tok : tokens) {
            for (const QString& tpl : templates) {
                const QString in = tpl.arg(tok);
                const QString out = redact(in);
                if (out.contains(tok)) QFAIL(qPrintable(QStringLiteral("token leaked: in=[%1] out=[%2]").arg(in, out)));
                ++checked;
            }
        }
        QCOMPARE(checked, 3000 * templates.size());
    }

    void hex64TokensAndHashesNeverSurvive() {
        for (unsigned seed = 1; seed <= 500; ++seed) {
            const QString h = hex64(seed);
            QCOMPARE(h.size(), 64);
            for (const QString& in : {h, h.toUpper(), QStringLiteral("hash=") + h, QStringLiteral("sha256:%1.").arg(h),
                                      QStringLiteral("{\"pinHash\":\"%1\",\"salt\":\"%2\"}").arg(h, h.left(32)),
                                      QStringLiteral("settingsPinHash=%1").arg(h), QStringLiteral("tokenHash_%1_end").arg(h)}) {
                const QString out = redact(in);
                QVERIFY2(!out.contains(h) && !out.contains(h.toUpper()) && !out.contains(h.left(32)),
                         qPrintable(QStringLiteral("hex leaked: in=[%1] out=[%2]").arg(in, out)));
            }
        }
    }

    void hexRunsWithoutMixedCharacterClassesAndShortSaltsAreRemoved() {
        // The base64url rule needs two character classes; these have one, or are shorter than 40, so only the hex rule can catch them.
        const QString digitsOnly = QString(64, QLatin1Char('7'));
        const QString lettersOnly = QStringLiteral("abcdefabcdefabcdefabcdefabcdefabcdefabcdefabcdefabcdefabcdefabcd");
        const QString salt32 = QStringLiteral("00112233445566778899aabbccddeeff");
        const QString hex40 = QStringLiteral("da39a3ee5e6b4b0d3255bfef95601890afd80709");
        for (const QString& h : {digitsOnly, lettersOnly, salt32, hex40}) {
            for (const QString& in : {h, QStringLiteral("x %1 y").arg(h), QStringLiteral("(%1)").arg(h)}) {
                const QString out = redact(in);
                QVERIFY2(!out.contains(h), qPrintable(QStringLiteral("hex leaked: in=[%1] out=[%2]").arg(in, out)));
            }
        }
    }

    void fragmentValueIsRemovedEvenWhenMalformed() {
        const QString token = makeTokens(1).first();
        QCOMPARE(redact(QStringLiteral("http://10.0.0.5:9000/#p=") + token), QStringLiteral("http://10.0.0.5:9000/#p=[redacted]"));
        QCOMPARE(redact(QStringLiteral("scan http://h/#p=%1 now").arg(token)), QStringLiteral("scan http://h/#p=[redacted] now"));
        QVERIFY(!redact(QStringLiteral("#p=abc!!def?x")).contains(QLatin1String("abc!!def")));
        QVERIFY(!redact(QStringLiteral("#p=short")).contains(QLatin1String("short")));
        QVERIFY(!redact(QStringLiteral("\"url\":\"http://h/#p=zz9\"}")).contains(QLatin1String("zz9")));
        QCOMPARE(redact(QStringLiteral("#p=")), QStringLiteral("#p=[redacted]"));
    }

    void pinDigitsInContextAreRemoved() {
        const QStringList secrets = {QStringLiteral("1234"), QStringLiteral("0007"), QStringLiteral("98765"), QStringLiteral("12345678")};
        const QStringList templates = {
            QStringLiteral("pin=%1"),
            QStringLiteral("PIN=%1 attempts=1"),
            QStringLiteral("pin: %1"),
            QStringLiteral("pin %1"),
            QStringLiteral("PIN code %1"),
            QStringLiteral("pinCode=%1"),
            QStringLiteral("newPin=%1 currentPin=%1"),
            QStringLiteral("\"pin\":\"%1\""),
            QStringLiteral("\"pin\": %1"),
            QStringLiteral("{'pin': '%1'}"),
            QStringLiteral("event=pin.verify pin=\"%1\" result=fail"),
            QStringLiteral("passcode=%1"),
            QStringLiteral("password: %1"),
        };
        for (const QString& s : secrets) {
            for (const QString& tpl : templates) {
                const QString in = tpl.arg(s);
                const QString out = redact(in);
                QVERIFY2(!out.contains(s), qPrintable(QStringLiteral("PIN leaked: in=[%1] out=[%2]").arg(in, out)));
            }
        }
    }

    void pinDigitsInArabicIndicAndPersianDigitsAreRemoved() {
        const QStringList digits = {QStringLiteral("١٢٣٤"), QStringLiteral("٠٠٠٧٧"), QStringLiteral("۱۲۳۴۵۶")};
        for (const QString& d : digits) {
            for (const QString& tpl : {QStringLiteral("pin=%1"), QStringLiteral("رمز %1"), QStringLiteral("الرمز: %1"),
                                       QStringLiteral("الرمز السري: %1"), QStringLiteral("الرقم السري %1"),
                                       QStringLiteral("رقم سري: %1")}) {
                const QString in = tpl.arg(d);
                const QString out = redact(in);
                QVERIFY2(!out.contains(d), qPrintable(QStringLiteral("Arabic-digit PIN leaked: in=[%1] out=[%2]").arg(in, out)));
            }
        }
    }

    void pairingCodesAreRemoved() {
        const QStringList codes = {QStringLiteral("482913"), QStringLiteral("000042"), QStringLiteral("999999")};
        for (const QString& c : codes) {
            for (const QString& tpl : {QStringLiteral("pairCode=%1"), QStringLiteral("pair_code: %1"), QStringLiteral("pairingCode=%1"),
                                       QStringLiteral("pair code %1"), QStringLiteral("pairing code: %1"),
                                       QStringLiteral("\"pairCode\":\"%1\""),
                                       QStringLiteral("auth.pair method=code code=%1 attempts_left=4"), QStringLiteral("code %1")}) {
                const QString in = tpl.arg(c);
                const QString out = redact(in);
                QVERIFY2(!out.contains(c), qPrintable(QStringLiteral("pair code leaked: in=[%1] out=[%2]").arg(in, out)));
            }
        }
    }

    void theCodeFieldOfAnAuthPairFrameIsRemovedCompactAndIndented() {
        // remote/protocol/examples/valid/c-auth-pair-name-digit.json: the field is called "code" and holds the 6-digit pairing code.
        const QString compact = QStringLiteral("{\"v\":1,\"type\":\"auth.pair\",\"id\":\"c\",\"payload\":{\"method\":\"code\",\"code\":\"482913\",\"deviceName\":\"x\"}}");
        const QString indented = QStringLiteral("{\n  \"v\": 1,\n  \"payload\": {\n    \"method\": \"code\",\n    \"code\": \"482913\",\n    \"deviceName\": \"x\"\n  }\n}\n");
        const QString wide = QStringLiteral("{ \"payload\" :   {\"code\"  :   \"482913\"} }");
        const QString number = QStringLiteral("{\"code\": 482913}");
        for (const QString& in : {compact, indented, wide, number}) {
            const QString out = redact(in);
            QVERIFY2(!out.contains(QLatin1String("482913")), qPrintable(QStringLiteral("pair code leaked: in=[%1] out=[%2]").arg(in, out)));
        }
        QVERIFY(redact(compact).contains(QLatin1String("\"method\":\"code\"")));   // the rest of the frame is still readable
        QVERIFY(redact(indented).contains(QLatin1String("\"deviceName\": \"x\"")));
        // a "code" that is not digits is an error code and stays: the server's rejection frame and a log key
        const QString rejection = QStringLiteral("{\n  \"payload\": {\n    \"code\": \"pair_code_locked\"\n  }\n}");
        QCOMPARE(redact(rejection), rejection);
        QCOMPARE(redact(QStringLiteral("result=fail code=storage.io")), QStringLiteral("result=fail code=storage.io"));
        QCOMPARE(redact(QStringLiteral("{\"code\": \"401\"}")), QStringLiteral("{\"code\": \"401\"}"));  // 3 digits: an HTTP status
    }

    void bearerAndAuthorizationValuesAreRemoved() {
        QVERIFY(!redact(QStringLiteral("Authorization: Bearer abc.def-ghi_jkl123")).contains(QLatin1String("abc.def")));
        QVERIFY(!redact(QStringLiteral("header bearer short1 end")).contains(QLatin1String("short1")));
        QVERIFY(!redact(QStringLiteral("authorization=opaquevalue9")).contains(QLatin1String("opaquevalue9")));
    }

    void ordinaryLogTextIsKeptByteForByte() {
        const QStringList keep = {
            QStringLiteral("event=config.write result=ok bytes=1234"),
            QStringLiteral("port=8080 host=192.168.1.20"),
            QStringLiteral("year=2026 month=12 day=12"),
            QStringLiteral("2026-12-12T10:11:12.345Z INFO  mithnah.config started"),
            QStringLiteral("iterations=120000 elapsed_ms=1234567"),
            QStringLiteral("result=fail code=storage.io path=C:\\Users\\Hall\\AppData\\Roaming\\Mithnah\\config.json"),
            QStringLiteral("pinned=true mapping=5678 spinner=9999 shipping=12345"),
            QStringLiteral("lat=33.3152 lng=44.3661 zone=Asia/Baghdad"),
            QStringLiteral("width=1920 height=1080 dpi=96"),
            QStringLiteral("prayer=fajr time=04:55 next=sunrise"),
            QStringLiteral("count=12345678 total=1048576"),
            QStringLiteral("deck=morning-adhkar page=3 of 12"),
            QStringLiteral("a perfectly ordinary English sentence, with commas; and 12 numbers 345."),
            QStringLiteral("hex12=0123456789ab sha_short=9f86d081884c"),
            QStringLiteral("version=1.2.3 build=48868597018 rev=0123456789ab"),
            QString(),
        };
        for (const QString& k : keep) QCOMPARE(redact(k), k);
    }

    void redactionIsIdempotent() {
        const QStringList tokens = makeTokens(50);
        QStringList samples = {
            QStringLiteral("pin=1234 pairCode=482913 #p=abc Authorization: Bearer xyz.123"),
            QStringLiteral("{\"pin\":\"1234\",\"token\":\"%1\"}").arg(tokens[0]),
            QStringLiteral("رمز ١٢٣٤ and PIN: 4321"),
            hex64(7), QStringLiteral("secret='x y'"), QStringLiteral("token=[redacted]"), QStringLiteral("\"pin\":\"[redacted]\""),
        };
        for (const QString& t : tokens) samples << (QStringLiteral("t=") + t) << (QStringLiteral("http://h/#p=") + t);
        for (const QString& s : samples) {
            const QString once = redact(s);
            QCOMPARE(redact(once), once);
        }
    }

    // Review A: the same three values outside a plain key=value: after a bare word (qDebug() << "salt" << x), after an arrow, inside an
    // array or a QByteArray(...), or alone.
    void base64SecretsWithoutAKeyNeverSurvive() {
        std::mt19937 gen(4242);
        auto b64 = [&](int n, bool url) {
            QByteArray raw(n, 0);
            for (char& c : raw) c = static_cast<char>(gen() & 0xff);
            return QString::fromLatin1(raw.toBase64(url ? QByteArray::Base64UrlEncoding : QByteArray::Base64Encoding));
        };
        const QStringList templates = {
            QStringLiteral("salt \"%1\""), QStringLiteral("hash \"%1\""), QStringLiteral("token hash %1"), QStringLiteral("hash -> %1"),
            QStringLiteral("\"salt\":[\"%1\"]"), QStringLiteral("\\\"salt\\\": [\\\"%1\\\"]"), QStringLiteral("hash=QByteArray(\"%1\")"),
            QStringLiteral("salt: (\"%1\")"), QStringLiteral("pbkdf2 salt QByteArray(\"%1\") done"), QStringLiteral("tokenSha256 '%1'"),
            QStringLiteral("args=[\"hash=%1\"]"), QStringLiteral("data=QByteArray(\"%1\")"), QStringLiteral("SALT = [%1]"),
            QStringLiteral("stored %1 read"), QStringLiteral("%1")};
        for (int round = 0; round < 200; ++round) {
            for (const QString& secret : {b64(16, false), b64(32, false), b64(16, true), b64(32, true)}) {
                for (const QString& t : templates) {
                    // Url-safe base64 without any word next to it keeps its older rule (40+ characters, digits and both cases).
                    const bool bare = !t.contains(QLatin1String("salt"), Qt::CaseInsensitive) && !t.contains(QLatin1String("hash")) && !t.contains(QLatin1String("Sha"));
                    if (bare && (secret.contains(QLatin1Char('-')) || secret.contains(QLatin1Char('_')))) continue;
                    const QString out = redact(t.arg(secret));
                    for (int i = 0; i + 12 <= secret.size(); ++i)
                        QVERIFY2(!out.contains(secret.mid(i, 12)), qPrintable(t + QStringLiteral(" | ") + secret + QStringLiteral(" | ") + out));
                    QCOMPARE(redact(out), out);
                }
            }
        }
    }

    void ordinaryTextNextToThoseWordsStays() {
        for (const char* text : {"hash mismatch_in_some_file", "salt length=16", "token expired_by_the_wall_clock", "hash of /opt/mithnah/app/content.pack",
                                 "event=update.verify sha256 ok", "secret question", "token bucket refilled=20", "digest algorithm pbkdf2-hmac-sha256",
                                 "args=[\"--kiosk\"] n=3", "files=[\"a.json\",\"b.json\"]", "size=QSize(1920, 1080)", "name=QString(\"x\")",
                                 "hash algorithm: HmacSha", "path=C:/Users/Mosque/AppData/Roaming/Mithnah/config.json"}) {
            QCOMPARE(redact(QString::fromLatin1(text)), QString::fromLatin1(text));
        }
    }

    // Ruling 8: the exact shape of secrets.json (standard base64 salt / hash / tokenSha256, '+' '/' '=' included) never survives,
    // compact or indented, and redaction stays idempotent. Values of hash-named keys that are not base64 are kept.
    void secretsJsonBase64ValuesNeverSurvive() {
        std::mt19937 gen(777);
        auto b64 = [&](int n) {
            QByteArray raw(n, 0);
            for (char& c : raw) c = static_cast<char>(gen() & 0xff);
            return QString::fromLatin1(raw.toBase64());
        };
        int withPlusOrSlash = 0;
        for (int round = 0; round < 200; ++round) {
            const QString salt = b64(16), hash = b64(32), tok = b64(32);
            if (hash.contains(QLatin1Char('+')) || hash.contains(QLatin1Char('/'))) ++withPlusOrSlash;
            const QString compact = QStringLiteral(
                "{\"schema\":1,\"seq\":7,\"pin\":{\"kdf\":\"pbkdf2-hmac-sha256\",\"iterations\":120000,\"salt\":\"%1\",\"hash\":\"%2\"},"
                "\"pinFailuresUtcMs\":[],\"devices\":[{\"id\":\"d_0123456789abcdef\",\"name\":\"phone\",\"tokenSha256\":\"%3\","
                "\"createdAtUtcMs\":1,\"lastSeenUtcMs\":2}]}").arg(salt, hash, tok);
            const QString indented = QString(compact).replace(QLatin1String(","), QLatin1String(",\n    "))
                                         .replace(QLatin1String("\":"), QLatin1String("\": "));
            const QString logLine = QStringLiteral("event=x hash=%1 tokenSha256=%2 salt=%3").arg(hash, tok, salt);
            // QDebug without noquote() escapes the quotes: {\"salt\":\"...\"}
            const QString escaped = QString(compact).replace(QLatin1String("\""), QLatin1String("\\\""));
            for (const QString& text : {compact, indented, logLine, escaped}) {
                const QString out = redact(text);
                for (const QString& secret : {salt, hash, tok}) {
                    QVERIFY2(!out.contains(secret), qPrintable(out));
                    // no fragment of 12+ characters of the secret either
                    for (int i = 0; i + 12 <= secret.size(); ++i) QVERIFY2(!out.contains(secret.mid(i, 12)), qPrintable(out));
                }
                QCOMPARE(redact(out), out);
            }
            QCOMPARE(QString::fromUtf8(mithnah::log::redactUtf8(compact.toUtf8())), redact(compact));
        }
        QVERIFY(withPlusOrSlash > 100);  // the values really exercised '+' and '/' (about 3 in 4 hashes contain one)
        QCOMPARE(redact(QStringLiteral("\"hash\":\"none\" contentHash=on")), QStringLiteral("\"hash\":\"none\" contentHash=on"));
    }

    void sensitiveKeyNames() {
        for (const char* k : {"pin", "PIN", "newPin", "current_pin", "pinCode", "settingsPinHash", "pin_hash", "token", "deviceToken", "pair-token",
                              "pairCode", "pairing_code", "secret", "clientSecret", "salt", "password", "passcode", "apiKey", "authorization",
                              "tokenHash", "Bearer"})
            QVERIFY2(isSensitiveKey(QString::fromLatin1(k)), k);
        for (const char* k : {"bytes", "port", "year", "mapping", "pinned", "code", "event", "result", "hash", "path", "tokens_count", ""})
            QVERIFY2(!isSensitiveKey(QString::fromLatin1(k)), k);
    }

    void invalidUtf8AndHugeInputDoNotBreak() {
        QByteArray bad("pin=1234 \xff\xfe\xc3 token=abc");
        const QByteArray out = mithnah::log::redactUtf8(bad);
        QVERIFY(!out.contains("1234"));
        QVERIFY(QString::fromUtf8(out).size() > 0);
        QString big;
        for (int i = 0; i < 20000; ++i) big += QStringLiteral("word%1 pin=%2 ").arg(i).arg(1000 + i % 9000);
        const QString out2 = redact(big);
        QVERIFY(!out2.contains(QLatin1String("pin=1000")));
    }
};

QTEST_APPLESS_MAIN(TestLogRedact)
#include "test_log_redact.moc"
