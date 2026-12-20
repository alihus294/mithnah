// Work order 4-4, help: every row is generated from the same key tables the handlers use (no hand-written key row), bound keys appear and
// vanish with the code, and the glyphs of every row exist in the bundled font.
#include <QRegularExpression>
#include <QTest>

#include "fonts/font_set.h"
#include "help/feature.h"
#include "help/help_content.h"
#include "help/help_overlay.h"
#include "help/strings_ar.h"
#include "onboarding/feature.h"
#include "onboarding/strings_ar.h"
#include "pairing/feature.h"
#include "pairing/pairing_overlay.h"
#include "library/strings_ar.h"
#include "pairing/strings_ar.h"
#include "real_features.h"
#include "settings_fixture.h"
#include "text/arabic_digits.h"
#include "text/text_layout.h"
#include "shell/strings_ar.h"
#include "visual_order.h"

using namespace mithnah;
using namespace mithnah::help;
using testutil::SettingsFixture;

namespace {

struct HelpFixture : SettingsFixture {
    void startHelp() {
        start({{"help", &mithnah::app::registerFeature_help}, {"settings", &mithnah::app::registerFeature_settings}});
        hub = win().findChild<settings::SettingsHub*>();
        hh = win().findChild<HelpHub*>();
    }
    HelpOverlay* openHelp() { return qobject_cast<HelpOverlay*>(ov().open(QString::fromLatin1(shell::ids::kHelp))); }
    HelpHub* hh = nullptr;
};

const Section* sectionFor(const HelpContent& c, const QString& overlayId) {
    for (const Section& s : c.sections)
        if (s.overlayId == overlayId) return &s;
    return nullptr;
}

bool hasRow(const Section& s, const QString& description) {
    for (const KeyRow& r : s.rows)
        if (r.description == description) return true;
    return false;
}

}  // namespace

