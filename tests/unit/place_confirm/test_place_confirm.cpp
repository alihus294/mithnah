// The shared place confirmation (rulings 193, 200, 201): strings, the card (name, country, coordinates, zone, «قرب», five times) and, above all,
// the rule of a phone's proposal: the focus starts on «لا», so an Enter (or Space) nobody meant never applies a place.
#include <QFile>
#include <QSignalSpy>
#include <QTest>

#include "fonts/font_set.h"
#include "geo/city_index.h"
#include "place_confirm/confirm_overlay.h"
#include "place_confirm/place_card.h"
#include "place_confirm/strings_ar.h"
#include "settings/click_guard.h"
#include "settings/kit.h"
#include "prayer/regions.h"
#include "shell_fixture.h"
#include "text/text_layout.h"

using namespace mithnah;
using namespace mithnah::place_confirm;

namespace {

QByteArray contentFile(const char* rel) {
    QFile f(QStringLiteral(MITHNAH_CONTENT_DIR "/") + QString::fromLatin1(rel));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

Card najafCard() {
    Card c;
    c.name = QStringLiteral("النجف الأشرف");
    c.times = {{QStringLiteral("الفجر"), QStringLiteral("٠٤:٥٠ ص")}, {QStringLiteral("الشروق"), QStringLiteral("٠٦:١٠ ص")},
               {QStringLiteral("الظهر"), QStringLiteral("١١:٥٠ ص")}, {QStringLiteral("المغرب"), QStringLiteral("٠٥:٥٢ م")}};
    return c;
}

}  // namespace

class TestPlaceConfirm : public QObject {
    Q_OBJECT
private slots:
    /// Ruling 203: the times are at least 28 px at 720p (the names too are large and in the normal text colour).
    void theTimesAreAtLeast28PixelsAt720p() {
        testutil::ShellFixture f;
        f.start();
        const settings::kit::Look look(&f.rt->host().theme, QSize(1280, 720));
        QVERIFY2(look.textPx(kTimeValueDesignPx) >= 28, qPrintable(QString::number(look.textPx(kTimeValueDesignPx))));
        QVERIFY(look.textPx(kTimeNameDesignPx) >= 24);
    }

    void initTestCase() {
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
        qputenv("MITHNAH_CONTENT_DIR", MITHNAH_CONTENT_DIR);
    }

    /// Row 74: the names of the card's four times, written out here (never read from the shared table).
    void thePrayerNamesAreTheseWords() {
        QCOMPARE(str(Str::Fajr), QStringLiteral("الفجر"));
        QCOMPARE(str(Str::Dhuhr), QStringLiteral("الظهر"));
        QCOMPARE(str(Str::Sunrise), QStringLiteral("الشروق"));
        QCOMPARE(str(Str::Maghrib), QStringLiteral("المغرب"));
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
            QVERIFY2(t.stats().families == QSet<QString>{QString::fromLatin1(theme::kUiFamily)}, qPrintable(s));
        }
    }

