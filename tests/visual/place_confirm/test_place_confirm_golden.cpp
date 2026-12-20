// Screenshot goldens of the shared confirmation: focus on «نعم» (a place chosen at the wall) and on «لا» (a place a phone proposed, ruling 166).
#include <QTest>

#include "fonts/font_set.h"
#include "golden_compare.h"
#include "place_confirm/confirm_overlay.h"
#include "shell_fixture.h"

using namespace mithnah;
using namespace mithnah::place_confirm;

#define SHOT(o, name) MITHNAH_VERIFY_GOLDEN((o)->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), name)

class TestPlaceConfirmGolden : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        MITHNAH_SKIP_GOLDEN_ON_WINDOWS();
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
    }

    void bothFocuses() {
        testutil::ShellFixture f;
        f.start();
        Card c;
        c.name = QStringLiteral("النجف الأشرف");
        c.times = {{QStringLiteral("الفجر"), QStringLiteral("٠٤:٥٠ ص")}, {QStringLiteral("الظهر"), QStringLiteral("١١:٥٠ ص")},
                   {QStringLiteral("العصر"), QStringLiteral("٠٣:٠٨ م")}, {QStringLiteral("المغرب"), QStringLiteral("٠٥:٥٢ م")},
                   {QStringLiteral("العشاء"), QStringLiteral("٠٦:٤٠ م")}};
        auto* o = new ConfirmOverlay(f.rt->host(), c, DefaultFocus::Yes);
        QVERIFY(f.ov().open(o));
        QCoreApplication::processEvents();
        SHOT(o, "place-confirm-yes");
        o->setCard(c, DefaultFocus::No);
        QCoreApplication::processEvents();
        SHOT(o, "place-confirm-no");
    }

    /// Ruling 628: the clock is not set, so the card has the sentence and no times. At 720p only.
    void theClockIsNotSet() {
        testutil::ShellFixture f;
        f.start();
        Card c;
        c.name = QStringLiteral("النجف الأشرف");
        c.clockUnset = true;
        auto* o = new ConfirmOverlay(f.rt->host(), c, DefaultFocus::No);
        QVERIFY(f.ov().open(o));
        QCoreApplication::processEvents();
        SHOT(o, "place-confirm-clock-unset");
    }
};

QTEST_MAIN(TestPlaceConfirmGolden)
#include "test_place_confirm_golden.moc"
