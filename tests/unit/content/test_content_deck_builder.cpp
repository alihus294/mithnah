// Custom decks (limits of the old openCustom, the store's validators), the protocol id mapping, and the Tasbih al-Zahra deck from
// the real content/data/tasbih.json: title slide + ONE keep-together text slide "<Arabic-Indic count> × <phrase>".
#include <QtTest>

#include <QFile>
#include <QRegularExpression>

#include "content/deck_builder.h"

using namespace mithnah::content;

namespace {
QString code(const mithnah::common::Error& e) { return QString::fromStdString(e.code); }
QByteArray readFile(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
}  // namespace

class TestDeckBuilder : public QObject {
    Q_OBJECT
private slots:
    void customDeckLayout() {
        CustomItem item{QStringLiteral("custom:1733900000000"), QStringLiteral("  دعاء تجريبي  "), QString(),
                        QStringLiteral("\n  السطر الأول \r\n\n   \nالسطر الثاني\n")};
        auto r = buildCustomDeck(item);
        QVERIFY(r.ok());
        const Deck& d = r.value();
        QCOMPARE(d.kind, DeckKind::Custom);
        QCOMPARE(d.id, QStringLiteral("custom-1733900000000"));
        QCOMPARE(d.title, QStringLiteral("دعاء تجريبي"));
        QCOMPARE(d.source, defaultCustomSource());  // empty source -> the default text
        QCOMPARE(d.slides.size(), 3);
        QCOMPARE(d.slides.at(0).kind, QStringLiteral("title"));
        QCOMPARE(d.slides.at(0).ar, QStringLiteral("دعاء تجريبي"));
        QCOMPARE(d.slides.at(0).subtitle, QStringLiteral("دعاء مضاف من القائم"));
        QCOMPARE(d.slides.at(1).ar, QStringLiteral("السطر الأول"));
        QCOMPARE(d.slides.at(2).ar, QStringLiteral("السطر الثاني"));
        QVERIFY(!d.slides.at(1).keepTogether);
        QCOMPARE(d.slides.at(1).kind, QStringLiteral("text"));
    }

    void customLimits_data() {
        QTest::addColumn<QString>("id");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("source");
        QTest::addColumn<QString>("body");
        QTest::addColumn<QString>("code");
        const QString ok = QStringLiteral("custom:a");
        QTest::newRow("title 200 ok") << ok << QString(200, QChar(0x0628)) << QString() << QStringLiteral("x") << QString();
        QTest::newRow("title 201") << ok << QString(201, QChar(0x0628)) << QString() << QStringLiteral("x") << QString(kErrTitleTooLong);
        QTest::newRow("title empty") << ok << QStringLiteral("  ") << QString() << QStringLiteral("x") << QString(kErrTitleEmpty);
        QTest::newRow("body 20000 ok") << ok << QStringLiteral("t") << QString() << QString(20000, QChar(0x0628)) << QString();
        QTest::newRow("body 20001") << ok << QStringLiteral("t") << QString() << QString(20001, QChar(0x0628)) << QString(kErrBodyTooLong);
        QTest::newRow("body empty") << ok << QStringLiteral("t") << QString() << QString() << QString(kErrBodyEmpty);
        QTest::newRow("body only blank lines") << ok << QStringLiteral("t") << QString() << QStringLiteral(" \n\t\n  ") << QString(kErrBodyEmpty);
        QTest::newRow("source 120 ok") << ok << QStringLiteral("t") << QString(120, QChar('s')) << QStringLiteral("x") << QString();
        QTest::newRow("source 121") << ok << QStringLiteral("t") << QString(121, QChar('s')) << QStringLiteral("x") << QString(kErrSourceTooLong);
        QTest::newRow("id 80 ok") << (QStringLiteral("custom:") + QString(73, QChar('a'))) << QStringLiteral("t") << QString() << QStringLiteral("x") << QString();
        QTest::newRow("id 81") << (QStringLiteral("custom:") + QString(74, QChar('a'))) << QStringLiteral("t") << QString() << QStringLiteral("x") << QString(kErrIdInvalid);
        QTest::newRow("id no prefix") << QStringLiteral("abc") << QStringLiteral("t") << QString() << QStringLiteral("x") << QString(kErrIdInvalid);
        QTest::newRow("lone surrogate") << ok << (QStringLiteral("t") + QChar(0xD800)) << QString() << QStringLiteral("x") << QString(kErrItemInvalid);
    }
    void customLimits() {
        QFETCH(QString, id);
        QFETCH(QString, title);
        QFETCH(QString, source);
        QFETCH(QString, body);
        QFETCH(QString, code);
        auto r = buildCustomDeck(CustomItem{id, title, source, body});
        if (code.isEmpty()) {
            QVERIFY2(r.ok(), r.ok() ? "" : r.error().code.c_str());
        } else {
            QVERIFY(!r.ok());
            QCOMPARE(::code(r.error()), code);
        }
    }