    void theCardHasTheNearLineOnlyForAPointAndFourTimesInArabicDigits() {
        const auto cities = geo::CityIndex::fromJson(contentFile("data/cities.json"));
        QVERIFY(cities.ok());
        auto regions = prayer::RegionTable::fromJson(contentFile("data/regions.json"));
        QVERIFY(regions.ok());
        Sources src;
        src.cities = &cities.value();
        src.regions = &regions.value();
        config::Config cfg = config::defaultConfig();
        cfg.clockFormat = QStringLiteral("12");
        PointInput in;
        in.name = QStringLiteral("موقع مخصص");
        in.lat = 33.3128;
        in.lng = 44.3615;
        in.zone = QStringLiteral("Asia/Baghdad");
        in.showNear = true;
        in.regionalMethod = true;
        const Card withNear = buildCard(in, src, cfg, common::UtcMs{1760000000000LL}, time::TimeTrust::Trusted);
        QVERIFY(withNear.near.has_value());
        QVERIFY(withNear.nearLine.startsWith(QStringLiteral("قرب: ")));
        QVERIFY(withNear.nearLine.endsWith(QStringLiteral(" كم")));
        QCOMPARE(withNear.times.size(), 4);
        const Str names[] = {Str::Fajr, Str::Sunrise, Str::Dhuhr, Str::Maghrib};   // finding 9: the wall's own, in the day's order; neither asr nor isha
        for (int i = 0; i < 4; ++i) QCOMPARE(withNear.times[i].name, str(names[i]));
        for (const TimeCell& t : withNear.times) {
            QVERIFY(!t.name.isEmpty());
            for (const QChar ch : t.time) QVERIFY2(ch.unicode() < '0' || ch.unicode() > '9', "Latin digits");
        }
        QVERIFY2(!withNear.coordinates.isEmpty(), "a typed point shows its coordinates (ruling 204)");
        for (const QChar ch : withNear.coordinates) QVERIFY2(ch.unicode() < '0' || ch.unicode() > '9', "Latin digits");
        in.showNear = false;
        const Card named = buildCard(in, src, cfg, common::UtcMs{1760000000000LL}, time::TimeTrust::Trusted);
        QVERIFY(named.nearLine.isEmpty());
        QVERIFY(!named.near.has_value());
        QVERIFY2(named.coordinates.isEmpty(), "a named place shows its name only");
        QCOMPARE(named.times.size(), 4);
        for (const TimeCell& t : named.times) QVERIFY(!t.time.isEmpty());
        // a time in doubt, or another zone, leaves the times; a clock that is not set leaves none, and says why (COH-W2, ruling 624)
        for (const time::TimeTrust t : {time::TimeTrust::Doubt, time::TimeTrust::Zone}) {
            const Card c = buildCard(in, src, cfg, common::UtcMs{1760000000000LL}, t);
            QCOMPARE(c.times.size(), 4);
            QVERIFY(!c.clockUnset);
        }
        in.showNear = true;
        const Card unset = buildCard(in, src, cfg, common::UtcMs{1230768000000LL}, time::TimeTrust::Unset);
        QVERIFY(unset.clockUnset);
        QVERIFY(unset.times.isEmpty());
        QCOMPARE(unset.name, withNear.name);               // the place is still told, so it can be chosen
        QCOMPARE(unset.nearLine, withNear.nearLine);
        QCOMPARE(unset.coordinates, withNear.coordinates);
        QCOMPARE(kmText(1.8), QStringLiteral("١٫٨"));
        QCOMPARE(kmText(32.4), QStringLiteral("٣٢"));
    }

    /// The card is as high as its content and no line of it runs over its edge or under the buttons: coordinates, the near line and the times.
    void theCardHoldsAllItsLinesAboveTheButtons() {
        testutil::ShellFixture f;
        f.start();
        Card card = najafCard();
        card.coordinates = QStringLiteral("العرض ٣٢٫٠٢٥٦، الطول ٤٤٫٣٢٦٩");
        card.nearLine = QStringLiteral("قرب: النجف الأشرف، ١٫٨ كم");
        auto* o = new ConfirmOverlay(f.rt->host(), card, DefaultFocus::No);
        QVERIFY(f.ov().open(o));
        for (const char* textSize : {"normal", "large", "x-large"}) {
            f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
            for (const QSize& size : {QSize(1280, 720), QSize(1024, 768), QSize(1366, 768), QSize(1920, 1080)}) {
                f.win().resize(size);
                o->setGeometry(QRect(QPoint(0, 0), size));
                const CardLayout l = o->cardLayout();
                const QString at = QStringLiteral("%1x%2 %3: content %4, card %5, button %6").arg(size.width()).arg(size.height()).arg(QLatin1String(textSize))
                                       .arg(l.contentBottom).arg(l.card.bottom()).arg(o->buttonRect(0).top());
                QVERIFY2(!l.values.isEmpty() && l.contentBottom == l.values.bottom() + 1, qPrintable(at));
                QVERIFY2(l.contentBottom <= l.card.bottom() + 1, qPrintable(at));
                QVERIFY2(l.card.bottom() < o->buttonRect(0).top() && l.card.bottom() < o->buttonRect(1).top(), qPrintable(at));
                QVERIFY2(l.name.bottom() < l.coords.top() && l.coords.bottom() < l.nearLine.top() && l.nearLine.bottom() < l.heading.top()
                             && l.heading.bottom() < l.names.top() && l.names.bottom() < l.values.top(), qPrintable(at));
                const settings::kit::Look look(&f.rt->host().theme, size);
                QVERIFY2(look.textPx(kTimeValueDesignPx * l.timeScale) >= std::min(28, look.textPx(kTimeValueDesignPx)), qPrintable(at));
            }
        }
    }