class TestHelpUi : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
    }

    void stringTableIsInOrderWithGlyphs() {
        QCOMPARE(stringCount(), static_cast<int>(Str::kCount));
        for (int i = 0; i < stringCount(); ++i) {
            QCOMPARE(static_cast<int>(stringIdAt(i)), i);
            QVERIFY(!str(static_cast<Str>(i)).isEmpty());
        }
        for (const QString& s : allStrings()) {
            const text::LaidText t = text::layoutText(s, text::uiStyle(40), 4000);
            QVERIFY2(t.stats().missing == 0, qPrintable(s));
        }
    }

    void rowsMergeKeysOfOneActionAndNeverInventAny() {
        QVector<shell::KeyBinding> b = {
            {Qt::Key_Left, Qt::NoModifier, QStringLiteral("more"), QStringLiteral("زيادة")},
            {Qt::Key_Right, Qt::NoModifier, QStringLiteral("less"), QStringLiteral("إنقاص")},
            {Qt::Key_Return, Qt::NoModifier, QStringLiteral("go"), QStringLiteral("تنفيذ")},
            {Qt::Key_Enter, Qt::NoModifier, QStringLiteral("go"), QStringLiteral("تنفيذ")},
            {Qt::Key_Space, Qt::NoModifier, QStringLiteral("go"), QStringLiteral("تنفيذ")},
        };
        const QVector<KeyRow> rows = rowsOf(b);
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows[0].keys, QStringLiteral("السهم الأيسر"));   // an arrow carries a symbol, not a Latin word: no brackets
        QCOMPARE(rows[2].action, QStringLiteral("go"));
        QStringList parts = rows[2].keys.split(QStringLiteral(" / "));
        QCOMPARE(parts.size(), 2);   // Return and Enter are one name
        QVERIFY(parts.contains(shell::KeyMap::keyNameAr(b[2])));
        QVERIFY(parts.contains(shell::KeyMap::keyNameAr(b[4])));
        QVERIFY(!rows[2].keys.contains(QStringLiteral("Return")));
        QCOMPARE(overlayTitle(QStringLiteral("settings")), str(Str::TitleSettings));
        QCOMPARE(overlayTitle(QStringLiteral("settings.choice")), str(Str::TitleSettings));
        QCOMPARE(overlayTitle(QStringLiteral("never-heard-of-it")), QStringLiteral("never-heard-of-it"));
    }

    void helpListsTheGlobalKeysExactlyAsTheRouterHasThem() {
        HelpFixture f;
        f.startHelp();
        HelpOverlay* h = f.openHelp();
        QVERIFY(h);
        const Section* global = nullptr;
        for (const Section& s : h->content().sections)
            if (s.title == str(Str::SectionGlobal)) global = &s;
        QVERIFY(global);
        const QVector<shell::KeyBinding>& bindings = f.win().keys()->globalBindings();
        QVERIFY(bindings.size() >= 4);
        int found = 0;
        for (const shell::KeyBinding& b : bindings) {
            bool ok = false;
            for (const KeyRow& r : global->rows)
                if (r.description == b.descriptionAr && r.keys.contains(keyLabel(b))) ok = true;
            QVERIFY2(ok, qPrintable(b.action));
            ++found;
        }
        QCOMPARE(found, bindings.size());
        QStringList keys;
        for (const KeyRow& r : global->rows) keys << r.keys;
        for (const QString& k : {QStringLiteral("F1"), QStringLiteral("F3"), QStringLiteral("F4"), QStringLiteral("F5")}) QVERIFY2(keys.contains(k), qPrintable(k));
    }

    void aKeyBoundLaterAppearsAndAKeyOfAnOpenOverlayIsListedFromItsOwnMap() {
        HelpFixture f;
        f.startHelp();
        f.win().keys()->bindToggle(Qt::Key_F9, QStringLiteral("nothing"), QStringLiteral("مفتاح جديد للاختبار"));
        settings::SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        HelpOverlay* h = f.openHelp();
        // the settings screen is open: its section is listed, built from ITS key map
        const Section* sec = sectionFor(h->content(), QStringLiteral("settings"));
        QVERIFY2(sec, "an open overlay with a key map gets a section");
        QCOMPARE(sec->title, str(Str::TitleSettings));
        const QVector<shell::KeyBinding>& real = s->keyMap()->bindings();
        QVERIFY(!real.isEmpty());
        for (const shell::KeyBinding& b : real) {
            bool ok = false;
            for (const KeyRow& r : sec->rows)
                if (r.description == b.descriptionAr && r.keys.contains(keyLabel(b)) && r.action == b.action) ok = true;
            QVERIFY2(ok, qPrintable(b.action));
        }
        // and nothing else: the count of actions equals the map's distinct (action, description) pairs
        QSet<QString> distinct;
        for (const shell::KeyBinding& b : real) distinct.insert(b.action + QLatin1Char('|') + b.descriptionAr);
        QCOMPARE(sec->rows.size(), distinct.size());
        // the F9 binding made after the feature registered is in the global section
        bool f9 = false;
        for (const Section& g : h->content().sections)
            if (hasRow(g, QStringLiteral("مفتاح جديد للاختبار"))) f9 = true;
        QVERIFY(f9);
    }

    void aClosedFeatureAddsItsMapThroughTheHub() {
        HelpFixture f;
        f.startHelp();
        shell::KeyMap map;
        map.add({Qt::Key_B}, QStringLiteral("blank"), QStringLiteral("إخفاء الشاشة"));
        f.hh->addSource({QStringLiteral("العرض"), [&map] { return &map; }});
        HelpOverlay* h = f.openHelp();
        bool seen = false;
        for (const Section& s : h->content().sections)
            if (s.title == QStringLiteral("العرض") && hasRow(s, QStringLiteral("إخفاء الشاشة"))) seen = true;
        QVERIFY(seen);
        // a source that has nothing to say adds no section
        f.hh->addSource({QStringLiteral("فارغ"), [] { return static_cast<const shell::KeyMap*>(nullptr); }});
        f.ov().closeTop();
        h = f.openHelp();
        for (const Section& s : h->content().sections) QVERIFY(s.title != QStringLiteral("فارغ"));
    }

    /// Each feature registers the keys of its own screen (FeatureHost::addHelpSource); help lists them while the screen is closed, and the live
    /// table of the open screen replaces the registered one (no double section).
    void eachFeatureRegistersItsOwnKeysForTheClosedScreen() {
        HelpFixture f;
        f.start({{"help", &mithnah::app::registerFeature_help},
                 {"pairing", &mithnah::app::registerFeature_pairing},
                 {"onboarding", &mithnah::app::registerFeature_onboarding}});
        QVERIFY(f.rt->host().helpSources().size() >= 2);
        auto countRows = [](const HelpContent& c, const QString& action) {
            int n = 0;
            for (const Section& s : c.sections)
                for (const KeyRow& r : s.rows)
                    if (r.action == action) ++n;
            return n;
        };
        HelpOverlay* h = f.openHelp();
        QVERIFY(h);
        const QString pairingTitle = pairing::str(pairing::Str::Title);
        bool pairingSection = false, pickerSection = false;
        for (const Section& s : h->content().sections) {
            if (s.title == pairingTitle && hasRow(s, pairing::str(pairing::Str::KeyHotspot))) pairingSection = true;
            if (s.title == onboarding::str(onboarding::Str::SettingsTitle) && hasRow(s, onboarding::str(onboarding::Str::KeyChoose))) pickerSection = true;
        }
        QVERIFY2(pairingSection, "the pairing screen's key is listed while the screen is closed");
        QVERIFY2(pickerSection, "the location picker's keys are listed while the screen is closed");
        QCOMPARE(countRows(h->content(), QStringLiteral("hotspot")), 1);
        // with the pairing screen open its live table is listed, once
        f.ov().closeTop();
        QVERIFY(f.ov().open(QString::fromLatin1(shell::ids::kPairing)));
        QVERIFY(f.ov().open(QString::fromLatin1(shell::ids::kHelp)));
        h = qobject_cast<HelpOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kHelp)));
        QVERIFY(h);
        QCOMPARE(countRows(h->content(), QStringLiteral("hotspot")), 1);
    }

    /// Ruling 107: with everything the real app registers, the F-keys come first, then the screen that is open, then the other screens
    /// as collapsed sections in the order people use them; nothing is listed twice and nothing registered is lost.
    void theFKeysComeFirstThenTheOpenScreenThenTheOthersCollapsed() {
        HelpFixture f;
        f.start(helptest::realFeatures());
        helptest::finishFirstRun(f);
        QCOMPARE(int(f.rt->host().helpSources().size()), helptest::kRealHelpSources);
        HelpOverlay* h = f.openHelp();
        QVERIFY(h);
        {   // nothing else open: F-keys, then all six screens collapsed, then help's own keys
            const QVector<Section>& s = h->content().sections;
            QCOMPARE(s[0].title, str(Str::SectionGlobal));
            QVERIFY(!s[0].collapsed);
            QStringList keys;
            for (const KeyRow& r : s[0].rows) keys << r.keys;
            for (const QString& k : {QStringLiteral("F1"), QStringLiteral("F3"), QStringLiteral("F4"), QStringLiteral("F5")}) QVERIFY2(keys.contains(k), qPrintable(k));
            QCOMPARE(s.last().overlayId, QString::fromLatin1(shell::ids::kHelp));   // help's own scroll keys close the page
            QCOMPARE(int(s.size()), 2 + helptest::kRealHelpSources);
            QStringList titles;
            for (int i = 1; i + 1 < s.size(); ++i) {
                QVERIFY2(s[i].collapsed, qPrintable(s[i].title));
                QVERIFY(!s[i].rows.isEmpty());   // the rows are still in the data
                titles << s[i].title;
            }
            QCOMPARE(titles.first(), str(Str::TitleSettings));   // the screens people use, in that order
            QCOMPARE(titles.at(1), library::strings::title());
            QCOMPARE(titles.last(), onboarding::str(onboarding::Str::SettingsTitle));
            QCOMPARE(titles.size(), int(QSet<QString>(titles.begin(), titles.end()).size()));
        }
        // settings open: ITS section follows the F-keys, live and expanded, and is not repeated among the closed ones
        f.ov().closeTop();
        QVERIFY(f.openSettings());
        h = f.openHelp();
        QVERIFY(h);
        const QVector<Section>& s = h->content().sections;
        QCOMPARE(s[0].title, str(Str::SectionGlobal));
        QCOMPARE(s[1].overlayId, QString::fromLatin1(shell::ids::kSettings));
        QVERIFY(!s[1].collapsed);
        int settingsSections = 0, collapsed = 0;
        for (const Section& x : s) {
            if (x.title == str(Str::TitleSettings)) ++settingsSections;
            if (x.collapsed) ++collapsed;
        }
        QCOMPARE(settingsSections, 1);
        QCOMPARE(collapsed, helptest::kRealHelpSources - 1);
    }

    /// Ruling 154: an operator who reads no Latin sees Arabic names; a Latin cap appears only in brackets (the key's own printing), or as an
    /// F-key or a single letter (the cap is the name). Checked over every key of every screen the real app registers.
    void keyNamesAreArabicWithTheLatinCapOnlyInBrackets() {
        HelpFixture f;
        f.start(helptest::realFeatures());
        helptest::finishFirstRun(f);
        HelpOverlay* h = f.openHelp();
        QVERIFY(h);
        QCOMPARE(shell::KeyMap::keyNameAr({Qt::Key_Return, Qt::NoModifier, QString(), QString()}),
                 QStringLiteral("زر الإدخال (\u2066Enter\u2069)"));
        QCOMPARE(shell::KeyMap::keyNameAr({Qt::Key_Left, Qt::NoModifier, QString(), QString()}), QStringLiteral("السهم الأيسر"));
        QCOMPARE(shell::KeyMap::keyNameAr({Qt::Key_D, Qt::ControlModifier, QString(), QString()}), QStringLiteral("زر التحكم + D"));   // ruling 208: no cap for Ctrl
        int rows = 0;
        const QRegularExpression bracketed(QStringLiteral("\\([^)]*\\)"));
        for (const Section& sec : h->content().sections)
            for (const KeyRow& r : sec.rows) {
                ++rows;
                QString plain = r.keys;
                plain.remove(QChar(0x2066)).remove(QChar(0x2069));
                plain.remove(bracketed);
                for (QString token : plain.split(QRegularExpression(QStringLiteral("[ /+]+")), Qt::SkipEmptyParts)) {
                    if (token.size() == 1 || QRegularExpression(QStringLiteral("^F\\d+$")).match(token).hasMatch()) continue;   // a letter or an F-key
                    QVERIFY2(!QRegularExpression(QStringLiteral("[A-Za-z]")).match(token).hasMatch(), qPrintable(r.keys));
                }
            }
        QVERIFY(rows > 20);
    }

    /// Ruling 204: the settings card of the help screen names the place and nothing raw: no coordinates, no zone line, no zone id (ruling 152).
    void theHelpCardShowsThePlaceNameOnly() {
        qputenv("MITHNAH_CONTENT_DIR", MITHNAH_CONTENT_DIR);
        HelpFixture f;
        f.startHelp();
        HelpOverlay* h = f.openHelp();
        QVERIFY(h);
        QString place;
        for (const InfoRow& r : h->content().config) {
            QVERIFY2(r.label != QStringLiteral("التوقيت") && r.label != QStringLiteral("الإحداثيات"), qPrintable(r.label));
            if (r.label == str(Str::CfgPlace)) place = r.value;
        }
        QCOMPARE(place, f.cfg().config().location.name);
        QVERIFY(!place.isEmpty());
    }

    /// Ruling 208: no key name wraps: every name of every key of the full page fits on one line in the cap column, at the three screen sizes.
    void noKeyNameWraps() {
        HelpFixture f;
        f.start(helptest::realFeatures());
        helptest::finishFirstRun(f);
        f.openSettings();
        HelpOverlay* h = f.openHelp();
        QVERIFY(h);
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
            const settings::kit::Look look(&f.rt->host().theme, size);
            const int page = std::min(size.width() - 2 * look.px(theme::space::k6), look.px(1500));
            const int cap = h->keyColumnWidth(page, look);
            int names = 0;
            for (const Section& s : h->content().sections) {
                if (s.collapsed) continue;   // a closed screen shows one line, no key names
                for (const KeyRow& r : s.rows)
                    for (const QString& n : r.keys.split(QStringLiteral(" / "))) {
                        ++names;
                        const text::LaidText t = text::layoutText(n, settings::kit::style(look, 32, QColor(Qt::white)), cap - look.px(16));
                        QVERIFY2(t.lineCount() == 1, qPrintable(QStringLiteral("%1 cap %2 page %3 size %4").arg(n).arg(cap).arg(page).arg(size.width())));
                    }
            }
            QVERIFY(names > 20);
        }
        // a cap holds ONE key: a row of several keys is drawn as several caps (the Enter / space-bar row is two)
        int multi = 0;
        for (const Section& s : h->content().sections) {
            if (s.collapsed) continue;
            for (const KeyRow& r : s.rows) {
                const QStringList caps = HelpOverlay::keyCaps(r.keys);
                QCOMPARE(caps, r.keys.split(QStringLiteral(" / ")));
                for (const QString& c : caps) QVERIFY2(!c.contains(QStringLiteral(" / ")), qPrintable(c));
                if (caps.size() > 1) ++multi;
            }
        }
        QVERIFY2(multi > 0, "no row with two keys was found: the check looks at nothing");
    }

    /// Ruling 208: the Latin cap in brackets only for Enter, Esc, PgUp and PgDn; every other key has its Arabic name alone.
    void onlyFourKeysCarryALatinCap() {
        for (int key : {Qt::Key_Space, Qt::Key_Home, Qt::Key_End, Qt::Key_Backspace, Qt::Key_Delete, Qt::Key_Tab, Qt::Key_Left}) {
            const QString name = shell::KeyMap::keyNameAr({key, Qt::NoModifier, QString(), QString()});
            QVERIFY2(!QRegularExpression(QStringLiteral("[A-Za-z]")).match(name).hasMatch(), qPrintable(name));
        }
        const QString ctrl = shell::KeyMap::keyNameAr({Qt::Key_Left, Qt::ControlModifier, QString(), QString()});
        QVERIFY2(!QRegularExpression(QStringLiteral("[A-Za-z]")).match(ctrl).hasMatch(), qPrintable(ctrl));
        for (const auto& [key, cap] : {std::pair<int, const char*>{Qt::Key_Return, "Enter"}, {Qt::Key_Escape, "Esc"}, {Qt::Key_PageUp, "PgUp"}, {Qt::Key_PageDown, "PgDn"}}) {
            const QString name = shell::KeyMap::keyNameAr({key, Qt::NoModifier, QString(), QString()});
            QVERIFY2(name.contains(QLatin1String(cap)), qPrintable(name));
        }
    }

    void everyRowHasItsGlyphsInTheBundledFont() {
        HelpFixture f;
        f.startHelp();
        f.openSettings();
        HelpOverlay* h = f.openHelp();
        int rows = 0;
        for (const Section& s : h->content().sections) {
            QVERIFY(text::layoutText(s.title, text::uiStyle(40), 4000).stats().missing == 0);
            for (const KeyRow& r : s.rows) {
                for (const QString& t : {r.keys, r.description}) {
                    const text::LaidText laid = text::layoutText(text::ltrIsolate(t), text::uiStyle(40), 4000);
                    QVERIFY2(laid.stats().missing == 0, qPrintable(t));
                    QVERIFY2(laid.stats().families == QSet<QString>{QString::fromLatin1(theme::kUiFamily)}, qPrintable(t));
                }
                ++rows;
            }
        }
        QVERIFY(rows >= 8);
        for (const InfoRow& r : h->content().config) {
            QVERIFY2(text::layoutText(r.label, text::uiStyle(40), 4000).stats().missing == 0, qPrintable(r.label));
            QVERIFY2(text::layoutText(r.value, text::uiStyle(40), 4000).stats().missing == 0, qPrintable(r.value));
        }
    }

    void configRowsAndSupportContactFollowTheConfig() {
        HelpFixture f;
        f.startHelp();
        QVERIFY(f.cfg().update([](config::Config& c) {
                    c.mosqueName = QStringLiteral("مسجد الهدى");
                    c.imamName.clear();
                    c.supportContact = QStringLiteral("0770 000 0000");
                    c.locationSource = QStringLiteral("city");
                    c.locationAccuracyMeters = 150;
                    c.clockFormat = QStringLiteral("24");
                    c.method = QStringLiteral("Tehran");
                }).ok());
        HelpOverlay* h = f.openHelp();
        auto value = [&](Str label) {
            for (const InfoRow& r : h->content().config)
                if (r.label == str(label)) return r.value;
            return QString(QStringLiteral("<missing>"));
        };
        QCOMPARE(value(Str::CfgMosque), QStringLiteral("مسجد الهدى"));
        QCOMPARE(value(Str::CfgImam), str(Str::CfgNone));
        QCOMPARE(value(Str::CfgMethod), settings::methodNameAr(QStringLiteral("Tehran")));
        QCOMPARE(value(Str::CfgSource), str(Str::SrcCity));
        QVERIFY(value(Str::CfgAccuracy).startsWith(str(Str::AccGood)));  // 150 m
        QCOMPARE(value(Str::CfgClock), str(Str::Clock24));
        QCOMPARE(h->content().supportContact, QStringLiteral("0770 000 0000"));
        // a change while help is open shows at once
        QVERIFY(f.cfg().update([](config::Config& c) { c.mosqueName = QStringLiteral("اسم آخر"); }, config::Origin::Phone).ok());
        QCOMPARE(value(Str::CfgMosque), QStringLiteral("اسم آخر"));
        // ruling 629: the typed names keep the order of a telephone number in them (the mosque, the imam, the place)
        const QString kept = QStringLiteral("للتواصل \u202d055 123 4567\u202c");
        QVERIFY(f.cfg().update([](config::Config& c) {
                    c.mosqueName = QStringLiteral("للتواصل 055 123 4567");
                    c.imamName = QStringLiteral("للتواصل 055 123 4567");
                    c.location.name = QStringLiteral("للتواصل 055 123 4567");
                }, config::Origin::Phone).ok());
        QCOMPARE(value(Str::CfgMosque), kept);
        QCOMPARE(value(Str::CfgImam), kept);
        QCOMPARE(value(Str::CfgPlace), kept);
    }

    /// The callout under the settings table draws the contact through the one helper: three typed groups stay in the typed order (the old
    /// ltrIsolate(toArabicIndic(...)) drew them reversed), and with none written the callout is the sentence that says so.
    void theSupportCalloutUsesTheTypedNumberHelper() {
        const QString contact = QStringLiteral("0770 123 4567");
        QCOMPARE(HelpOverlay::supportText(contact), str(Str::SupportTitle) + QStringLiteral(" ") + text::contactText(contact));
        QVERIFY(HelpOverlay::supportText(contact).contains(QStringLiteral("\u202d٠٧٧٠ ١٢٣ ٤٥٦٧\u202c")));
        QCOMPARE(HelpOverlay::supportText(QString()), str(Str::SupportAsk));
        QVERIFY(HelpOverlay::supportNote(contact).isEmpty());
        // ruling 754: the card says the toast's own sentence, and the none-case says the same words as the toast's none-case line
        QCOMPARE(str(Str::SupportTitle), QStringLiteral("للمساعدة اتصل بالدعم:"));
        QVERIFY(shell::strings::supportContactLine(contact).startsWith(str(Str::SupportTitle)));
        QCOMPARE(str(Str::SupportAsk), shell::strings::supportContactAskInstaller());
    }

    /// Rulings 581, 585: the F1 callout, laid out as the product does it, shows the groups of a typed number from left to right. Red on the old
    /// ltrIsolate(toArabicIndic(...)): Qt drew «٤٥٦٧ ١٢٣ ٠٧٧٠» (the committed help goldens before this change show it).
    void theSupportCalloutKeepsTheTypedOrderOfItsGroups() {
        struct Row {
            QString typed;
            QStringList groups;
        };
        const QVector<Row> rows = {
            {QStringLiteral("0770 123 4567"), {QStringLiteral("٠٧٧٠"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")}},
            {QStringLiteral("0770-123-4567"), {QStringLiteral("٠٧٧٠"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")}},
            {QStringLiteral("+966 55 123 4567"), {QStringLiteral("٩٦٦"), QStringLiteral("٥٥"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")}},
            {QStringLiteral("أبو أحمد 055 123 4567"), {QStringLiteral("٠٥٥"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")}},
        };
        for (const Row& r : rows) {
            const QString why = testutil::visualOrderProblem(HelpOverlay::supportText(r.typed), r.groups);
            QVERIFY2(why.isEmpty(), qPrintable(r.typed + QStringLiteral(": ") + why));
        }
    }

    /// Rulings 559, 754: with no contact written the callout is two lines: whom to call now, then where to write one («اكتبه من «الإعدادات» ثم
    /// «متقدّم».»), quieter. Both are drawn, the card ends inside the page at the end of the scroll, and the words are in the bundled font, at every
    /// text size at 1280x720; the title is the toast's own sentence, so the two screens say the same words (ruling 754).
    void theNoneCalloutHasTwoLinesAndStaysInThePageAtEveryTextSize() {
        QCOMPARE(HelpOverlay::supportText(QString()), str(Str::SupportAsk));
        QCOMPARE(HelpOverlay::supportNote(QString()), str(Str::SupportNone));
        QVERIFY(HelpOverlay::supportNote(QStringLiteral("0770 123 4567")).isEmpty());
        for (const QString& size : {QStringLiteral("normal"), QStringLiteral("large"), QStringLiteral("x-large")}) {
            HelpFixture f;
            f.startHelp();
            f.win().resize(1280, 720);
            // the size goes in with the config: a save applies the config's own text size, so one set on the theme before it would be lost
            QVERIFY(f.cfg().update([&size](config::Config& c) {
                        c.textSize = size;
                        c.supportContact.clear();
                    }).ok());
            QCOMPARE(f.rt->host().theme.textSize(), size);
            HelpOverlay* h = f.openHelp();
            QVERIFY(h);
            QCoreApplication::processEvents();
            h->onAction(QStringLiteral("last"));
            QCoreApplication::processEvents();
            h->repaint();
            QCOMPARE(h->size(), QSize(1280, 720));
            const QImage img = h->grab().toImage().convertToFormat(QImage::Format_RGB32);
            const QRgb bg = img.pixel(img.width() / 2, img.height() - 1);
            // the last row that holds ink, away from the scroll bar at the left edge: the card's bottom edge, with the page margin below it
            int lastInk = -1;
            for (int y = img.height() - 1; y >= 0 && lastInk < 0; --y)
                for (int x = 60; x < img.width(); ++x)
                    if (img.pixel(x, y) != bg) {
                        lastInk = y;
                        break;
                    }
            QVERIFY2(lastInk > 0 && lastInk < img.height() - 8, qPrintable(size + QStringLiteral(": the callout reaches the bottom edge, last ink row ") + QString::number(lastInk)));
            for (const QString& line : {HelpOverlay::supportText(QString()), HelpOverlay::supportNote(QString())})
                QCOMPARE(text::layoutText(line, text::uiStyle(36), 4000).stats().missing, 0);
        }
    }

    void f1TogglesEscClosesAndAnotherScreenOpeningMakesWayForIt() {
        HelpFixture f;
        f.startHelp();
        f.key(Qt::Key_F1);
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kHelp)));
        f.key(Qt::Key_F1);
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kHelp)));
        f.key(Qt::Key_F1);
        f.key(Qt::Key_Escape);
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kHelp)));
        f.key(Qt::Key_F1);
        f.key(Qt::Key_F3);  // settings opens; help would be hidden behind it otherwise
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kSettings)));
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kHelp)));
    }

    void realF1OverTheSettingsScreenListsItsOwnKeys() {
        // the settings footer tells people to press F1 for the keys of the screen: prove that it does that, with real keys
        HelpFixture f;
        f.startHelp();
        f.key(Qt::Key_F3);
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kSettings)));
        f.key(Qt::Key_F1);
        auto* h = qobject_cast<HelpOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kHelp)));
        QVERIFY2(h && f.ov().isOpen(QString::fromLatin1(shell::ids::kHelp)), "F1 over the settings screen opens help");
        QVERIFY2(f.ov().isOpen(QString::fromLatin1(shell::ids::kSettings)), "and does not close the screen it explains");
        const Section* sec = sectionFor(h->content(), QStringLiteral("settings"));
        QVERIFY(sec);
        QVERIFY(!sec->rows.isEmpty());
    }

    void scrollKeysMoveAndStayInRange() {
        HelpFixture f;
        f.startHelp();
        HelpOverlay* h = f.openHelp();
        f.win().repaint();
        QCOMPARE(h->scroll(), 0);
        f.key(Qt::Key_End);
        f.win().repaint();
        const int end = h->scroll();
        QVERIFY(end >= 0);
        f.key(Qt::Key_Down);
        f.win().repaint();
        QVERIFY(h->scroll() >= end);  // clamped, never beyond the end
        f.key(Qt::Key_Home);
        QCOMPARE(h->scroll(), 0);
        f.key(Qt::Key_PageDown);
        f.key(Qt::Key_PageUp);
        QCOMPARE(h->scroll(), 0);
    }
};

QTEST_MAIN(TestHelpUi)
#include "test_help_ui.moc"
