// Screenshot goldens of the first-run screen: search, results, confirm, coordinates, skip confirmation.
#include <QTest>

#include "fonts/font_set.h"
#include "golden_compare.h"
#include "onboarding/feature.h"
#include "onboarding/location_overlay.h"
#include "settings_fixture.h"

using namespace mithnah;
using namespace mithnah::onboarding;
using testutil::SettingsFixture;
using Stage = LocationOverlay::Stage;

#define SHOT(o, name) MITHNAH_VERIFY_GOLDEN((o)->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), name)

class TestOnboardingGolden : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        MITHNAH_SKIP_GOLDEN_ON_WINDOWS();
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
        qputenv("MITHNAH_CONTENT_DIR", MITHNAH_CONTENT_DIR);
    }

    void firstRunStages() {
        SettingsFixture f;
        f.start({{"onboarding", &mithnah::app::registerFeature_onboarding}, {"settings", &mithnah::app::registerFeature_settings}});
        auto* o = qobject_cast<LocationOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kOnboarding)));
        QVERIFY(o);
        o->setFocus(Qt::OtherFocusReason);
        QCoreApplication::processEvents();
        QCOMPARE(o->stage(), Stage::Region);   // the first thing a new mosque is asked (ruling 174)
        SHOT(o, "onboarding-region");
        o->regionNo();
        QCoreApplication::processEvents();
        if (o->tiles()) {
            SHOT(o, "onboarding-places");   // the build's villages, ruling 191
            o->showOtherCities();
            QCoreApplication::processEvents();
        }
        SHOT(o, "onboarding-search-empty");
        o->setQuery(QStringLiteral("najaf"));
        QCoreApplication::processEvents();
        SHOT(o, "onboarding-search-results");
        o->choose(0);
        QCOMPARE(o->stage(), Stage::Confirm);
        QCoreApplication::processEvents();
        SHOT(o, "onboarding-confirm");
        o->confirmNo();
        if (o->hasPlaces()) {
            o->showPlaces();
            o->choose(0);
            QCoreApplication::processEvents();
            SHOT(o, "onboarding-confirm-place");   // a village: the place and today's five times
            o->confirmNo();
        }
        o->showCoords();
        QCoreApplication::processEvents();
        SHOT(o, "onboarding-coords");
        o->latEdit()->setText(QStringLiteral("32.0256"));
        o->lngEdit()->setText(QStringLiteral("44.3269"));
        o->submitCoords();
        QCOMPARE(o->stage(), Stage::Confirm);
        QCoreApplication::processEvents();
        SHOT(o, "onboarding-confirm-manual");   // a typed point: «قرب: …» and the times
        o->confirmNo();
        o->latEdit()->setText(QStringLiteral("99"));
        o->lngEdit()->setText(QStringLiteral("44.3"));
        o->submitCoords();
        QCoreApplication::processEvents();
        SHOT(o, "onboarding-coords-error");
        o->back();
        o->askSkip();
        QCoreApplication::processEvents();
        SHOT(o, "onboarding-skip-confirm");
    }

    // UX-D1: a pasted short link, refused with its title and hint under the boxes (the line above the boxes gives way where there is no room), at the three sizes.
    void geoLinkError() {
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
            SettingsFixture f;
            f.start({{"onboarding", &mithnah::app::registerFeature_onboarding}, {"settings", &mithnah::app::registerFeature_settings}});
            f.win().resize(size);
            auto* o = qobject_cast<LocationOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kOnboarding)));
            QVERIFY(o);
            o->setFocus(Qt::OtherFocusReason);
            QCOMPARE(o->stage(), Stage::Region);
            o->regionNo();
            if (o->tiles()) o->showOtherCities();
            o->showCoords();
            o->latEdit()->setText(QStringLiteral("https://maps.app.goo.gl/AbCdEf123"));
            o->submitCoords();
            QCOMPARE(o->stage(), Stage::Coords);
            QVERIFY(!o->error().isEmpty());
            QCoreApplication::processEvents();
            const QString why = testutil::compareGolden(o->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR),
                                                        QStringLiteral("onboarding-coords-geo-error-%1x%2").arg(size.width()).arg(size.height()));
            QVERIFY2(why.isEmpty(), qPrintable(why));
        }
    }
};

QTEST_MAIN(TestOnboardingGolden)
#include "test_onboarding_golden.moc"