    /// A card a little higher than its room gives up only as much spacing as it must, and with room to spare nothing is closer than normal. The name
    /// keeps its margin under the card's edge in every form.
    void theCardTakesTheLoosestSpacingThatFits() {
        testutil::ShellFixture f;
        f.start();
        Card card = najafCard();
        card.coordinates = QStringLiteral("العرض ٣٢٫٠٢٥٦، الطول ٤٤٫٣٢٦٩");
        card.nearLine = QStringLiteral("قرب: النجف الأشرف، ١٫٨ كم");
        const settings::kit::Look look(&f.rt->host().theme, QSize(1280, 720));
        QRect room(140, 132, 1000, 2000);
        const CardLayout normal = layoutCard(look, room, card);
        QCOMPARE(normal.spacing, 1.0);
        room.setHeight(normal.card.height());
        QCOMPARE(layoutCard(look, room, card).spacing, 1.0);
        for (const int less : {1, 20, 60}) {
            room.setHeight(normal.card.height() - less);
            const CardLayout l = layoutCard(look, room, card);
            const QString at = QStringLiteral("%1 less: spacing %2, room %3, card %4").arg(less).arg(l.spacing).arg(room.height()).arg(l.card.height());
            QVERIFY2(l.spacing > 0.0 && l.spacing < 1.0 && l.lineScale == 1.0, qPrintable(at));
            QVERIFY2(l.card.height() <= room.height() && room.height() - l.card.height() <= 8, qPrintable(at));
            QVERIFY2(l.name.top() - l.card.top() >= look.px(14), qPrintable(at));
        }
        room.setHeight(normal.card.height() / 2);
        const CardLayout closest = layoutCard(look, room, card);
        QCOMPARE(closest.spacing, 0.0);
        QVERIFY(closest.name.top() - closest.card.top() >= look.px(14));
    }

