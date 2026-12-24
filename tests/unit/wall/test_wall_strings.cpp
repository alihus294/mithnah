// Every string the wall can show (wall_strings all(), with sample numbers) renders from the bundled UI font alone: no missing glyph, no
// fallback family. The old app's emoji pin is not among them (the pin is drawn).
#include <QtTest>

#include <QGuiApplication>

#include "fonts/font_set.h"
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

    /// UX-B6 (ruling 817): the words of the row, exactly, from the glossary's name for the file, the key, the button by its label (ruling 738) and the support.
    /// The row is only ever shown while the store cannot be read, and then F3 opens the PIN prompt with that button (test_int_usb, aSecurityFileThatCannotBeRead...).
    void theSecurityFileRowSaysWhatToDo() {
        const QString s = wall::strings::securityFile();
        QCOMPARE(s, QStringLiteral("تعذّرت قراءة ملف الأمان. اضغط F3 ثم «نسيت الرقم السري؟»، أو اتصل بالدعم."));
        QVERIFY(wall::strings::all().contains(s));
        QVERIFY(s.contains(QStringLiteral("ملف الأمان")));   // ruling 635f: the glossary's name
        QVERIFY(s.contains(QStringLiteral("F3")));
        QVERIFY(!s.contains(QStringLiteral("حاسوب")) && !s.contains(QStringLiteral("خزنة")) && !s.contains(QStringLiteral("سري.json")));
        QVERIFY2(s.size() <= 82, qPrintable(s));   // the longest sentence this row has had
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

    /// Ruling 85: the clock warning says where to go (F3, then the time tab by its name); the restore warning says F3 too.
    void theWarningsSayWhereToGo() {
        for (const QString& clock : {wall::strings::timeZoneWarning(), wall::strings::clockDoubtWarning(), wall::strings::clockUnsetWarning()}) {
            QVERIFY2(clock.endsWith(QStringLiteral("من F3 ثم «") + wall::strings::timeTabName() + QStringLiteral("»")), qPrintable(clock));
            QVERIFY2(clock.size() <= 82, qPrintable(clock));   // the longest sentence this row has had
            QVERIFY(wall::strings::all().contains(clock));
        }
        QVERIFY(wall::strings::all().contains(wall::strings::clockUnsetSentence()));
        // ruling 684: one word for one thing, «وقت الجهاز»; «ساعة» is only the clock itself (its battery)
        for (const QString& s : {wall::strings::clockDoubtWarning(), wall::strings::clockUnsetWarning(), wall::strings::clockUnsetSentence()}) {
            QVERIFY2(s.contains(QStringLiteral("وقت الجهاز")), qPrintable(s));
            QVERIFY2(!s.contains(QStringLiteral("ساعة")), qPrintable(s));
        }
        QVERIFY(wall::strings::all().contains(wall::strings::timeUnconfirmed()));
        // UX-D26: a time nobody confirmed (a lost or damaged time file) is never called an old date: the date may be right
        QVERIFY(!wall::strings::clockDoubtWarning().contains(QStringLiteral("تاريخ")));
        QVERIFY(!wall::strings::timeZoneWarning().contains(QStringLiteral("خاطئ")));   // ruling 625
        QVERIFY(wall::strings::restoreWarning().contains(QLatin1String("F3")));
        // UX-A13, ruling 858 point 1: the one line every new wall shows names the route of a mouse («القائمة» then «الإعدادات») and the key of a keyboard (F3)
        const QString d = wall::strings::defaultLocationWarning();
        QVERIFY2(d.contains(QStringLiteral("«القائمة» ثم «الإعدادات»")) && d.endsWith(QStringLiteral("أو اضغط F3")), qPrintable(d));
        QVERIFY(wall::strings::all().contains(d));
        QVERIFY(wall::strings::all().contains(wall::strings::noTimeSourceWarning()));   // reinstall or call support: no F3, the settings cannot fix it
        QVERIFY(!wall::strings::noTimeSourceWarning().contains(QLatin1String("F3")));
        QVERIFY(wall::strings::all().contains(wall::strings::restoreWarning()));
        // ruling 155: the "unavailable" screen says what to do next
        QVERIFY(wall::strings::prayersUnavailable().contains(QLatin1String("F3")));
        // ruling 155: the incomplete-restore warning names the key and says when it goes away (the same words as the settings notice)
        QVERIFY(wall::strings::restoreIncomplete().contains(QLatin1String("(F3)")));
        QVERIFY(wall::strings::restoreIncomplete().contains(QStringLiteral("سيزول")));
        QVERIFY(wall::strings::prayersNoData().contains(QStringLiteral("الدعم")));
        // ruling 110: "run it again" says where (the settings) and is not the older-backup text
        const QString incomplete = wall::strings::restoreIncomplete();
        QVERIFY(wall::strings::all().contains(incomplete));
        QVERIFY(incomplete != wall::strings::restoreWarning());
        QVERIFY(incomplete.contains(QStringLiteral("الإعدادات")) && incomplete.contains(QStringLiteral("استعادة")));
        QVERIFY2(incomplete.size() <= wall::strings::restoreWarning().size() + 10, "one row, as long as its neighbour at most");
    }

    /// D8 (ruling 569): the two lines of the last update. They say what happened and that nothing is to be done, carry no version number (settings say
    /// which), and fit the row the restore warning has (the longest line it has had is 82 characters).
    void theLastUpdateSaysWhatHappenedAndThatNothingIsToBeDone() {
        const QString done = wall::strings::updateDone(), back = wall::strings::updateRolledBack();
        QVERIFY(done != back);
        const QString nothing = QStringLiteral("لا تحتاج إلى فعل شيء");
        for (const QString& s : {done, back}) {
            QVERIFY2(wall::strings::all().contains(s), qPrintable(s));
            QVERIFY2(s.endsWith(nothing), qPrintable(s));
            QVERIFY2(s.size() <= 82, qPrintable(s));
            QVERIFY2(!s.contains(QLatin1String("F3")), "nothing is asked of the operator");
            for (const QChar c : s) QVERIFY2(!c.isDigit(), qPrintable(QStringLiteral("a number in: ") + s));   // no version, in any script
        }
        // no vowel marks: this row has no room for them (ruling 816)
        for (const QChar c : done + back) QVERIFY2(c.category() != QChar::Mark_NonSpacing, qPrintable(done + back));
        QVERIFY(done.startsWith(QStringLiteral("تم تحديث التطبيق")) && done.contains(QStringLiteral("بنجاح")));
        // a rollback says that the old version works, so that "failed" is not read as "broken"
        QVERIFY(back.contains(QStringLiteral("لم ينجح")) && back.contains(QStringLiteral("الإصدار السابق")) && back.contains(QStringLiteral("يعمل")));
        QVERIFY(!done.contains(QStringLiteral("لم ينجح")));
    }

    void noStringCarriesAnEmojiOrALatinDigit() {
        for (const QString& s : wall::strings::all())
            for (const QChar c : s) {
                QVERIFY2(c.unicode() < 0xD800 || c.unicode() > 0xDFFF, qPrintable(QStringLiteral("surrogate (emoji?) in: ") + s));
                if (s.contains(QLatin1String("F3"))) continue;   // the key's own name on the keyboard
                QVERIFY2(!(c.unicode() >= '0' && c.unicode() <= '9'), qPrintable(QStringLiteral("latin digit in: ") + s));
            }
    }
};

QTEST_MAIN(TestWallStrings)
#include "test_wall_strings.moc"
