// Screenshot goldens of the pairing screen: PIN gate, QR on a LAN, hotspot guidance, a stopped server.
#include <QTest>

#include "fonts/font_set.h"
#include "golden_compare.h"
#include "pairing/backend.h"
#include "pairing/feature.h"
#include "pairing/pairing_overlay.h"
#include "settings_fixture.h"

using namespace mithnah;
using namespace mithnah::pairing;
using testutil::SettingsFixture;

#define SHOT(o, name) MITHNAH_VERIFY_GOLDEN((o)->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), name)

namespace {
class FakeBackend : public PairingBackend {
public:
    PairingState state() const override { return st; }
    common::Status open() override { st.open = true; return common::Status(); }
    void close() override { st.open = false; }
    void openHotspotSettings() override {}
    PairingState st;
};
}  // namespace

class TestPairingGolden : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        MITHNAH_SKIP_GOLDEN_ON_WINDOWS();
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
    }

    void screens() {
        SettingsFixture f;
        FakeBackend b;
        f.start({{"pairing", &mithnah::app::registerFeature_pairing}, {"settings", &mithnah::app::registerFeature_settings}});
        f.win().findChild<PairingHub*>()->setBackend(&b);
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        auto open = [&] { return qobject_cast<PairingOverlay*>(f.ov().open(QString::fromLatin1(shell::ids::kPairing))); };
        PairingOverlay* o = open();
        QVERIFY(o);
        QCoreApplication::processEvents();
        SHOT(o, "pairing-gate");
        o->submitGatePin(QStringLiteral("2468"));
        QTRY_VERIFY_WITH_TIMEOUT(!o->isLocked(), 20000);   // the check runs on a worker thread
        b.st.network = PairingState::Network::Lan;
        b.st.open = true;
        b.st.pairingUrl = QStringLiteral("http://192.168.1.20:3100/#p=AbCdEfGhIjKlMnOpQrStUvWxYz0123456789_-aBcDe");
        b.st.addresses = QStringList{QStringLiteral("http://192.168.1.20:3100")};
        b.st.code = QStringLiteral("482937");
        b.st.attemptsLeft = 5;
        emit b.changed();
        QCoreApplication::processEvents();
        f.win().repaint();
        SHOT(o, "pairing-lan-qr");
        f.win().findChild<PairingHub*>()->setFirewallStatus(FirewallStatus::Blocked);
        QCoreApplication::processEvents();
        SHOT(o, "pairing-lan-firewall");
        f.win().findChild<PairingHub*>()->setFirewallStatus(FirewallStatus::Unknown);
        QCoreApplication::processEvents();
        b.st.network = PairingState::Network::Offline;
        b.st.pairingUrl.clear();
        b.st.addresses.clear();
        emit b.changed();
        QCoreApplication::processEvents();
        SHOT(o, "pairing-no-network-hotspot");
        b.st.network = PairingState::Network::Stopped;
        emit b.changed();
        QCoreApplication::processEvents();
        SHOT(o, "pairing-server-stopped");
    }
};

QTEST_MAIN(TestPairingGolden)
#include "test_pairing_golden.moc"