    void theSecondClickOfADoubleClickThatBeganTooSoonIsNoAnswer() {   // ruling 890
        std::int64_t now = 50000;
        struct Restore { ~Restore() { settings::guard::setClock(nullptr); } } restore;   // also when a check fails
        settings::guard::setClock([&now] { return now; });
        {
            testutil::ShellFixture f;
            f.start();
            auto* o = new ConfirmOverlay(f.rt->host(), najafCard(), DefaultFocus::No);
            QSignalSpy yes(o, &ConfirmOverlay::accepted);
            QVERIFY(f.ov().open(o));
            const QPoint at = o->buttonRect(0).center();
            now += ConfirmOverlay::kClickGuardMs - 100;
            QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, at);
            now += 200;
            QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, at);
            QCOMPARE(yes.count(), 0);
            now += ConfirmOverlay::kClickGuardMs;   // a whole second without a click
            QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, at);
            QCOMPARE(yes.count(), 1);
        }
    }

    void aCardWithNoNameIsPaintedAndAnswersAsAnyOther() {   // it threw while painting (run 51493992378), which ends the program
        testutil::ShellFixture f;
        f.start();
        for (const QString& name : {QString(), QStringLiteral(" ")}) {
            Card card;
            card.name = name;
            auto* o = new ConfirmOverlay(f.rt->host(), card, DefaultFocus::No);
            QSignalSpy no(o, &ConfirmOverlay::declined);
            QVERIFY(f.ov().open(o));
            QVERIFY(!o->grab().isNull());
            QVERIFY(o->cardLayout().card.isValid());
            f.key(Qt::Key_Escape);
            QCOMPARE(no.count(), 1);
        }
    }

    void aPhonesProposalStartsOnNoSoEnterDeclines() {
        testutil::ShellFixture f;
        f.start();
        auto* o = new ConfirmOverlay(f.rt->host(), najafCard(), DefaultFocus::No);
        QSignalSpy yes(o, &ConfirmOverlay::accepted), no(o, &ConfirmOverlay::declined);
        QVERIFY(f.ov().open(o));
        QCOMPARE(o->button(), 1);
        f.key(Qt::Key_Return);
        QCOMPARE(yes.count(), 0);   // Enter never applies a place a phone proposed
        QCOMPARE(no.count(), 1);
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(ids::kPlaceConfirm)));
    }

    void spaceAndAHeldEnterDoNotApplyEitherAndYesTakesADeliberateSwitch() {
        testutil::ShellFixture f;
        f.start();
        auto* o = new ConfirmOverlay(f.rt->host(), najafCard(), DefaultFocus::No);
        QSignalSpy yes(o, &ConfirmOverlay::accepted), no(o, &ConfirmOverlay::declined);
        QVERIFY(f.ov().open(o));
        f.key(Qt::Key_Left);                 // a deliberate move to «نعم»
        QCOMPARE(o->button(), 0);
        f.key(Qt::Key_Right);                // and back: the focus is only ever where the person put it
        QCOMPARE(o->button(), 1);
        f.key(Qt::Key_Space);
        QCOMPARE(yes.count(), 0);
        QCOMPARE(no.count(), 1);
        auto* o2 = new ConfirmOverlay(f.rt->host(), najafCard(), DefaultFocus::No);
        QSignalSpy yes2(o2, &ConfirmOverlay::accepted), no2(o2, &ConfirmOverlay::declined);
        QVERIFY(f.ov().open(o2));
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Return);
        QCOMPARE(yes2.count(), 1);
        QCOMPARE(no2.count(), 0);
    }

    void aPlaceChosenAtTheWallStartsOnYesAndEscAndAReplacementBehave() {
        testutil::ShellFixture f;
        f.start();
        auto* o = new ConfirmOverlay(f.rt->host(), najafCard(), DefaultFocus::Yes);
        QSignalSpy yes(o, &ConfirmOverlay::accepted), no(o, &ConfirmOverlay::declined);
        QVERIFY(f.ov().open(o));
        QCOMPARE(o->button(), 0);
        o->setCard(najafCard(), DefaultFocus::No);   // a newer proposal replaces the card and goes back to the safe default
        QCOMPARE(o->button(), 1);
        f.key(Qt::Key_Escape);                       // Esc says «لا»
        QCOMPARE(no.count(), 1);
        QCOMPARE(yes.count(), 0);
        auto* o2 = new ConfirmOverlay(f.rt->host(), najafCard(), DefaultFocus::Yes);
        QSignalSpy yes2(o2, &ConfirmOverlay::accepted), no2(o2, &ConfirmOverlay::declined);
        QVERIFY(f.ov().open(o2));
        f.key(Qt::Key_Return);
        QCOMPARE(yes2.count(), 1);
        // closed by its owner (expired, replaced): resolve() first, and no «لا» is reported
        auto* o3 = new ConfirmOverlay(f.rt->host(), najafCard(), DefaultFocus::No);
        QSignalSpy no3(o3, &ConfirmOverlay::declined);
        QVERIFY(f.ov().open(o3));
        o3->resolve();
        f.ov().forceClose(QString::fromLatin1(ids::kPlaceConfirm));
        QCOMPARE(no3.count(), 0);
        QCOMPARE(o3->idleCloseAfterMs(), 0);
    }

    void aClickOnYesRightAfterACardAppearsOrIsReplacedIsIgnored() {
        testutil::ShellFixture f;
        f.start();
        auto* o = new ConfirmOverlay(f.rt->host(), najafCard(), DefaultFocus::Yes);
        QSignalSpy yes(o, &ConfirmOverlay::accepted), no(o, &ConfirmOverlay::declined);
        QVERIFY(f.ov().open(o));
        const QPoint yesButton(o->width() * 3 / 4, o->height() - 50);   // the right button: «نعم»
        const QPoint noButton(o->width() / 4, o->height() - 50);
        QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, yesButton);
        QCOMPARE(yes.count(), 0);                                       // just shown: ignored
        QTest::qWait(ConfirmOverlay::kClickGuardMs + 150);
        o->setCard(najafCard(), DefaultFocus::Yes);                     // a newer proposal replaces the card ...
        QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, yesButton);  // ... and a tap meant for the old one lands on it
        QCOMPARE(yes.count(), 0);
        QCOMPARE(o->decided(), false);
        QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, noButton);   // «لا» is never delayed
        QCOMPARE(no.count(), 1);
        auto* o2 = new ConfirmOverlay(f.rt->host(), najafCard(), DefaultFocus::Yes);
        QSignalSpy yes2(o2, &ConfirmOverlay::accepted);
        QVERIFY(f.ov().open(o2));
        QTest::qWait(ConfirmOverlay::kClickGuardMs + 150);
        QTest::mouseClick(o2, Qt::LeftButton, Qt::NoModifier, yesButton);   // a deliberate click after the guard works
        QCOMPARE(yes2.count(), 1);
    }
};

QTEST_MAIN(TestPlaceConfirm)
#include "test_place_confirm.moc"
