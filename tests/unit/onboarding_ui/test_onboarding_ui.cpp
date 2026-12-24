// Work order 4-4, onboarding and the location picker: offline city search against the reference vectors, coordinate parsing, the stages and
// Esc rules (old defect 12), ONE config write per choice (including the regional method on first run), skip, failures, and the string table.
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include "settings/kit.h"
#include "config/region_profile.h"
#include "errors/catalogue.h"
#include "fonts/font_set.h"
#include "onboarding/city_search.h"
#include "onboarding/feature.h"
#include "onboarding/location_logic.h"
#include "onboarding/location_overlay.h"
#include "onboarding/strings_ar.h"
#include "place_confirm/strings_ar.h"
#include "settings/click_guard.h"
#include "settings_fixture.h"
#include "text/text_layout.h"
#include "text/text_style.h"
#include "theme/tokens.h"

using namespace mithnah;
using namespace mithnah::onboarding;
using testutil::ChangeLog;
using testutil::SettingsFixture;
using Stage = LocationOverlay::Stage;

namespace {

struct OnboardingFixture : SettingsFixture {
    /// The first run opens on the region question (ruling 174). Most tests are about the city search and come after it, so they answer
    /// "no" first unless they say `keepRegionQuestion` (the tests of the question itself).
    bool keepRegionQuestion = false;
    /// After "no" the screen shows the build's villages as tiles (ruling 191). The older tests are about the city list, so they go on to it
    /// unless they say `keepTiles`.
    bool keepTiles = false;
    void startAll(const std::function<void(const QString&)>& before = nullptr) {
        start({{"onboarding", &mithnah::app::registerFeature_onboarding}, {"settings", &mithnah::app::registerFeature_settings}}, before);
        hub = win().findChild<settings::SettingsHub*>();
        // the fixture hands the keyboard to the window after the screen opened; production shows the window first, the screen opens after
        if (LocationOverlay* o = firstRun()) {
            o->setFocus(Qt::OtherFocusReason);
            if (!keepRegionQuestion) answerNo(o);
            if (!keepRegionQuestion && !keepTiles) toCities(o);
        }
    }
    static void answerNo(LocationOverlay* o) {
        if (o && o->stage() == Stage::Region) o->regionNo();
    }
    static void toCities(LocationOverlay* o) {
        if (o && o->stage() == Stage::Search && o->tiles()) o->showOtherCities();
    }
    /// A city whose point is not the build's default place (so choosing it is a visible change whatever profile the build has).
    int cityOtherThanTheRegion(LocationOverlay* o) {
        const config::RegionProfile& r = config::buildRegion();
        for (int i = 0; i < o->items().size(); ++i) {
            const auto c = oh()->cities()->byId(o->items()[i].cityId);
            if (c && (qAbs(c->lat - r.lat) > 0.1 || qAbs(c->lng - r.lng) > 0.1)) return i;
        }
        return -1;
    }
    LocationOverlay* firstRun() { return qobject_cast<LocationOverlay*>(ov().find(QString::fromLatin1(shell::ids::kOnboarding))); }
    LocationOverlay* picker() { return qobject_cast<LocationOverlay*>(ov().find(QString::fromLatin1(ids::kLocationPicker))); }
    OnboardingHub* oh() { return win().findChild<OnboardingHub*>(); }
    /// UX-A7: a screen is answered only after it has been painted; offscreen that happens on demand. The guard's clock always passes unless `guardRuns`.
    void paintNow() {
        if (LocationOverlay* o = firstRun()) o->repaint();
        else if (LocationOverlay* p = picker()) p->repaint();
    }
    void key(int k, Qt::KeyboardModifiers m = Qt::NoModifier) {
        paintNow();
        SettingsFixture::key(k, m);
    }
    void hold(int k) {
        paintNow();
        SettingsFixture::hold(k);
    }
};

QByteArray contentFile(const char* rel) {
    QFile f(QStringLiteral(MITHNAH_CONTENT_DIR "/") + QString::fromLatin1(rel));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

}  // namespace

class TestOnboardingUi : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
        qputenv("MITHNAH_CONTENT_DIR", MITHNAH_CONTENT_DIR);
    }

    // ---- strings ------------------------------------------------------------------------------------------------------------------

    void stringTableIsInOrderWithGlyphs() {
        QCOMPARE(stringCount(), static_cast<int>(Str::kCount));
        for (int i = 0; i < stringCount(); ++i) {
            QCOMPARE(static_cast<int>(stringIdAt(i)), i);
            QVERIFY(!str(static_cast<Str>(i)).isEmpty());
        }
        for (const QString& s : allStrings()) {
            const text::LaidText t = text::layoutText(s, text::uiStyle(40), 4000);
            QVERIFY2(t.stats().missing == 0, qPrintable(s));
            QVERIFY2(t.stats().families == QSet<QString>{QString::fromLatin1(theme::kUiFamily)}, qPrintable(s));
        }
    }

    // ---- UX-A7, UX-A6: one press answers one question ----------------------------------------------------------------------------------

    /// Before the change: a double click on «لا» presses «تخطّي…» under the finger, a double click on that presses «نعم، تخطّي», and Enter twice
    /// on a village saves it.
    void onePressNeverAnswersTwoFirstRunQuestions() {
        OnboardingFixture f;
        f.guardRuns = true;
        f.keepRegionQuestion = true;
        f.startAll();
        ChangeLog log(f.cfg());
        LocationOverlay* o = f.firstRun();
        QVERIFY(o);
        const auto click = [o](int button) { o->repaint(); QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, o->buttonRect(button).center()); };
        const auto secondPress = [o](int button) { o->repaint(); QTest::mouseDClick(o, Qt::LeftButton, Qt::NoModifier, o->buttonRect(button).center()); };

        // the question has only just appeared: neither a click nor a key answers it
        click(0);
        f.key(Qt::Key_Return);
        f.guardNowMs += settings::kClickGuardMs - 1;
        click(0);
        f.key(Qt::Key_Space);
        QVERIFY(log.changes.isEmpty());
        QCOMPARE(o->stage(), Stage::Region);
        f.guardNowMs += 1;

        click(1);                       // «لا»
        secondPress(1);                 // lands on «تخطّي…»
        QCOMPARE(o->stage(), Stage::Search);
        f.guardNowMs += settings::kClickGuardMs;
        click(1);                       // «تخطّي…», meant
        QCOMPARE(o->stage(), Stage::SkipConfirm);
        secondPress(1);                 // lands on «نعم، تخطّي»
        QCOMPARE(o->stage(), Stage::SkipConfirm);
        QVERIFY(log.changes.isEmpty());
        f.key(Qt::Key_Escape);          // Esc is never delayed
        QCOMPARE(o->stage(), Stage::Search);
        f.guardNowMs += settings::kClickGuardMs;

        f.key(Qt::Key_Return);          // the highlighted village
        QCOMPARE(o->stage(), Stage::Confirm);
        f.key(Qt::Key_Return);          // the same press again
        QCOMPARE(o->stage(), Stage::Confirm);
        QVERIFY(log.changes.isEmpty());
        f.guardNowMs += settings::kClickGuardMs;
        f.key(Qt::Key_Return);
        QCOMPARE(log.changes.size(), 1);
        QVERIFY(f.cfg().config().onboardingCompleted);
    }

    /// Ruling 890: a double click that begins just inside the guard saves no place with its second press; «لا» waits no longer than before.
    void theSecondHalfOfARefusedYesSavesNoPlace() {
        for (const bool mouse : {true, false}) {
            OnboardingFixture f;
            f.guardRuns = true;
            f.keepRegionQuestion = true;
            f.startAll();
            ChangeLog log(f.cfg());
            LocationOverlay* o = f.firstRun();
            QVERIFY(o);
            const auto yes = [&] {
                o->repaint();
                if (mouse) QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, o->buttonRect(0).center());
                else f.key(Qt::Key_Return);
            };
            o->repaint();
            f.guardNowMs += settings::kClickGuardMs - 100;
            yes();
            f.guardNowMs += 200;
            yes();
            QVERIFY(log.changes.isEmpty());
            QCOMPARE(o->stage(), Stage::Region);
            f.guardNowMs += settings::kClickGuardMs;   // a whole second without a press
            yes();
            QVERIFY(f.cfg().config().onboardingCompleted);
        }
    }

    void theFirstRunQuestionsSayHowToAnswerWithTheKeys() {
        OnboardingFixture f;
        f.keepRegionQuestion = true;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        QVERIFY(o);
        QCOMPARE(str(Str::ChooseHint), QStringLiteral("اختر بالأسهم ثم زر الإدخال (\u2066Enter\u2069)، أو انقر على جوابك"));
        for (const QSize size : {QSize(1280, 720), QSize(1920, 1080)}) {
            f.win().resize(size);
            for (const Stage stage : {Stage::Region, Stage::SkipConfirm}) {
                if (stage == Stage::SkipConfirm) o->askSkip();
                QCOMPARE(o->stage(), stage);
                QVERIFY(!o->hintRect().isEmpty());
                QVERIFY(o->rect().contains(o->hintRect()));
                QVERIFY(!o->hintRect().intersects(o->buttonRect(0)));
                QVERIFY(!o->hintRect().intersects(o->buttonRect(1)));
                if (stage == Stage::SkipConfirm) o->skipNo();
            }
        }
    }

    // ---- city search -----------------------------------------------------------------------------------------------------------------

    void referenceVectorsOfTheSearchRule() {
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/data/city_search_vectors.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject doc = QJsonDocument::fromJson(f.readAll()).object();
        // a mini cities.json from the vectors' own rows (columns id, name, ar, cc, lat, lng, zone, pop); the labels become shortcuts
        QJsonArray cities, shortcuts;
        for (const QJsonValue& v : doc.value(QStringLiteral("rows")).toArray()) {
            const QJsonObject o = v.toObject();
            QJsonArray row = o.value(QStringLiteral("row")).toArray();
            cities.append(row);
            int n = 0;
            for (const QJsonValue& l : o.value(QStringLiteral("labels")).toArray())
                shortcuts.append(QJsonObject{{QStringLiteral("id"), QStringLiteral("s%1_%2").arg(row[0].toInt()).arg(n++)}, {QStringLiteral("ar"), l.toString()},
                                             {QStringLiteral("city"), row[0].toInt()}});
        }
        QJsonObject root{{QStringLiteral("schema"), QStringLiteral("mithnah-cities/1")}, {QStringLiteral("zones"), QJsonArray{QStringLiteral("Asia/Baghdad")}},
                         {QStringLiteral("shortcuts"), shortcuts}, {QStringLiteral("cities"), cities}};
        const auto r = CitySearch::fromJson(QJsonDocument(root).toJson());
        QVERIFY2(r.ok(), "mini cities.json");
        const CitySearch& s = r.value();
        for (const QJsonValue& v : doc.value(QStringLiteral("rows")).toArray()) {
            const QJsonObject o = v.toObject();
            const auto c = s.byId(o.value(QStringLiteral("row")).toArray()[0].toInt());
            QVERIFY(c);
            QCOMPARE(c->displayName(), o.value(QStringLiteral("display")).toString());
        }
        int n = 0;
        for (const QJsonValue& v : doc.value(QStringLiteral("queries")).toArray()) {
            const QJsonObject q = v.toObject();
            QList<int> got;
            for (const City& c : s.search(q.value(QStringLiteral("q")).toString(), 50)) got << c.id;
            QList<int> want;
            for (const QJsonValue& id : q.value(QStringLiteral("ids")).toArray()) want << id.toInt();
            std::sort(got.begin(), got.end());
            std::sort(want.begin(), want.end());
            QVERIFY2(got == want, qPrintable(QStringLiteral("query %1: %2").arg(q.value(QStringLiteral("q")).toString()).arg(++n)));
        }
    }

    void realCityFileSearchAndNearest() {
        const auto r = CitySearch::fromJson(contentFile("data/cities.json"));
        QVERIFY2(r.ok(), "content/data/cities.json");
        const CitySearch& s = r.value();
        QVERIFY(s.size() > 30000);
        QCOMPARE(s.shortcuts().size(), 16);
        // the shortcut label finds its city: «النجف» -> Najaf first
        const QVector<City> najaf = s.search(QStringLiteral("النجف"), 5);
        QVERIFY(!najaf.isEmpty());
        QCOMPARE(najaf[0].id, 98860);
        QCOMPARE(najaf[0].zone, QStringLiteral("Asia/Baghdad"));
        QVERIFY(!s.search(QStringLiteral("kerbala"), 5).isEmpty() || !s.search(QStringLiteral("karbala"), 5).isEmpty());
        QVERIFY(s.search(QStringLiteral(""), 5).isEmpty());
        QVERIFY(s.search(QStringLiteral("zzzzzzqq"), 5).isEmpty());
        QVERIFY(s.search(QStringLiteral("ن"), 3).size() <= 3);
        // every shortcut resolves to a city
        for (const Shortcut& sc : s.shortcuts()) QVERIFY2(s.byId(sc.cityId).has_value(), qPrintable(sc.id));
        const auto near = s.nearest(32.03, 44.33);
        QVERIFY(near);
        QCOMPARE(near->id, 98860);
        QVERIFY(distanceKm(32.0, 44.0, 32.0, 45.0) > 90 && distanceKm(32.0, 44.0, 32.0, 45.0) < 100);
    }

    void malformedCityFilesAreRefused() {
        QVERIFY(!CitySearch::fromJson("not json").ok());
        QVERIFY(!CitySearch::fromJson("{\"schema\":\"other/1\"}").ok());
        QVERIFY(!CitySearch::fromJson("{\"schema\":\"mithnah-cities/1\",\"zones\":[\"A/B\"],\"cities\":[[1,\"x\"]]}").ok());
        QVERIFY(!CitySearch::fromJson("{\"schema\":\"mithnah-cities/1\",\"zones\":[\"A/B\"],\"cities\":[[1,\"x\",null,\"IQ\",1,2,5,0]]}").ok());
        QVERIFY(!CitySearch::fromJson("{\"schema\":\"mithnah-cities/1\",\"zones\":[\"A/B\"],\"cities\":[]}").ok());
    }

    // ---- coordinates ---------------------------------------------------------------------------------------------------------------

    void coordinatesAreReadAsPeopleTypeThem() {
        QCOMPARE(*parseDecimal(QStringLiteral("32.5")), 32.5);
        QCOMPARE(*parseDecimal(QStringLiteral("٣٢٫٥")), 32.5);        // Arabic-Indic digits and separator
        QCOMPARE(*parseDecimal(QStringLiteral("۳۲.۵")), 32.5);        // Persian digits
        QCOMPARE(*parseDecimal(QStringLiteral("32,5")), 32.5);
        QCOMPARE(*parseDecimal(QStringLiteral("32،5")), 32.5);
        QCOMPARE(*parseDecimal(QStringLiteral("  −33.25° ")), -33.25);  // minus sign and degree sign
        QCOMPARE(*parseDecimal(QStringLiteral("-0")), 0.0);
        QCOMPARE(*parseDecimal(QStringLiteral("‎44.3")), 44.3);        // a left-to-right mark pasted along
        for (const char* bad : {"", " ", "abc", "1e3", "1.2.3", "--1", "1-", "12 34", "NaN", "inf", "٣٢٫٥٫٣", "°"})
            QVERIFY2(!parseDecimal(QString::fromUtf8(bad)).has_value(), bad);
        QVERIFY(parseLatitude(QStringLiteral("90")).has_value());
        QVERIFY(!parseLatitude(QStringLiteral("90.01")).has_value());
        QVERIFY(!parseLatitude(QStringLiteral("-91")).has_value());
        QVERIFY(parseLongitude(QStringLiteral("-180")).has_value());
        QVERIFY(!parseLongitude(QStringLiteral("180.5")).has_value());
    }

    // ---- first run ----------------------------------------------------------------------------------------------------------------

    void firstRunOpensTheScreenAndACompletedConfigDoesNot() {
        OnboardingFixture f;
        f.startAll();
        QVERIFY(f.firstRun());
        QCOMPARE(f.firstRun()->stage(), Stage::Search);   // after the region question (answered "no" by the fixture)
        QVERIFY(f.firstRun()->citiesAvailable());
        QCOMPARE(f.firstRun()->items().size(), 16);  // the 16 shortcuts, offline
        OnboardingFixture g;
        g.start({{"onboarding", &mithnah::app::registerFeature_onboarding}}, [](const QString& dir) {
            QFile file(dir + QStringLiteral("/config.json"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QJsonObject o = config::configToJson(config::defaultConfig());
            o.insert(QStringLiteral("onboardingCompleted"), true);
            file.write(QJsonDocument(o).toJson());
        });
        QVERIFY(g.cfg().config().onboardingCompleted);
        QVERIFY(!g.ov().isOpen(QString::fromLatin1(shell::ids::kOnboarding)));
    }

    // ---- the region question (rulings 174, 184) -----------------------------------------------------------------------------------

    void firstRunAsksOneQuestionAboutTheBuildsRegionWithFocusOnYes() {
        OnboardingFixture f;
        f.keepRegionQuestion = true;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        QVERIFY(o);
        QCOMPARE(o->stage(), Stage::Region);
        QCOMPARE(o->button(), 0);   // «نعم»
        const QString name = config::buildRegion().placeNameAr;
        QVERIFY(!name.isEmpty());
        // F-1: the question names a city and both answers say what they mean; the default place is the profile's first place, which is that city
        QCOMPARE(name, config::buildRegion().places.value(0).nameAr);
        QCOMPARE(str(Str::RegionTitle).arg(name), QStringLiteral("هل المسجد في مدينة %1؟").arg(name));
        QCOMPARE(o->buttonText(0), QStringLiteral("نعم، في %1").arg(name));
        QCOMPARE(o->buttonText(1), QStringLiteral("لا، في مدينة أو قرية أخرى"));
        QVERIFY(str(Str::Skip).arg(name).contains(name));       // the skip label and its question name the same place
        QVERIFY(str(Str::SkipText).arg(name).contains(name));
        // the question is first only on a first run; the picker of the settings goes straight to the search
        auto* p = qobject_cast<LocationOverlay*>(f.ov().open(QString::fromLatin1(ids::kLocationPicker)));
        QVERIFY(p);
        QCOMPARE(p->stage(), Stage::Search);
    }

    void yesConfirmsTheDefaultPlaceInOneWriteAndTheWarningGoes() {
        OnboardingFixture f;
        f.keepRegionQuestion = true;
        f.startAll();
        ChangeLog log(f.cfg());
        LocationOverlay* o = f.firstRun();
        const config::RegionProfile& r = config::buildRegion();
        QVERIFY(!f.cfg().config().locationSource.has_value());
        f.key(Qt::Key_Return);   // one key: the focus is on «نعم»
        QCOMPARE(log.changes.size(), 1);
        QCOMPARE(log.lastKeys().size(), 3);
        for (const QString& k : {QStringLiteral("locationSource"), QStringLiteral("locationFixedAt"), QStringLiteral("onboardingCompleted")})
            QVERIFY2(log.changes.last().touches(k), qPrintable(k));
        const config::Config& c = f.cfg().config();
        QVERIFY(c.onboardingCompleted);
        QCOMPARE(*c.locationSource, QStringLiteral("city"));
        QCOMPARE(c.location.name, r.places.value(0).nameAr);   // F-1: the wall names the city that was asked about
        QCOMPARE(c.location.lat, r.lat);      // the place, its time and its method are the profile's, untouched
        QCOMPARE(c.location.lng, r.lng);
        QCOMPARE(c.zone, r.zone);
        QCOMPARE(c.method, r.method);
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kOnboarding)));
        Q_UNUSED(o);
        settings::SettingsModel m(f.env());
        m.unlock();
        for (const settings::Row& row : m.rows(settings::Tab::Location)) QVERIFY2(row.id != QLatin1String("loc.warning"), "the default-location warning is gone");
    }

    void spaceAlsoAnswersYesAndNoGoesToTheSearchWritingNothing() {
        {
            OnboardingFixture f;
            f.keepRegionQuestion = true;
            f.startAll();
            f.key(Qt::Key_Space);
            QVERIFY(f.cfg().config().onboardingCompleted);
        }
        OnboardingFixture f;
        f.keepRegionQuestion = true;
        f.startAll();
        ChangeLog log(f.cfg());
        LocationOverlay* o = f.firstRun();
        f.key(Qt::Key_Left);    // onto «لا»
        QCOMPARE(o->button(), 1);
        f.key(Qt::Key_Return);
        QCOMPARE(o->stage(), Stage::Search);
        QVERIFY(log.changes.isEmpty());
        QVERIFY(!f.cfg().config().onboardingCompleted);
    }

    void skippingFromTheQuestionKeepsThePlaceAndTheWarning() {
        OnboardingFixture f;
        f.keepRegionQuestion = true;
        f.startAll();
        ChangeLog log(f.cfg());
        LocationOverlay* o = f.firstRun();
        f.key(Qt::Key_Escape);   // Esc at the first stage asks to skip
        QCOMPARE(o->stage(), Stage::SkipConfirm);
        f.key(Qt::Key_Return);   // «لا» is the focused answer: back to the question
        QCOMPARE(o->stage(), Stage::Region);
        QCOMPARE(o->button(), 0);
        f.key(Qt::Key_Escape);
        f.key(Qt::Key_Left);     // «نعم، تخطّي»
        f.key(Qt::Key_Return);
        QCOMPARE(log.changes.size(), 1);
        QCOMPARE(log.lastKeys(), QStringList{QStringLiteral("onboardingCompleted")});
        QVERIFY(!f.cfg().config().locationSource.has_value());
        settings::SettingsModel m(f.env());
        m.unlock();
        bool warns = false;
        for (const settings::Row& row : m.rows(settings::Tab::Location)) warns = warns || row.id == QLatin1String("loc.warning");
        QVERIFY2(warns, "skipping keeps the default-location warning");
    }

    void finishIsOneWriteWithTheRegionalMethodAndTheFlag() {
        OnboardingFixture f;
        f.startAll();
        ChangeLog log(f.cfg());
        LocationOverlay* o = f.firstRun();
        const int pick = f.cityOtherThanTheRegion(o);
        QVERIFY(pick >= 0);
        o->choose(pick);
        QCOMPARE(o->stage(), Stage::Confirm);
        QVERIFY(o->pending().has_value());
        QCOMPARE(f.cfg().config().onboardingCompleted, false);  // nothing is written before the confirmation
        QVERIFY(log.changes.isEmpty());
        o->confirmYes();
        QCOMPARE(log.changes.size(), 1);  // ONE update
        const config::Config& c = f.cfg().config();
        QVERIFY(c.onboardingCompleted);
        QCOMPARE(*c.locationSource, QStringLiteral("city"));
        QVERIFY(c.locationFixedAt.has_value());
        QVERIFY(!c.locationFixedAt->isEmpty());
        QVERIFY(qAbs(c.location.lat - o->pending()->lat) < 1e-9);   // the city that was chosen, not the default place
        QVERIFY(c.method != QStringLiteral("Auto"));
        for (const QString& k : {QStringLiteral("location.lat"), QStringLiteral("location.lng"), QStringLiteral("location.name"), QStringLiteral("locationSource"),
                                 QStringLiteral("locationFixedAt"), QStringLiteral("onboardingCompleted")})
            QVERIFY2(log.changes.last().touches(k), qPrintable(k));
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kOnboarding)));
    }

    void escGoesBackOneStageAndNeverLeavesFirstRunWithoutAnAnswer() {
        OnboardingFixture f;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        o->choose(0);
        QCOMPARE(o->stage(), Stage::Confirm);
        f.key(Qt::Key_Escape);
        QCOMPARE(o->stage(), Stage::Search);
        if (o->hasPlaces()) {   // the list of cities goes back to the villages first
            f.key(Qt::Key_Escape);
            QCOMPARE(o->stage(), Stage::Search);
            QVERIFY(o->tiles());
        }
        f.key(Qt::Key_Escape);  // first stage: Esc asks whether to skip
        QCOMPARE(o->stage(), Stage::SkipConfirm);
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kOnboarding)));
        f.key(Qt::Key_Escape);  // Esc on the question answers "no"
        QCOMPARE(o->stage(), Stage::Search);
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kOnboarding)));
        QVERIFY(!f.cfg().config().onboardingCompleted);
    }

    void skipWritesOnlyTheFlagAndKeepsTheDefaultLocation() {
        OnboardingFixture f;
        f.startAll();
        ChangeLog log(f.cfg());
        LocationOverlay* o = f.firstRun();
        o->askSkip();
        QCOMPARE(o->button(), 0);  // the safe answer is the default
        f.key(Qt::Key_Return);     // Enter on "no" goes back
        QCOMPARE(o->stage(), Stage::Search);
        o->askSkip();
        f.key(Qt::Key_Left);       // switch to "yes, skip"
        QCOMPARE(o->button(), 1);
        f.key(Qt::Key_Return);
        QCOMPARE(log.changes.size(), 1);
        QCOMPARE(log.lastKeys(), QStringList{QStringLiteral("onboardingCompleted")});
        QVERIFY(!f.cfg().config().locationSource.has_value());
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kOnboarding)));
        // and the settings screen keeps warning about the default (old defect 16)
        settings::SettingsModel m(f.env());
        m.unlock();
        bool warns = false;
        for (const settings::Row& r : m.rows(settings::Tab::Location)) warns = warns || r.id == QLatin1String("loc.warning");
        QVERIFY(warns);
    }

    void keyboardOnlyFlowThroughTheList() {
        OnboardingFixture f;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        QCOMPARE(o->selected(), 0);
        f.key(Qt::Key_Down);
        QCOMPARE(o->selected(), 1);
        f.key(Qt::Key_Up);
        QCOMPARE(o->selected(), 0);
        for (int i = 0; i < 20; ++i) f.key(Qt::Key_Down);  // past the end: the buttons
        QCOMPARE(o->button(), 0);
        f.key(Qt::Key_Return);
        QCOMPARE(o->stage(), Stage::Coords);
        f.key(Qt::Key_Escape);
        QCOMPARE(o->stage(), Stage::Search);
        f.key(Qt::Key_Return);  // Enter in the field chooses the selected row
        QCOMPARE(o->stage(), Stage::Confirm);
        // the Enter that picked the city must not also press the primary button of the next stage (QLineEdit ignores Enter, the window
        // would route it again): nothing is saved yet
        QVERIFY(!f.cfg().config().onboardingCompleted);
        f.key(Qt::Key_Return);  // the primary button
        QVERIFY(f.cfg().config().onboardingCompleted);
    }

    void typingFindsCitiesWithRealKeys() {
        OnboardingFixture f;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        QVERIFY2(o->queryEdit()->hasFocus(), QApplication::focusWidget() ? QApplication::focusWidget()->metaObject()->className() : "none");
        for (const QChar c : QStringLiteral("najaf")) f.key(QChar(c).toUpper().unicode() == c.unicode() ? c.unicode() : QChar(c).toUpper().unicode());
        QCOMPARE(o->queryEdit()->text(), QStringLiteral("najaf"));
        QVERIFY(!o->items().isEmpty());
        QCOMPARE(o->items()[0].cityId, 98860);
    }

    // ---- the villages of the build's profile (rulings 190-191) --------------------------------------------------------------------

    void noButtonShowsTheProfilesVillagesAsTilesInTheProfilesOrder() {
        const auto& places = config::buildRegion().places;
        if (places.isEmpty()) QSKIP("this build's profile lists no places");
        OnboardingFixture f;
        f.keepTiles = true;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        QCOMPARE(o->stage(), Stage::Search);
        QVERIFY(o->tiles());
        QCOMPARE(o->items().size(), places.size());   // no cap: every place, scrolling
        for (int i = 0; i < places.size(); ++i) QCOMPARE(o->items()[i].label, places[i].nameAr);
        QCOMPARE(o->items()[0].label, config::buildRegion().places[0].nameAr);
        QVERIFY(o->tileColumns() >= 2);
        QVERIFY(o->visibleRows() >= 1);
        QVERIFY2(o->queryEdit()->hasFocus(), "the box has the keyboard: typing filters the tiles at once");
    }

    void theBoxFiltersTilesByFoldedArabicNameAndAlternativeSpellings() {
        const auto& places = config::buildRegion().places;
        if (places.isEmpty()) QSKIP("this build's profile lists no places");
        OnboardingFixture f;
        f.keepTiles = true;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        const int k = places.size() - 1;
        o->setQuery(places[k].nameAr);
        QVERIFY(!o->items().isEmpty());
        bool found = false;
        for (const auto& it : o->items()) found = found || it.label == places[k].nameAr;
        QVERIFY(found);
        // folding: a hamza or taa marbuta spelled the other way still finds it
        QString folded = places[k].nameAr;
        folded.replace(QChar(0x0629), QChar(0x0647)).replace(QChar(0x0623), QChar(0x0627)).replace(QChar(0x0649), QChar(0x064A));
        o->setQuery(folded);
        found = false;
        for (const auto& it : o->items()) found = found || it.label == places[k].nameAr;
        QVERIFY2(found, qPrintable(folded));
        for (const auto& p : places)
            if (!p.altNames.isEmpty()) {
                o->setQuery(p.altNames.first());
                found = false;
                for (const auto& it : o->items()) found = found || it.label == p.nameAr;
                QVERIFY2(found, qPrintable(p.altNames.first()));
                break;
            }
        o->setQuery(QStringLiteral("zzzzzzzz"));
        QVERIFY(o->items().isEmpty());
        o->setQuery(QString());
        QCOMPARE(o->items().size(), places.size());
    }

    void arrowsMoveByTileAndByRowAndRightToLeftAndEnterPicksWithOneKey() {
        const auto& places = config::buildRegion().places;
        if (places.size() < 3) QSKIP("this build's profile lists too few places");
        OnboardingFixture f;
        f.keepTiles = true;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        const int cols = o->tileColumns();
        QCOMPARE(o->selected(), 0);
        f.key(Qt::Key_Left);    // the first tile is at the right edge: Left goes to the next one
        QCOMPARE(o->selected(), 1);
        f.key(Qt::Key_Right);
        QCOMPARE(o->selected(), 0);
        f.key(Qt::Key_Right);   // nothing beyond the first tile
        QCOMPARE(o->selected(), 0);
        f.key(Qt::Key_Down);
        QCOMPARE(o->selected(), qMin(cols, static_cast<int>(places.size()) - 1));
        f.key(Qt::Key_Up);
        QCOMPARE(o->selected(), 0);
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Return);   // ONE key picks the highlighted village
        QCOMPARE(o->stage(), Stage::Confirm);
        QCOMPARE(o->pending()->nameAr, places[1].nameAr);
        QVERIFY(!f.cfg().config().onboardingCompleted);   // choosing is not saving
    }

    void downFromTheLastRowReachesTheButtonsAndTheFirstOpensTheCityList() {
        if (config::buildRegion().places.isEmpty()) QSKIP("this build's profile lists no places");
        OnboardingFixture f;
        f.keepTiles = true;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        for (int i = 0; i < 60; ++i) f.key(Qt::Key_Down);
        QCOMPARE(o->button(), 0);
        QCOMPARE(o->stage(), Stage::Search);
        QVERIFY(o->tiles());
        f.key(Qt::Key_Return);   // «مدينة أخرى أو إحداثيات»
        QVERIFY(!o->tiles());
        QCOMPARE(o->stage(), Stage::Search);
        QVERIFY(!o->items().isEmpty());
        QVERIFY(o->items().size() <= 16 + 2);   // the shortcut list
        f.key(Qt::Key_Escape);                   // back to the villages
        QVERIFY(o->tiles());
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kOnboarding)));
    }

    void aVillageGoesToConfirmWithTodaysFiveTimesAndSavesOnceKeepingTheProfilesMethod() {
        const auto& places = config::buildRegion().places;
        if (places.isEmpty()) QSKIP("this build's profile lists no places");
        OnboardingFixture f;
        f.keepTiles = true;
        f.startAll();
        ChangeLog log(f.cfg());
        LocationOverlay* o = f.firstRun();
        const QString method = f.cfg().config().method;
        o->choose(0);
        QCOMPARE(o->stage(), Stage::Confirm);
        QCOMPARE(o->pending()->nameAr, places[0].nameAr);
        QVERIFY2(!o->near(), "a named village needs no «قرب» line");
        QCOMPARE(o->pendingTimes().size(), 5);
        const place_confirm::Str names[5] = {place_confirm::Str::Fajr, place_confirm::Str::Dhuhr, place_confirm::Str::Asr, place_confirm::Str::Maghrib, place_confirm::Str::Isha};
        for (int i = 0; i < 5; ++i) {
            QCOMPARE(o->pendingTimes()[i].name, place_confirm::str(names[i]));
            const QString t = o->pendingTimes()[i].time;
            QVERIFY2(t.contains(QChar(0x0660 + 0)) || t.contains(QChar(0x0661)) || t.contains(QChar(0x0662)) || t.contains(QChar(0x0663)), qPrintable(t));
            QVERIFY2(t.endsWith(place_confirm::str(place_confirm::Str::Am)) || t.endsWith(place_confirm::str(place_confirm::Str::Pm)), qPrintable(t));   // the first run's clock is 12 h
            for (const QChar ch : t) QVERIFY2(ch.unicode() < '0' || ch.unicode() > '9', "Latin digits");
        }
        QVERIFY(log.changes.isEmpty());
        o->confirmYes();
        QCOMPARE(log.changes.size(), 1);
        const config::Config& c = f.cfg().config();
        QVERIFY(c.onboardingCompleted);
        QCOMPARE(c.location.name, places[0].nameAr);
        QCOMPARE(c.location.lat, places[0].lat);
        QCOMPARE(*c.locationSource, QStringLiteral("city"));
        QCOMPARE(c.method, method);   // a village of the region keeps the region's method
        QCOMPARE(c.zone, config::buildRegion().zone);
        QVERIFY(!log.changes.last().touches(QStringLiteral("method")));
    }

    void aTypedPointShowsANameNearItAndTheTimesBeforeAnythingIsKept() {
        OnboardingFixture f;
        f.startAll();
        ChangeLog log(f.cfg());
        LocationOverlay* o = f.firstRun();
        o->showCoords();
        o->latEdit()->setText(QStringLiteral("33.3128"));
        o->lngEdit()->setText(QStringLiteral("44.3615"));
        o->submitCoords();
        QCOMPARE(o->stage(), Stage::Confirm);
        QVERIFY(o->pendingIsManual());
        QVERIFY(o->near().has_value());
        QVERIFY(!o->near()->nameAr.isEmpty());
        QVERIFY2(o->near()->distanceKm < 40, "Baghdad's own point is near a city of the table");
        QCOMPARE(o->pendingTimes().size(), 5);
        QVERIFY(log.changes.isEmpty());
        f.key(Qt::Key_Left);                  // «لا»: back to the boxes, still filled in
        f.key(Qt::Key_Return);
        QCOMPARE(o->stage(), Stage::Coords);
        QCOMPARE(parseLatitude(o->latEdit()->text()).value_or(0), 33.3128);
        o->submitCoords();
        o->confirmYes();
        QCOMPARE(log.changes.size(), 1);
        QCOMPARE(*f.cfg().config().locationSource, QStringLiteral("manual"));
    }

    void aPinPastedIntoTheFirstBoxFillsBothAndAShortLinkIsRefusedInPlainArabic() {
        OnboardingFixture f;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        o->showCoords();
        o->latEdit()->setText(QStringLiteral("https://maps.app.goo.gl/AbCdEf123"));
        o->submitCoords();
        QCOMPARE(o->stage(), Stage::Coords);
        // UX-D1: the title AND what to do (open the link in the browser, copy the address), not the title alone
        const errors::ErrorInfo link = errors::describe(std::string("geo.short_link"));
        QCOMPARE(o->error(), link.title + QLatin1Char('\n') + link.hint);
        o->latEdit()->setText(QStringLiteral("geo:33.3128,44.3615?z=15"));
        o->submitCoords();
        QCOMPARE(o->stage(), Stage::Confirm);
        QVERIFY(qAbs(o->pending()->lat - 33.3128) < 1e-6);
        QVERIFY(qAbs(o->pending()->lng - 44.3615) < 1e-6);
        o->confirmNo();
        o->latEdit()->setText(QStringLiteral("https://www.google.com/maps/@33.3128,44.3615,15z"));
        o->lngEdit()->setText(QString());
        o->submitCoords();
        QCOMPARE(o->stage(), Stage::Confirm);
        o->confirmNo();
        o->latEdit()->setText(QStringLiteral("hello"));
        o->submitCoords();
        QCOMPARE(o->error(), str(Str::ErrLat));   // a plain mistyped number keeps the old message
    }

    /// UX-D1: the error under the coordinate boxes is title AND hint, at the three window sizes and the three text sizes: whole (its box is as tall as its lines),
    /// under the boxes, above the buttons and inside the window. What gives way is the explaining line of the card above the boxes, never the error.
    /// One row per text size and window: QtTest stops a function after 300 s, and 27 fixtures (each loads the city file) passed that under ASan (run 50608475670).
    void theGeoErrorAndItsHintFitAtEveryWindowAndTextSize_data() {
        QTest::addColumn<QString>("textSize");
        QTest::addColumn<QSize>("size");
        for (const char* textSize : {"normal", "large", "x-large"}) {
            for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                const QString row = QStringLiteral("%1x%2 %3").arg(QString::number(size.width()), QString::number(size.height()), QLatin1String(textSize));
                QTest::newRow(qPrintable(row)) << QString::fromLatin1(textSize) << size;
            }
        }
    }
    void theGeoErrorAndItsHintFitAtEveryWindowAndTextSize() {
        QFETCH(QString, textSize);
        QFETCH(QSize, size);
        struct Paste {
            const char* code;
            const char* text;
        };
        OnboardingFixture f;
        f.startAll();
        f.win().resize(size);
        f.rt->host().theme.setTextSize(textSize);
        LocationOverlay* o = f.firstRun();
        o->setGeometry(QRect(QPoint(0, 0), size));
        for (const Paste& pasted : {Paste{"geo.short_link", "https://maps.app.goo.gl/AbCdEf123"}, Paste{"geo.short_plus_code", "9H7Q+V3"},
                                    Paste{"geo.out_of_range", "XHQF9H7Q+V3"}}) {
            const QString where = QLatin1String(pasted.code);
            o->showCoords();
            o->latEdit()->setText(QString::fromLatin1(pasted.text));
            o->submitCoords();
            QVERIFY2(o->stage() == Stage::Coords && !o->error().isEmpty(), qPrintable(where + QStringLiteral(": ") + o->error()));
            const errors::ErrorInfo info = errors::describe(std::string(pasted.code));
            QVERIFY2(o->error().contains(info.title) && o->error().contains(info.hint), qPrintable(where + QStringLiteral(": ") + o->error()));
            const QRect msg = o->messageRect();
            QVERIFY2(o->rect().contains(msg), qPrintable(where));
            QVERIFY2(msg.top() > o->coordFieldRect(0).bottom() && msg.top() > o->coordFieldRect(1).bottom(), qPrintable(where + QStringLiteral(": under the boxes")));
            QVERIFY2(msg.bottom() < o->buttonRect(0).top() && msg.bottom() < o->buttonRect(1).top(), qPrintable(where + QStringLiteral(": above the buttons")));
            const theme::Metrics m = f.rt->host().theme.metrics(size);
            const text::LaidText laid = text::layoutText(o->error(), text::uiStyle(static_cast<int>(m.textPx(settings::kit::kNoteText))), msg.width());
            QVERIFY2(msg.height() >= laid.height(), qPrintable(where + QStringLiteral(": the whole error is inside its box")));
            boxesFollowTheLayout(o, where);
        }
        // the typed-number errors take the same path (the longer 1.0.4 hint makes the line above the boxes give way for them too), and typing
        // clears the error and brings the line back: the boxes move with the drawing each time
        o->latEdit()->setText(QStringLiteral("99"));   // still on the coordinates stage after the loop
        o->lngEdit()->setText(QStringLiteral("44.3"));
        o->submitCoords();
        QVERIFY(!o->error().isEmpty());
        boxesFollowTheLayout(o, QStringLiteral("latitude out of range"));
        o->latEdit()->setText(QStringLiteral("32"));
        QVERIFY(o->error().isEmpty());
        boxesFollowTheLayout(o, QStringLiteral("after typing"));
    }

    // Each box sits inside the rectangle the painter draws its frame in (the widgets are placed by layoutWidgets, the frames by computeLayout).
    static void boxesFollowTheLayout(LocationOverlay* o, const QString& where) {
        const QLineEdit* boxes[3] = {o->latEdit(), o->lngEdit(), o->nameEdit()};
        for (int i = 0; i < 3; ++i)
            QVERIFY2(o->coordFieldRect(i).contains(boxes[i]->geometry()),
                     qPrintable(where + QStringLiteral(": box %1 inside its frame").arg(i)));
    }

    // Ruling 199: whatever the profile lists, at 1280x720 the search box and the first row of the village tiles (which holds the profile's
    // default place) are seen without scrolling. A profile without places shows the first row of the city list instead.
    void theSearchBoxAndTheFirstRowOfTilesAreVisibleAt1280x720() {
        OnboardingFixture f;
        f.keepTiles = true;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        QCOMPARE(f.win().size(), QSize(1280, 720));
        QCOMPARE(o->stage(), Stage::Search);
        QVERIFY(o->queryEdit()->isVisible());
        QVERIFY(o->rect().contains(o->queryEdit()->geometry()));
        QVERIFY(o->visibleRows() >= 1);
        QVERIFY(!o->items().isEmpty());
        if (o->tiles()) {
            const config::RegionProfile& r = config::buildRegion();
            const int cols = o->tileColumns();
            QVERIFY(cols >= 2);
            int at = -1;
            for (int i = 0; i < o->items().size(); ++i)
                if (o->items()[i].cityId == r.cityId) { at = i; break; }
            QVERIFY2(at >= 0, "the profile's default place is among the tiles");
            QVERIFY2(at < cols * o->visibleRows(), "the default place is in the rows seen without scrolling");
            QVERIFY2(at < cols, "the default place is in the first row");
        }
    }

    // ---- VIS-2 polish (rulings 203-209) ------------------------------------------------------------------------------------------

    /// «نعم، في الهفوف» over a config that holds another place (an import from the old app, an unfinished run) saves the place that was asked about, and
    /// the card showed its times. Before: the name asked about stood over the stored place's times, and the stored place stayed.
    void yesSavesThePlaceThatWasAskedAboutWhateverWasStored_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<double>("lat");
        QTest::addColumn<double>("lng");
        QTest::addColumn<QString>("zone");
        const config::RegionProfile& r = config::buildRegion();
        QTest::newRow("another country") << QStringLiteral("Medina") << 24.4672 << 39.6111 << QStringLiteral("Africa/Cairo");
        QTest::newRow("the old name of the same point") << QStringLiteral("الأحساء") << r.lat << r.lng << r.zone;
    }
    void yesSavesThePlaceThatWasAskedAboutWhateverWasStored() {
        QFETCH(QString, name);
        QFETCH(double, lat);
        QFETCH(double, lng);
        QFETCH(QString, zone);
        const config::RegionProfile& r = config::buildRegion();
        QStringList right;   // the times a fresh install shows
        {
            OnboardingFixture fresh;
            fresh.keepRegionQuestion = true;
            fresh.startAll();
            for (const place_confirm::TimeCell& cell : fresh.firstRun()->regionCard().times) right << cell.time;
        }
        OnboardingFixture f;
        f.keepRegionQuestion = true;
        f.startAll([&](const QString& dir) {
            config::Config c = config::defaultConfig();
            c.location.name = name;
            c.location.lat = lat;
            c.location.lng = lng;
            c.zone = zone;
            if (lat != r.lat) c.method = QStringLiteral("Egyptian");
            c.locationAccuracyMeters = 25;
            QFile file(dir + QStringLiteral("/config.json"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QJsonDocument(config::configToJson(c)).toJson());
        });
        LocationOverlay* o = f.firstRun();
        QVERIFY(o);
        QCOMPARE(o->stage(), Stage::Region);
        QCOMPARE(f.cfg().config().location.name, name);   // the stored place was read, so the case is real
        QCOMPARE(o->regionCard().name, r.placeNameAr);
        QStringList shown;
        for (const place_confirm::TimeCell& cell : o->regionCard().times) shown << cell.time;
        QCOMPARE(shown, right);
        f.key(Qt::Key_Return);   // «نعم»
        const config::Config& c = f.cfg().config();
        QVERIFY(c.onboardingCompleted);
        QCOMPARE(c.location.name, r.placeNameAr);
        QCOMPARE(c.location.lat, r.lat);
        QCOMPARE(c.location.lng, r.lng);
        QCOMPARE(c.zone, r.zone);
        QCOMPARE(c.method, r.method);
        QVERIFY(!c.locationAccuracyMeters.has_value());
    }

    void theRegionCardHasThePlaceAndTodaysTimesAndNoRawValues() {
        OnboardingFixture f;
        f.keepRegionQuestion = true;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        QCOMPARE(o->stage(), Stage::Region);
        const place_confirm::Card& c = o->regionCard();
        QCOMPARE(c.name, config::buildRegion().placeNameAr);
        QCOMPARE(c.times.size(), 5);            // ruling 209
        QVERIFY(c.coordinates.isEmpty());       // ruling 204: no coordinates, no zone line on a named place
        QVERIFY(c.nearLine.isEmpty());
    }

    void aNamedPlaceCardHasNoCoordinatesAndATypedPointDoes() {
        OnboardingFixture f;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        const int pick = f.cityOtherThanTheRegion(o);
        QVERIFY(pick >= 0);
        o->choose(pick);
        QCOMPARE(o->stage(), Stage::Confirm);
        QVERIFY(o->confirmCard().coordinates.isEmpty());
        QVERIFY(o->confirmCard().nearLine.isEmpty());
        QCOMPARE(o->confirmCard().times.size(), 5);
        o->confirmNo();
        o->showCoords();
        o->latEdit()->setText(QStringLiteral("33.3128"));
        o->lngEdit()->setText(QStringLiteral("44.3615"));
        o->submitCoords();
        QVERIFY(!o->confirmCard().coordinates.isEmpty());
        QVERIFY(!o->confirmCard().nearLine.isEmpty());
    }

    /// The first screen's card, for the region question (with its sentence) and for a typed point: every line inside the card, the card above the
    /// line that says how to answer and above the buttons, at every window and text size.
    void theFirstScreensCardHoldsItsLinesAboveTheButtons() {
        OnboardingFixture f;
        f.keepRegionQuestion = true;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        QVERIFY(o);
        const auto check = [&](const QString& stage) {
            for (const char* textSize : {"normal", "large", "x-large"}) {
                f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
                for (const QSize& size : {QSize(1280, 720), QSize(1024, 768), QSize(1366, 768), QSize(1920, 1080)}) {
                    f.win().resize(size);
                    o->setGeometry(QRect(QPoint(0, 0), size));
                    const place_confirm::CardLayout l = o->cardLayout();
                    const QString at = QStringLiteral("%1 %2x%3 %4: content %5, card %6, hint %7").arg(stage).arg(size.width()).arg(size.height())
                                           .arg(QLatin1String(textSize)).arg(l.contentBottom).arg(l.card.bottom()).arg(o->hintRect().top());
                    QVERIFY2(!l.values.isEmpty() && l.values.bottom() < l.contentBottom, qPrintable(at));
                    QVERIFY2(l.contentBottom <= l.card.bottom() + 1, qPrintable(at));
                    QVERIFY2(l.card.bottom() < o->hintRect().top(), qPrintable(at));
                    QVERIFY2(l.card.bottom() < o->buttonRect(0).top(), qPrintable(at));
                    if (o->stage() == Stage::Region) QVERIFY2(!l.note.isEmpty() && l.note.top() > l.values.bottom(), qPrintable(at));
                }
            }
        };
        check(QStringLiteral("region"));
        o->regionNo();
        OnboardingFixture::toCities(o);
        o->showCoords();
        o->latEdit()->setText(QStringLiteral("33.3128"));
        o->lngEdit()->setText(QStringLiteral("44.3615"));
        o->submitCoords();
        QCOMPARE(o->stage(), Stage::Confirm);
        QVERIFY(!o->confirmCard().nearLine.isEmpty());
        check(QStringLiteral("typed point"));
    }

    void typedCoordinatesAreShownInArabicIndicDigitsAndBothStylesAreAccepted() {
        OnboardingFixture f;
        f.startAll();
        LocationOverlay* o = f.firstRun();
        o->showCoords();
        o->latEdit()->clear();
        o->lngEdit()->clear();
        QTest::keyClicks(o->latEdit(), QStringLiteral("33.3128"));
        QCOMPARE(o->latEdit()->text(), QStringLiteral("٣٣٫٣١٢٨"));
        QTest::keyClicks(o->lngEdit(), QStringLiteral("44.3615"));
        QCOMPARE(o->lngEdit()->text(), QStringLiteral("٤٤٫٣٦١٥"));
        QCOMPARE(*parseLatitude(o->latEdit()->text()), 33.3128);
        o->latEdit()->setText(QStringLiteral("33.3128"));   // set by code in Latin digits: still read
        o->submitCoords();
        QCOMPARE(o->stage(), Stage::Confirm);
        QVERIFY(qAbs(o->pending()->lat - 33.3128) < 1e-9);
        o->confirmNo();
        QVERIFY2(!o->latEdit()->text().contains(QLatin1Char('.')), "the boxes come back showing «٫»");
        // the fields' own text is Arabic-Indic from the start too
        o->confirmNo();
    }

    void manualCoordinatesValidateThenWriteOnce() {
        OnboardingFixture f;
        f.startAll();
        ChangeLog log(f.cfg());
        LocationOverlay* o = f.firstRun();
        o->showCoords();
        QCOMPARE(o->stage(), Stage::Coords);
        o->latEdit()->setText(QStringLiteral("٩١"));
        o->lngEdit()->setText(QStringLiteral("44.3"));
        o->submitCoords();
        QVERIFY(!o->error().isEmpty());
        QVERIFY(log.changes.isEmpty());
        o->latEdit()->setText(QStringLiteral("33٫3128"));
        o->lngEdit()->setText(QStringLiteral("44.3615"));
        o->nameEdit()->setText(QString(config::kMaxLocationName + 5, QLatin1Char('x')));
        o->submitCoords();
        QVERIFY(!o->error().isEmpty());
        QVERIFY(log.changes.isEmpty());
        o->nameEdit()->setText(QString());
        o->submitCoords();
        QCOMPARE(o->stage(), Stage::Confirm);   // ruling 193: the point is shown (with a name near it) before it is kept
        QVERIFY(log.changes.isEmpty());
        o->confirmYes();
        QCOMPARE(log.changes.size(), 1);
        const config::Config& c = f.cfg().config();
        QCOMPARE(c.location.lat, 33.3128);
        QCOMPARE(c.location.name, str(Str::DefaultName));  // never the raw "lat, lng" string, never Latin "Custom"
        QCOMPARE(*c.locationSource, QStringLiteral("manual"));
        QCOMPARE(c.zone, QStringLiteral("Asia/Baghdad"));  // the nearest listed city's zone (Baghdad)
        QVERIFY(c.onboardingCompleted);
    }

    void aRefusedWriteKeepsTheScreenAndShowsAnError() {
        OnboardingFixture f;
        f.startAll([](const QString& dir) {
            QFile file(dir + QStringLiteral("/config.json"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QJsonObject o = config::configToJson(config::defaultConfig());
            o.insert(QStringLiteral("schemaVersion"), 99);  // newer than this build: the store is read-only
            file.write(QJsonDocument(o).toJson());
        });
        QVERIFY(!f.cfg().isWritable());
        QVERIFY2(!f.ov().isOpen(QString::fromLatin1(shell::ids::kOnboarding)), "a store that cannot save does not start the first-run screen");
        auto* o = qobject_cast<LocationOverlay*>(f.ov().open(QString::fromLatin1(shell::ids::kOnboarding)));
        QVERIFY(o);
        f.answerNo(o);
        o->choose(0);
        o->confirmYes();
        QCOMPARE(o->stage(), Stage::Confirm);
        QVERIFY(!o->error().isEmpty());
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kOnboarding)));
        QVERIFY(f.win().toasts()->isShowing());
    }

    // ---- the settings picker -----------------------------------------------------------------------------------------------------

    void pickerFromSettingsWritesTheLocationButNotTheMethodOrTheFlag() {
        OnboardingFixture f;
        f.startAll();
        QVERIFY(f.cfg().update([](config::Config& c) { c.onboardingCompleted = true; c.method = QStringLiteral("Tehran"); }).ok());
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kOnboarding)));  // answered elsewhere: the first-run screen closed itself
        ChangeLog log(f.cfg());
        settings::SettingsOverlay* s = f.openSettings();
        s->setTab(settings::Tab::Location);
        s->activateRow(QStringLiteral("loc.pick"));
        LocationOverlay* p = f.picker();
        QVERIFY(p);
        QCOMPARE(p->mode(), LocationOverlay::Mode::Settings);
        OnboardingFixture::toCities(p);
        p->setQuery(QStringLiteral("الهفوف"));
        p->choose(0);
        p->confirmYes();
        QCOMPARE(log.changes.size(), 1);
        QVERIFY(!log.changes.last().touches(QStringLiteral("method")));
        QVERIFY(!log.changes.last().touches(QStringLiteral("onboardingCompleted")));
        QCOMPARE(f.cfg().config().method, QStringLiteral("Tehran"));
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(ids::kLocationPicker)));
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kSettings)));
        // the screen now shows the new place and no default warning
        bool warns = false;
        for (const settings::Row& r : s->model()->rows(settings::Tab::Location)) warns = warns || r.id == QLatin1String("loc.warning");
        QVERIFY(!warns);
    }

    void pickerEscClosesOnlyThePicker() {
        OnboardingFixture f;
        f.startAll();
        QVERIFY(f.cfg().update([](config::Config& c) { c.onboardingCompleted = true; }).ok());
        settings::SettingsOverlay* s = f.openSettings();
        s->setTab(settings::Tab::Location);
        s->activateRow(QStringLiteral("loc.pick"));
        QVERIFY(f.picker());
        f.picker()->choose(0);
        f.key(Qt::Key_Escape);  // confirm -> search
        QCOMPARE(f.picker()->stage(), Stage::Search);
        f.key(Qt::Key_Escape);  // search -> closed
        QVERIFY(!f.picker());
        // from the list of cities Esc goes back to the villages first (when the build has some), then closes
        f.ov().open(QString::fromLatin1(ids::kLocationPicker));
        QVERIFY(f.picker());
        f.picker()->showOtherCities();
        f.key(Qt::Key_Escape);
        if (f.picker()->hasPlaces()) {
            QVERIFY(f.picker());
            QVERIFY(f.picker()->tiles());
            f.key(Qt::Key_Escape);
        }
        QVERIFY(!f.picker());
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kSettings)));
    }

    void withoutTheCityFileTheCoordinatesPathStillWorks() {
        OnboardingFixture f;
        f.startAll();
        f.oh()->citiesSource = [] { return QByteArray(); };
        f.oh()->unload();
        f.ov().forceClose(QString::fromLatin1(shell::ids::kOnboarding));
        auto* o = qobject_cast<LocationOverlay*>(f.ov().open(QString::fromLatin1(shell::ids::kOnboarding)));
        QVERIFY(o);
        f.answerNo(o);
        f.toCities(o);
        QVERIFY(!o->citiesAvailable());
        QVERIFY(o->items().isEmpty());
        o->showCoords();
        o->latEdit()->setText(QStringLiteral("30"));
        o->lngEdit()->setText(QStringLiteral("40"));
        o->submitCoords();
        QCOMPARE(o->stage(), Stage::Confirm);
        o->confirmYes();
        QVERIFY(f.cfg().config().onboardingCompleted);
        QCOMPARE(f.cfg().config().zone, config::defaultConfig().zone);  // no list: the zone is left alone
    }

    /// Ruling 701: the Enter that answers "no" to the region question does not go on to choose a village and confirm it.
    /// Before the change: the repeats, which land in the search field, do, and a place nobody chose is saved.
    void aHeldEnterAnswersOneQuestion() {
        for (const int key : {int(Qt::Key_Return), int(Qt::Key_Space)}) {
            OnboardingFixture f;
            f.keepRegionQuestion = true;
            f.startAll();
            ChangeLog log(f.cfg());
            LocationOverlay* o = f.firstRun();
            QVERIFY(o);
            f.key(Qt::Key_Left);    // onto «لا»
            QCOMPARE(o->button(), 1);
            f.hold(key);
            QVERIFY(f.firstRun());
            QCOMPARE(o->stage(), Stage::Search);
            QVERIFY(log.changes.isEmpty());
            QVERIFY(!f.cfg().config().onboardingCompleted);
        }
    }
};

QTEST_MAIN(TestOnboardingUi)
#include "test_onboarding_ui.moc"
