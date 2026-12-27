// Every string the wall can show (wall_strings all(), with sample numbers) renders from the bundled UI font alone: no missing glyph, no
// fallback family. The old app's emoji pin is not among them (the pin is drawn).
#include <QtTest>

#include <QGuiApplication>

#include "fonts/font_set.h"
#include "shell/strings_ar.h"
#include "text/text_layout.h"
#include "text/text_style.h"
#include "theme/tokens.h"
#include "wall/wall_strings.h"
#include "wall/wall_format.h"

using namespace mithnah;

class TestWallStrings : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QVERIFY(fonts::loadUiFont().ok()); }

    void everyStringHasItsGlyphsInTheBundledUiFont() {
        const QStringList all = wall::strings::all();
        QVERIFY(all.size() > 40);
        int glyphs = 0;
        for (const QString& s : all) {
            const text::LaidText t = text::layoutText(s, text::uiStyle(40), 100000.0, 1);
            const text::GlyphStats st = t.stats();
            glyphs += st.glyphs;
            QVERIFY2(st.glyphs > 0, qPrintable(s));
            QVERIFY2(st.missing == 0, qPrintable(QStringLiteral("missing glyph in: ") + s));
            for (const QString& fam : st.families)
                QVERIFY2(fam == QLatin1String(theme::kUiFamily), qPrintable(QStringLiteral("%1 uses %2").arg(s, fam)));
        }
        QVERIFY(glyphs > 500);
    }

    /// Row 74: the seven cells' names as the wall has always shown them, written out here (never read from the shared table). The night is the short «الليل»;
    /// a name the board has no cell for is empty, and the list of all strings starts with these seven in the board's order.
    void thePrayerNamesAreTheseWords() {
        const QStringList keys = {"fajr", "sunrise", "dhuhr", "asr", "maghrib", "isha", "midnight"};
        const QStringList words = {QStringLiteral("الفجر"), QStringLiteral("الشروق"), QStringLiteral("الظهر"), QStringLiteral("العصر"),
                                   QStringLiteral("المغرب"), QStringLiteral("العشاء"), QStringLiteral("الليل")};
        for (int i = 0; i < keys.size(); ++i) QCOMPARE(wall::strings::prayerName(keys[i]), words[i]);
        QCOMPARE(QStringList(wall::strings::all().mid(0, 7)), words);
        for (const char* other : {"jumuah", "Fajr", "x", ""}) QVERIFY2(wall::strings::prayerName(QLatin1String(other)).isEmpty(), other);
        QCOMPARE(wall::strings::weekdayName(5), QStringLiteral("الجمعة"));   // the weekday is the wall's own list, not a prayer's name
    }

    /// The bold file has no Latin letter, dash or bracket: text::layoutText takes those from the regular file, and what is left is the bundled family alone.
    void everyStringHasItsGlyphsInBoldToo() {
        text::TextStyle bold = text::uiStyle(40);
        bold.weight = QFont::Bold;
        QStringList samples = wall::strings::all();
        samples << QStringLiteral("مسجد الإمام علي (ع) — Al-Ahsa 2026!") << QStringLiteral("٣٣:٣٣");
        const QSet<QString> family = text::layoutText(QStringLiteral("الظهر"), bold, 100000.0, 1).stats().families;
        for (const QString& s : samples) {
            const text::GlyphStats st = text::layoutText(s, bold, 100000.0, 1).stats();
            QVERIFY2(st.missing == 0, qPrintable(s));
            QVERIFY2(st.families == family, qPrintable(s));
        }
    }

    void formattedValuesHaveTheirGlyphsToo() {
        QStringList samples;
        for (int h = 0; h < 24; ++h)
            for (int m : {0, 5, 30, 59}) {
                samples << wall::timeOfDayText(h, m, true) << wall::timeOfDayText(h, m, false);
                samples << wall::remainingText(common::UtcMs{0}, common::UtcMs{(h * 60 + m) * 60000LL + 7000});
            }
        samples << wall::gregorianText(common::CivilDate{2027, 12, 31}) << wall::hijriText(hijri::HijriDate{1448, 12, 30}) << wall::hijriText(hijri::HijriDate{1448, 12, 30}, true) << wall::daysLabel(364);
        for (const QString& s : samples) {
            const text::GlyphStats st = text::layoutText(s, text::uiStyle(40), 100000.0, 1).stats();
            QVERIFY2(st.missing == 0, qPrintable(s));
        }
    }

    /// Ruling 896: the one row says first what a worshipper needs, the same words in every state, then one thing for the operator to do, by the menu's own label and
    /// never by a key.
    void theWarningsSayWhereToGo() {
        const QString doubt = QStringLiteral("قد تكون أوقات الصلاة خاطئة. "), menu = QStringLiteral("من «") + shell::strings::menuTrigger() + QStringLiteral("»");
        QCOMPARE(wall::strings::timeInDoubt(), doubt + QStringLiteral("راجع وقت الجهاز ") + menu);
        QCOMPARE(wall::strings::placeInDoubt(), doubt + QStringLiteral("راجع الموقع ") + menu);
        QCOMPARE(wall::strings::restoreIncomplete(), doubt + QStringLiteral("أعد الاستعادة ") + menu);
        QCOMPARE(wall::strings::noTimeData(), doubt + QStringLiteral("اتصل بالدعم"));   // nothing in the settings can fix it
        // in the prayers' place there are no times to doubt: what to do, and that they come back
        QCOMPARE(wall::strings::clockUnsetSentence(), QStringLiteral("وقت الجهاز غير مضبوط. اضبطه ") + menu + QStringLiteral(" لتظهر أوقات الصلاة"));
        QCOMPARE(wall::strings::prayersUnavailable(), QStringLiteral("أوقات الصلاة غير متاحة في هذا الموقع. غيّر الموقع ") + menu);
        QVERIFY(wall::strings::prayersNoData().contains(QStringLiteral("الدعم")));
        const QStringList all = wall::strings::all();
        for (const QString& s : {wall::strings::timeInDoubt(), wall::strings::placeInDoubt(), wall::strings::restoreIncomplete(), wall::strings::noTimeData(),
                                 wall::strings::clockUnsetSentence(), wall::strings::prayersUnavailable(), wall::strings::prayersNoData(), wall::strings::timeUnconfirmed()})
            QVERIFY2(all.contains(s), qPrintable(s));
        for (const QString& s : all) QVERIFY2(!s.contains(QLatin1String("F3")), qPrintable(s));
    }

    void noStringCarriesAnEmojiOrALatinDigit() {
        for (const QString& s : wall::strings::all())
            for (const QChar c : s) {
                QVERIFY2(c.unicode() < 0xD800 || c.unicode() > 0xDFFF, qPrintable(QStringLiteral("surrogate (emoji?) in: ") + s));
                QVERIFY2(!(c.unicode() >= '0' && c.unicode() <= '9'), qPrintable(QStringLiteral("latin digit in: ") + s));
            }
    }
};

QTEST_MAIN(TestWallStrings)
#include "test_wall_strings.moc"
