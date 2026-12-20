// UX-D9 part one (rulings 645 and 662), T1: what the text dialog decides from the text alone. Nothing here needs a window.
#include <QTest>

#include "settings/typing_hint.h"

using namespace mithnah::settings::typing;

class TestTypingHint : public QObject {
    Q_OBJECT
private slots:
    // ---- the Latin-letters line: a Latin letter and no Arabic letter -------------------------------------------------------------------
    void latinLettersWithNoArabicLetterChooseTheLatinLine_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("latin");
        QTest::newRow("english word") << QStringLiteral("masjid") << true;
        QTest::newRow("english with digits") << QStringLiteral("Masjid 12") << true;
        QTest::newRow("a letter with an accent is Latin") << QStringLiteral("caf\u00e9") << true;
        QTest::newRow("arabic") << QStringLiteral("مسجد الهدى") << false;
        QTest::newRow("one arabic letter among Latin ones: the layout works") << QStringLiteral("Mithnah \u0645") << false;
        QTest::newRow("arabic then latin") << QStringLiteral("مسجد Mithnah") << false;
        QTest::newRow("digits only") << QStringLiteral("0501234567") << false;
        QTest::newRow("arabic-indic digits only") << QStringLiteral("\u0660\u0661\u0662") << false;
        QTest::newRow("punctuation and spaces") << QStringLiteral(" - ( ) ") << false;
        QTest::newRow("empty") << QString() << false;
        QTest::newRow("persian letters are Arabic script") << QStringLiteral("\u06af\u0686") << false;
        QTest::newRow("a lone surrogate is not a letter") << QString(QChar(0xD800)) << false;
    }
    void latinLettersWithNoArabicLetterChooseTheLatinLine() {
        QFETCH(QString, text);
        QFETCH(bool, latin);
        QCOMPARE(latinWithoutArabic(text), latin);
    }

    // ---- what a text is refused for ----------------------------------------------------------------------------------------------------
    void aTextIsRefusedForItsOwnReason_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("problem");
        const auto P = [](Problem p) { return static_cast<int>(p); };
        QTest::newRow("empty") << QString() << P(Problem::Empty);
        QTest::newRow("arabic name") << QStringLiteral("مسجد الهدى") << P(Problem::None);
        QTest::newRow("english name") << QStringLiteral("Masjid") << P(Problem::None);
        QTest::newRow("a phone number") << QStringLiteral("0501234567") << P(Problem::None);
        QTest::newRow("an emoji and a word") << QStringLiteral("\U0001F600 مسجد") << P(Problem::None);
        QTest::newRow("spaces only") << QStringLiteral("   ") << P(Problem::NoLetter);
        QTest::newRow("symbols only") << QStringLiteral("---") << P(Problem::NoLetter);
        QTest::newRow("an emoji only") << QStringLiteral("\U0001F600") << P(Problem::NoLetter);
        QTest::newRow("a zero-width space inside") << QStringLiteral("مس\u200bجد") << P(Problem::BadChars);
        QTest::newRow("a right-to-left override") << QStringLiteral("مس\u202ejد") << P(Problem::BadChars);
        QTest::newRow("a left-to-right mark") << QStringLiteral("مسجد\u200e") << P(Problem::BadChars);
        QTest::newRow("a control character") << (QStringLiteral("مس") + QString(QChar(1)) + QStringLiteral("جد")) << P(Problem::BadChars);
        QTest::newRow("a line break") << QStringLiteral("مسجد\nالهدى") << P(Problem::BadChars);
        QTest::newRow("a lone high surrogate") << (QString(QChar(0xD800)) + QStringLiteral("a")) << P(Problem::BadChars);
        QTest::newRow("a lone low surrogate at the end") << (QStringLiteral("a") + QString(QChar(0xDC00))) << P(Problem::BadChars);
        QTest::newRow("bad characters win over a missing letter") << QStringLiteral("\u200b ") << P(Problem::BadChars);
    }
    void aTextIsRefusedForItsOwnReason() {
        QFETCH(QString, text);
        QFETCH(int, problem);
        QCOMPARE(static_cast<int>(check(text)), problem);
    }

    // ---- the limit is said at the limit (UTF-16 units, as the line edit and the config count) -----------------------------------------
    void theLimitIsReachedAtTheLimitAndNotBefore() {
        QVERIFY(!atLimit(QString(), 120));
        QVERIFY(!atLimit(QString(119, QLatin1Char('a')), 120));
        QVERIFY(atLimit(QString(120, QLatin1Char('a')), 120));
        QVERIFY(atLimit(QString(121, QLatin1Char('a')), 120));
        QVERIFY(!atLimit(QString(10, QLatin1Char('a')), 0));
        // an emoji is two units
        QVERIFY(atLimit(QString(59, QLatin1Char('a')) + QStringLiteral("\U0001F600"), 61));
        QVERIFY(!atLimit(QString(59, QLatin1Char('a')) + QStringLiteral("\U0001F600"), 62));
    }
};

QTEST_APPLESS_MAIN(TestTypingHint)
#include "test_typing_hint.moc"