    void customIdsMatchProtocol_data() {
        QTest::addColumn<QString>("storeId");
        QTest::addColumn<QString>("expected");  // empty: just check the shape
        QTest::newRow("legacy ms id") << QStringLiteral("custom:1733900000000") << QStringLiteral("custom-1733900000000");
        QTest::newRow("uuid") << QStringLiteral("custom:3F2504E0-4F89-11D3-9A0C-0305E82C3301")
                              << QStringLiteral("custom-3f2504e04f8911d39a0c0305e82c3301");
        QTest::newRow("braced uuid") << QStringLiteral("custom:{3f2504e0-4f89-11d3-9a0c-0305e82c3301}")
                                     << QStringLiteral("custom-3f2504e04f8911d39a0c0305e82c3301");
        QTest::newRow("only symbols") << QStringLiteral("custom:---") << QString();
        QTest::newRow("arabic") << QStringLiteral("custom:دعاء") << QString();
        QTest::newRow("too long") << (QStringLiteral("custom:") + QString(80, QChar('a'))) << QString();
    }
    void customIdsMatchProtocol() {
        QFETCH(QString, storeId);
        QFETCH(QString, expected);
        const QString id = customDeckIdFor(storeId);
        static const QRegularExpression re(QStringLiteral("^custom-[a-z0-9]{1,73}$"));
        QVERIFY2(re.match(id).hasMatch(), qPrintable(id));
        if (!expected.isEmpty()) QCOMPARE(id, expected);
        QCOMPARE(customDeckIdFor(storeId), id);  // deterministic
        const QString fresh = customDeckIdFor(newCustomId());
        QVERIFY2(re.match(fresh).hasMatch(), qPrintable(fresh));
    }

    void arabicIndicDigitsFormatter() {
        QCOMPARE(arabicIndicDigits(34), QStringLiteral("٣٤"));
        QCOMPARE(arabicIndicDigits(0), QStringLiteral("٠"));
        QCOMPARE(arabicIndicDigits(1234567890), QStringLiteral("١٢٣٤٥٦٧٨٩٠"));
        QCOMPARE(arabicIndicDigits(-5), QStringLiteral("-٥"));
    }

    void tasbihDeckFromRealData() {
        auto parsed = parseTasbihJson(readFile(QStringLiteral(MITHNAH_CONTENT_DIR "/data/tasbih.json")));
        QVERIFY(parsed.ok());
        const TasbihData& t = parsed.value();
        QCOMPARE(t.id, QStringLiteral("tasbih-zahra"));
        QCOMPARE(t.phrases.size(), 3);
        QCOMPARE(t.phrases.at(0).count, 34);
        QCOMPARE(t.phrases.at(1).count, 33);
        QCOMPARE(t.phrases.at(2).count, 33);
        QCOMPARE(t.totalCount, 100);
        QCOMPARE(t.virtueAttribution, QStringLiteral("الإمام جعفر الصادق عليه السلام"));
        QCOMPARE(t.virtueSource, QStringLiteral("الكافي، الكليني، ج٣ ص٣٤٣"));

        const Deck d = buildTasbihDeck(t);
        QCOMPARE(d.kind, DeckKind::Tasbih);
        QCOMPARE(d.id, QStringLiteral("tasbih-zahra"));
        QCOMPARE(d.slides.size(), 2);  // title + ONE text slide
        QCOMPARE(d.slides.at(0).kind, QStringLiteral("title"));
        QCOMPARE(d.slides.at(0).subtitle, t.subtitle);
        const Slide& text = d.slides.at(1);
        QCOMPARE(text.kind, QStringLiteral("text"));
        QVERIFY(text.keepTogether);  // one page whatever the page size
        QCOMPARE(text.ar, QStringLiteral("٣٤ × اللهُ أَكْبَرُ\n٣٣ × الْحَمْدُ لِلّٰهِ\n٣٣ × سُبْحانَ اللهِ"));
        QCOMPARE(text.ar.count(QLatin1Char('\n')), 2);
    }

    void tasbihParseErrors() {
        QVERIFY(!parseTasbihJson(QByteArray("nope")).ok());
        QVERIFY(!parseTasbihJson(QByteArray("{}")).ok());
        QVERIFY(!parseTasbihJson(QByteArray("{\"tasbih\":{\"id\":\"t\",\"title\":\"x\",\"phrases\":[]}}")).ok());
        QVERIFY(!parseTasbihJson(QByteArray("{\"tasbih\":{\"id\":\"t\",\"title\":\"x\",\"phrases\":[{\"count\":0,\"phrase\":\"p\"}]}}")).ok());
        QVERIFY(!parseTasbihJson(QByteArray("{\"tasbih\":{\"id\":\"t\",\"title\":\"x\",\"phrases\":[5]}}")).ok());
        auto ok = parseTasbihJson(QByteArray("{\"tasbih\":{\"id\":\"t\",\"title\":\"x\",\"phrases\":[{\"count\":3,\"phrase\":\"p\"}]}}"));
        QVERIFY(ok.ok());
    }

    void deckKindNames() {
        for (DeckKind k : {DeckKind::Dua, DeckKind::Ziyarah, DeckKind::Taqib, DeckKind::Tasbih, DeckKind::Custom}) {
            QCOMPARE(parseDeckKind(QString::fromLatin1(deckKindName(k))), std::optional<DeckKind>(k));
        }
        QVERIFY(!parseDeckKind(QStringLiteral("taqibat")));
        QVERIFY(!parseDeckKind(QString()));
    }
};

QTEST_APPLESS_MAIN(TestDeckBuilder)
#include "test_content_deck_builder.moc"
