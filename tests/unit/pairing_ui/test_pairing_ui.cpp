// Work order 4-4, pairing: the QR code (finder patterns, quiet zone, crisp pixels, capacity), the PIN gate in front of the secrets, the
// hotspot / stopped states, and that no secret reaches disk.
#include <QDirIterator>
#include <QImage>
#include <QPainter>
#include <QSignalSpy>
#include <QThreadPool>
#include <QTest>

#include "fonts/font_set.h"
#include "pairing/backend.h"
#include "pairing/feature.h"
#include "pairing/pairing_overlay.h"
#include "pairing/qr_code.h"
#include "pairing/strings_ar.h"
#include "security/rate_limit.h"
#include "settings/pin_entry_panel.h"
#include "settings_fixture.h"
#include "shell/strings_ar.h"
#include "text/arabic_digits.h"
#include "text/text_layout.h"

using namespace mithnah;
using namespace mithnah::pairing;
using testutil::SettingsFixture;

namespace {

const char kToken[] = "AbCdEfGhIjKlMnOpQrStUvWxYz0123456789_-aBcDe";  // 43 characters like a real token (not a real secret)

class FakeBackend : public PairingBackend {
public:
    PairingState state() const override { return st; }
    common::Status open() override {
        ++opens;
        if (!openResult.ok()) return openResult;
        st.open = true;
        return common::Status();
    }
    void close() override {
        ++closes;
        st.open = false;
    }
    void openHotspotSettings() override { ++hotspot; }
    void setState(const PairingState& s) {
        st = s;
        emit changed();
    }
    PairingState st;
    common::Status openResult;
    int opens = 0, closes = 0, hotspot = 0;
};

PairingState lanState() {
    PairingState s;
    s.network = PairingState::Network::Lan;
    s.open = true;
    s.pairingUrl = QStringLiteral("http://192.168.1.20:3100/#p=") + QString::fromLatin1(kToken);
    s.addresses = QStringList{QStringLiteral("http://192.168.1.20:3100")};
    s.code = QStringLiteral("482937");
    s.attemptsLeft = 5;
    return s;
}

struct PairingFixture : SettingsFixture {
    FakeBackend backend;
    void startPairing() {
        start({{"pairing", &mithnah::app::registerFeature_pairing}, {"settings", &mithnah::app::registerFeature_settings}});
        hub = win().findChild<settings::SettingsHub*>();
        ph = win().findChild<PairingHub*>();
        ph->setBackend(&backend);
    }
    PairingOverlay* openPairing() { return qobject_cast<PairingOverlay*>(ov().open(QString::fromLatin1(shell::ids::kPairing))); }
    PairingHub* ph = nullptr;
};

/// A panel of the same exclusive group that refuses to close (a settings screen with unsaved work, say): pairing must then not open.
class StubbornPanel : public shell::Overlay {
public:
    explicit StubbornPanel(QWidget* parent) : shell::Overlay(QStringLiteral("stubborn"), shell::level::kSettings, parent) {}
    QString exclusiveGroup() const override { return QStringLiteral("panel"); }
    bool requestClose() override { return false; }
};

bool anyFileContains(const QString& dir, const QByteArray& needle) {
    QDirIterator it(dir, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile f(it.next());
        if (f.open(QIODevice::ReadOnly) && f.readAll().contains(needle)) return true;
    }
    return false;
}

}  // namespace

class TestPairingUi : public QObject {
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
        QStringList all = allStrings();
        all << text::toArabicIndic(QStringLiteral("482 937")) << text::ltrIsolate(QStringLiteral("192.168.1.20:3100"));
        for (const QString& s : all) {
            const text::LaidText t = text::layoutText(s, text::uiStyle(40), 4000);
            QVERIFY2(t.stats().missing == 0, qPrintable(s));
            QVERIFY2(t.stats().families == QSet<QString>{QString::fromLatin1(theme::kUiFamily)}, qPrintable(s));
        }
    }

    // ---- the QR code ------------------------------------------------------------------------------------------------------------------

    void qrHasTheThreeFinderPatternsAndTimingLines() {
        const auto q = QrCode::encode(lanState().pairingUrl);
        QVERIFY(q);
        const int n = q->size();
        QCOMPARE((n - 17) % 4, 0);
        QVERIFY2(q->version() >= 3 && q->version() <= 8, "a LAN URL with a 43 character token is a small code");
        auto finder = [&](int ox, int oy) {
            for (int d = 0; d < 7; ++d) {  // outer ring dark
                if (!q->dark(ox + d, oy) || !q->dark(ox + d, oy + 6) || !q->dark(ox, oy + d) || !q->dark(ox + 6, oy + d)) return false;
            }
            for (int d = 1; d < 6; ++d) {  // inner ring light
                if (q->dark(ox + d, oy + 1) || q->dark(ox + d, oy + 5) || q->dark(ox + 1, oy + d) || q->dark(ox + 5, oy + d)) return false;
            }
            return q->dark(ox + 3, oy + 3) && q->dark(ox + 2, oy + 2) && q->dark(ox + 4, oy + 4);
        };
        QVERIFY(finder(0, 0));
        QVERIFY(finder(n - 7, 0));
        QVERIFY(finder(0, n - 7));
        // timing pattern alternates on row 6 and column 6 between the finders
        for (int i = 8; i < n - 8; ++i) {
            QCOMPARE(q->dark(i, 6), i % 2 == 0);
            QCOMPARE(q->dark(6, i), i % 2 == 0);
        }
        QVERIFY(!q->dark(-1, 0) && !q->dark(0, n));
    }

    void qrIsDeterministicAndDependsOnTheText() {
        const auto a = QrCode::encode(QStringLiteral("http://10.0.0.5:3100/#p=aaaa"));
        const auto b = QrCode::encode(QStringLiteral("http://10.0.0.5:3100/#p=aaaa"));
        const auto c = QrCode::encode(QStringLiteral("http://10.0.0.5:3100/#p=aaab"));
        QVERIFY(a && b && c);
        bool same = a->size() == b->size(), differs = false;
        for (int y = 0; y < a->size() && same; ++y)
            for (int x = 0; x < a->size(); ++x) same = same && a->dark(x, y) == b->dark(x, y);
        QVERIFY(same);
        for (int y = 0; y < std::min(a->size(), c->size()); ++y)
            for (int x = 0; x < std::min(a->size(), c->size()); ++x) differs = differs || a->dark(x, y) != c->dark(x, y);
        QVERIFY(differs);
    }

    void qrRefusesEmptyAndTooLongText() {
        QVERIFY(!QrCode::encode(QString()));
        QVERIFY(!QrCode::encode(QString(8000, QLatin1Char('x'))));
        QVERIFY(QrCode::encode(QString(1000, QLatin1Char('x'))));
    }

    void qrIsDrawnDarkOnWhiteWithQuietZoneAndCrispPixels() {
        const auto q = QrCode::encode(lanState().pairingUrl);
        QVERIFY(q);
        const int ms = q->moduleSizeFor(600);
        QVERIFY(ms >= 3);
        QCOMPARE(q->moduleSizeFor(10), 1);  // never below one pixel
        const int side = q->pixelSide(ms);
        QVERIFY(side <= 600);
        QImage img(side + 20, side + 20, QImage::Format_RGB32);
        img.fill(QColor(0x10, 0x30, 0x20));  // a dark theme background around the card
        QPainter p(&img);
        const QRect r = q->paint(&p, QPoint(10, 10), ms);
        p.end();
        QCOMPARE(r, QRect(10, 10, side, side));
        // the card (quiet zone) is white all the way around the modules
        for (int i = 0; i < QrCode::kQuietModules * ms; ++i) {
            QCOMPARE(img.pixelColor(10 + i, 10 + side / 2), QColor(Qt::white));
            QCOMPARE(img.pixelColor(10 + side / 2, 10 + i), QColor(Qt::white));
            QCOMPARE(img.pixelColor(10 + side - 1 - i, 10 + side / 2), QColor(Qt::white));
        }
        // the first module (top-left finder corner) is black, one pixel inside it too
        const int o = 10 + QrCode::kQuietModules * ms;
        QCOMPARE(img.pixelColor(o, o), QColor(Qt::black));
        QCOMPARE(img.pixelColor(o + ms - 1, o + ms - 1), QColor(Qt::black));
        // nothing but black and white inside the card (no antialiasing, no grey edges)
        for (int y = 10; y < 10 + side; ++y)
            for (int x = 10; x < 10 + side; ++x) {
                const QRgb c = img.pixel(x, y) & 0xffffff;
                QVERIFY2(c == 0xffffff || c == 0x000000, "grey pixel inside the code");
            }
        // and every module is the size asked for: sample each module centre against the model
        for (int y = 0; y < q->size(); ++y)
            for (int x = 0; x < q->size(); ++x) {
                const QRgb c = img.pixel(o + x * ms + ms / 2, o + y * ms + ms / 2) & 0xffffff;
                QCOMPARE(c == 0x000000, q->dark(x, y));
            }
    }

    // ---- the screen -----------------------------------------------------------------------------------------------------------------------

    void withoutAPinItOpensPairingAndShowsTheQrOfTheUrl() {
        PairingFixture f;
        f.startPairing();
        f.backend.st = lanState();
        f.backend.st.open = false;
        PairingOverlay* o = f.openPairing();
        QVERIFY(o);
        QVERIFY(!o->isLocked());
        QCOMPARE(f.backend.opens, 1);
        QVERIFY(f.backend.st.open);
        const auto& q = o->qr();
        QVERIFY(q);
        const auto expected = QrCode::encode(f.backend.st.pairingUrl);
        QCOMPARE(q->size(), expected->size());
        for (int y = 0; y < q->size(); ++y)
            for (int x = 0; x < q->size(); ++x) QCOMPARE(q->dark(x, y), expected->dark(x, y));
        QVERIFY(f.backend.st.pairingUrl.contains(QStringLiteral("/#p=")));  // the token rides in the fragment
        f.ov().closeTop();
        QCOMPARE(f.backend.closes, 1);  // closing the screen closes pairing: the secrets are forgotten at once
    }

    // Finding 24: the attempts left are said only when two or fewer remain.
    void theAttemptsAreCountedOnlyNearTheEnd() {
        PairingFixture f;
        f.startPairing();
        f.backend.st = lanState();
        PairingOverlay* o = f.openPairing();
        QVERIFY(o);
        const QImage quiet = o->grab().toImage();   // five left
        f.backend.st.attemptsLeft = 3;
        QCOMPARE(o->grab().toImage(), quiet);
        f.backend.st.attemptsLeft = 2;
        QVERIFY(o->grab().toImage() != quiet);
    }

    // After a pairing the screen has one paragraph more; on 1366x768 its last line was cut by the screen's bottom.
    void everyLineStaysOnTheScreenAfterAPairing_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QByteArray>("textSizeName");
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const char* textSize : {"normal", "large", "x-large"})
                QTest::addRow("%dx%d %s", size.width(), size.height(), textSize) << size << QByteArray(textSize);
    }
    void everyLineStaysOnTheScreenAfterAPairing() {
        QFETCH(QSize, size);
        QFETCH(QByteArray, textSizeName);
        PairingFixture f;
        f.startPairing();
        f.win().resize(size);
        f.rt->host().theme.setTextSize(QString::fromLatin1(textSizeName));
        f.backend.st = lanState();
        f.backend.st.lastPairedDevice = QStringLiteral("جوال التجربة");
        PairingOverlay* o = f.openPairing();
        QVERIFY(o);
        o->grab();
        QVERIFY(o->textBottom() > 0);
        QVERIFY2(o->textBottom() <= o->textLimit(), qPrintable(QStringLiteral("text ends at %1, the limit is %2").arg(o->textBottom()).arg(o->textLimit())));
    }

    // ---- FIX-QUEUE 1: pairing opens in aboutToOpen(), and every way out closes it ------------------------------------------------------

    void buildingTheScreenOpensNothingUntilTheManagerShowsIt() {
        PairingFixture f;
        f.startPairing();
        auto* o = new PairingOverlay(f.rt->host(), f.ph, &f.win());
        QCOMPARE(f.backend.opens, 0);  // the constructor used to open pairing
        o->aboutToOpen();
        QCOMPARE(f.backend.opens, 1);
        o->aboutToClose();
        QCOMPARE(f.backend.closes, 1);
        o->aboutToClose();  // a second way out does not close twice
        delete o;
        QCOMPARE(f.backend.closes, 1);
    }

    void anOverlayTheManagerRefusesLeavesPairingClosed() {
        PairingFixture f;
        f.startPairing();
        QVERIFY(f.ov().open(new StubbornPanel(&f.win())));
        QVERIFY(!f.openPairing());  // the panel in front refuses to close, so the newcomer is dropped
        QCOMPARE(f.backend.opens, 0);
        QCOMPARE(f.backend.closes, 0);
        QVERIFY(!f.backend.st.open);
    }

    void aDestroyedScreenClosesPairing() {
        PairingFixture f;
        f.startPairing();
        PairingOverlay* o = f.openPairing();
        QVERIFY(o);
        QCOMPARE(f.backend.opens, 1);
        delete o;  // not through aboutToClose(): the window or the manager went away first
        QCOMPARE(f.backend.closes, 1);
        QVERIFY(!f.backend.st.open);
    }

    void aBackendSwappedWhileOpenIsClosedAndTheNewOneOpened() {
        PairingFixture f;
        f.startPairing();
        PairingOverlay* o = f.openPairing();
        QVERIFY(o);
        FakeBackend other;
        f.ph->setBackend(&other);
        QCOMPARE(f.backend.closes, 1);
        QCOMPARE(other.opens, 1);
        f.ov().closeTop();
        QCOMPARE(other.closes, 1);
        QCOMPARE(f.backend.closes, 1);
    }

    // ---- the firewall hint (ruling: a setter, the value comes from the integration) -------------------------------------------------

    void theFirewallHintShowsOnlyWhenTheIntegrationSaysBlocked() {
        PairingFixture f;
        f.startPairing();
        f.backend.st = lanState();
        PairingOverlay* o = f.openPairing();
        QVERIFY(o);
        QCOMPARE(f.ph->firewallStatus(), FirewallStatus::Unknown);
        f.win().repaint();
        const QImage plain = o->grab().toImage();
        f.ph->setFirewallStatus(FirewallStatus::Allowed);
        QCOMPARE(o->grab().toImage(), plain);   // allowed says nothing
        QSignalSpy changed(f.ph, &PairingHub::firewallChanged);
        f.ph->setFirewallStatus(FirewallStatus::Blocked);
        QCOMPARE(changed.size(), 1);
        f.ph->setFirewallStatus(FirewallStatus::Blocked);
        QCOMPARE(changed.size(), 1);   // no change, no repaint signal
        QVERIFY2(o->grab().toImage() != plain, "a blocked firewall adds the hint");
        f.ph->setFirewallStatus(FirewallStatus::Unknown);
        QCOMPARE(o->grab().toImage(), plain);
        QCOMPARE(str(Str::FirewallBlocked), QStringLiteral("لم تفتح الصفحة في الجوال؟"));   // the support line stands under it
    }

    // ---- ruling 120/131: no firewall rule, so no server, so no code: one button asks the integration for the rule -----------------------

    void aMissingRuleShowsNoCodeAndOneButtonThatAsksTheIntegration() {
        PairingFixture f;
        f.startPairing();
        f.backend.st = lanState();   // a backend that would offer a QR if it were asked: it must not be asked
        f.ph->setFirewallStatus(FirewallStatus::Missing);
        QSignalSpy asked(f.ph, &PairingHub::firewallRuleRequested);
        QSignalSpy changed(f.ph, &PairingHub::firewallChanged);
        PairingOverlay* o = f.openPairing();
        QVERIFY(o);
        QVERIFY(o->firewallStopsServer());
        QCOMPARE(f.backend.opens, 0);
        QVERIFY2(!o->qr().has_value(), "no QR while the server cannot run");
        // the button (bottom right, as the hotspot button is)
        const QSize w = f.win().size();
        QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, QPoint(w.width() - 100, w.height() - 60));
        QCOMPARE(asked.size(), 1);
        QCOMPARE(f.ph->firewallStatus(), FirewallStatus::Asking);   // waiting for Windows' consent prompt
        QCOMPARE(changed.size(), 1);
        // a second press, or Enter, while waiting asks nothing more
        QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, QPoint(w.width() - 100, w.height() - 60));
        QTest::keyClick(o, Qt::Key_Return);
        QCOMPARE(asked.size(), 1);
        QCOMPARE(f.backend.opens, 0);
        // Windows' prompt was declined: back to the explanation and the button; Enter presses it again
        f.ph->setFirewallStatus(FirewallStatus::Missing);
        QTest::keyClick(o, Qt::Key_Return);
        QCOMPARE(asked.size(), 2);
        QCOMPARE(f.ph->firewallStatus(), FirewallStatus::Asking);
        QCOMPARE(f.backend.opens, 0);
        // the rule was made, the server runs: the code appears on the same screen
        f.ph->setFirewallStatus(FirewallStatus::Ok);
        QVERIFY(!o->firewallStopsServer());
        QCOMPARE(f.backend.opens, 1);
        QVERIFY(o->qr().has_value());
    }

    void theMissingRuleScreenDiffersFromTheWaitingOneAndFromTheCodeScreen() {
        PairingFixture f;
        f.startPairing();
        f.backend.st = lanState();
        f.ph->setFirewallStatus(FirewallStatus::Missing);
        PairingOverlay* o = f.openPairing();
        QVERIFY(o);
        f.win().repaint();
        const QImage missing = o->grab().toImage();
        f.ph->setFirewallStatus(FirewallStatus::Asking);
        const QImage asking = o->grab().toImage();
        f.ph->setFirewallStatus(FirewallStatus::Ok);
        f.win().repaint();
        const QImage code = o->grab().toImage();
        QVERIFY(missing != asking);
        QVERIFY(missing != code);
        QVERIFY(asking != code);
        QVERIFY(str(Str::FirewallMissingText).contains(QStringLiteral("ويندوز")));
        QVERIFY2(str(Str::FirewallButton).size() <= 30, "the button's label fits one line");
    }

    /// Ruling 146: the pairing screen closes itself when idle (and takes the open pairing with it), but not while Windows' consent prompt is up.
    void anIdlePairingScreenClosesItselfExceptWhileWaitingForWindows() {
        PairingFixture f;
        f.startPairing();
        f.backend.st = lanState();
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        PairingOverlay* o = f.openPairing();
        QVERIFY(o);
        f.ph->setFirewallStatus(FirewallStatus::Missing);
        f.ph->requestFirewallRule();   // Asking: the consent prompt is open
        QVERIFY(o->idleCloseBlocked());
        now = 11 * 60 * 1000;
        f.ov().idleCheck();
        QVERIFY2(f.ov().isOpen(QString::fromLatin1(shell::ids::kPairing)), "never during Windows' prompt");
        f.ph->setFirewallStatus(FirewallStatus::Ok);   // answered
        QVERIFY(!o->idleCloseBlocked());
        now += 61 * 1000;
        f.ov().idleCheck();
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kPairing)));
        QVERIFY2(f.backend.closes >= 1, "the pairing secrets are forgotten with the screen");
    }

    void aRequestOutsideTheMissingStatusDoesNothing() {
        PairingFixture f;
        f.startPairing();
        QSignalSpy asked(f.ph, &PairingHub::firewallRuleRequested);
        for (FirewallStatus s : {FirewallStatus::Unknown, FirewallStatus::Ok, FirewallStatus::Blocked, FirewallStatus::Asking}) {
            f.ph->setFirewallStatus(s);
            f.ph->requestFirewallRule();
            QCOMPARE(f.ph->firewallStatus(), s);
        }
        QCOMPARE(asked.size(), 0);
    }

    void theQrFollowsARotatedToken() {
        PairingFixture f;
        f.startPairing();
        f.backend.st = lanState();
        PairingOverlay* o = f.openPairing();
        const auto first = *o->qr();
        PairingState s = lanState();
        s.pairingUrl = QStringLiteral("http://192.168.1.20:3100/#p=ZyXwVuTsRqPoNmLkJiHgFeDcBa9876543210_-AbCdE");
        f.backend.setState(s);
        bool differs = false;
        for (int y = 0; y < first.size() && !differs; ++y)
            for (int x = 0; x < first.size(); ++x) differs = differs || first.dark(x, y) != o->qr()->dark(x, y);
        QVERIFY(differs);
    }

    void withAPinNothingOpensUntilTheRightPinAndAWrongOneNeverDoes() {
        PairingFixture f;
        f.startPairing();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.backend.st = lanState();
        f.backend.st.open = false;
        PairingOverlay* o = f.openPairing();
        QVERIFY(o->isLocked());
        QCOMPARE(f.backend.opens, 0);  // no secrets exist while the gate is shut
        QVERIFY(!o->qr());
        o->submitGatePin(QStringLiteral("1357"));
        QTRY_VERIFY_WITH_TIMEOUT(!o->gatePanel()->checking(), 20000);   // the check runs on a worker thread (ruling 108)
        QVERIFY(o->isLocked());
        QCOMPARE(f.backend.opens, 0);
        o->submitGatePin(QStringLiteral("2468"));
        QTRY_VERIFY_WITH_TIMEOUT(!o->isLocked(), 20000);
        QCOMPARE(f.backend.opens, 1);
        QVERIFY(o->qr());
    }

    /// Ruling 108: the gate never hashes on the UI thread. "Checking" is shown while the worker runs, and a screen that was closed meanwhile
    /// never acts on the late answer: nothing opens, nothing is counted.
    void theGateShowsCheckingAndAClosedScreenNeverActsOnALateAnswer() {
        PairingFixture f;
        f.startPairing();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.backend.st = lanState();
        f.backend.st.open = false;
        PairingOverlay* o = f.openPairing();
        QVERIFY(o->isLocked());
        o->submitGatePin(QStringLiteral("2468"));   // the RIGHT pin: its late "granted" must not open anything
        QVERIFY(o->gatePanel()->checking());
        QVERIFY(o->isLocked());
        QCOMPARE(f.backend.opens, 0);
        f.ov().closeTop();   // Esc during the check
        QThreadPool::globalInstance()->waitForDone();
        QTest::qWait(100);
        QCOMPARE(f.backend.opens, 0);
        // a wrong pin dropped the same way is not counted either: the next wrong guess finds all attempts but one left
        o = f.openPairing();
        QVERIFY(!o->gatePanel()->checking());
        o->submitGatePin(QStringLiteral("1357"));
        f.ov().closeTop();
        QThreadPool::globalInstance()->waitForDone();
        QTest::qWait(100);
        QCOMPARE(f.secrets().authorize(QStringLiteral("1357")).attemptsLeft, 4);
    }

    void openingTenTimesCountsNoAttemptAndAnUnreadableStoreKeepsItShut() {
        PairingFixture f;
        f.startPairing();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        for (int i = 0; i < 10; ++i) {
            QVERIFY(f.openPairing()->isLocked());
            f.ov().closeTop();
        }
        QVERIFY(f.openPairing());
        f.openPairing()->submitGatePin(QStringLiteral("2468"));
        QTRY_VERIFY_WITH_TIMEOUT(!f.openPairing()->isLocked(), 20000);
        PairingFixture g;
        g.start({{"pairing", &mithnah::app::registerFeature_pairing}}, [](const QString& dir) {
            QFile secrets(dir + QStringLiteral("/secrets.json"));
            QVERIFY(secrets.open(QIODevice::WriteOnly));
            secrets.write("{ broken");
        });
        g.ph = g.win().findChild<PairingHub*>();
        g.ph->setBackend(&g.backend);
        PairingOverlay* o = g.openPairing();
        QVERIFY(o->isLocked());
        QCOMPARE(g.backend.opens, 0);
    }

    void gateWorksWithRealKeysAndEscClosesOneLayer() {
        PairingFixture f;
        f.startPairing();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.backend.st = lanState();
        f.backend.st.open = false;
        f.ov().toggle(QString::fromLatin1(shell::ids::kPairing));
        PairingOverlay* o = qobject_cast<PairingOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kPairing)));
        QVERIFY(o);
        f.typeAscii(QStringLiteral("2468"));
        f.key(Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(!o->isLocked(), 20000);   // the check runs in its own thread, as in the test below
        f.key(Qt::Key_Escape);
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kPairing)));
        QCOMPARE(f.backend.closes, 1);
    }

    /// UX-D10 guards, green before the recovery card exists (rulings 620, 635 d and e, 636): the keyboard belongs to the pad from the moment the
    /// gate opens, and Enter submits the typed digits and opens nothing, also after a wrong PIN.
    void digitsAndEnterSubmitThePinAtTheGate() {
        PairingFixture f;
        f.startPairing();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.backend.st = lanState();
        f.backend.st.open = false;
        PairingOverlay* o = f.openPairing();
        QVERIFY(o && o->isLocked());
        f.typeAscii(QStringLiteral("1357"));
        QCOMPARE(o->gatePanel()->pad()->pin(), QStringLiteral("1357"));
        f.key(Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(o->gatePanel()->message().contains(shell::strings::wrongPinAttemptsLeft(security::kPinMaxFailures - 1)), 20000);
        QCOMPARE(o->gatePanel()->pad()->pin(), QString());
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(o));
        QCOMPARE(f.ov().count(), 1);   // Enter opened nothing
        QCOMPARE(f.backend.opens, 0);
        f.typeAscii(QStringLiteral("2468"));
        f.key(Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(!o->isLocked(), 20000);
        QCOMPARE(f.backend.opens, 1);
    }

    /// The gate goes after the ten minutes of every panel, to the millisecond, with digits typed or the store unreadable. A card opened from it
    /// has to go by the same rule.
    void anIdleGateClosesAfterTenMinutes_data() {
        QTest::addColumn<bool>("readable");
        QTest::newRow("PIN asked") << true;
        QTest::newRow("store unreadable") << false;
    }
    void anIdleGateClosesAfterTenMinutes() {
        QFETCH(bool, readable);
        PairingFixture f;
        f.start({{"pairing", &mithnah::app::registerFeature_pairing}}, [readable](const QString& dir) {
            if (readable) return;
            QFile secrets(dir + QStringLiteral("/secrets.json"));
            QVERIFY(secrets.open(QIODevice::WriteOnly));
            secrets.write("{ broken");
        });
        f.ph = f.win().findChild<PairingHub*>();
        f.ph->setBackend(&f.backend);
        if (readable) QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        PairingOverlay* o = f.openPairing();
        QVERIFY(o && o->isLocked());
        QCOMPARE(o->gatePanel()->mode(), readable ? settings::PinEntryPanel::Mode::Entry : settings::PinEntryPanel::Mode::Unavailable);
        QCOMPARE(f.ov().idleTimeoutFor(o), qint64(10 * 60 * 1000));
        QVERIFY(!o->idleCloseBlocked());
        f.typeAscii(QStringLiteral("13"));
        now = 10 * 60 * 1000 - 1;
        f.ov().idleCheck();
        QVERIFY(f.ov().isOpen(QString::fromLatin1(shell::ids::kPairing)));
        now += 1;
        f.ov().idleCheck();
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kPairing)));
        QCOMPARE(f.backend.opens, 0);
        QCOMPARE(f.secrets().pinState(), readable ? security::PinState::Set : security::PinState::Unavailable);
    }

    /// UX-D10 (rulings 634, 664): the pairing gate offers the same card, by key only while no digit is typed and by mouse at any time, and opens no
    /// pairing by it.
    void theGateOffersTheForgottenPinCard() {
        PairingFixture f;
        f.startPairing();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        PairingOverlay* o = f.openPairing();
        QVERIFY(o && o->isLocked());
        const QString card = QString::fromLatin1(shell::ids::kPinHelp);
        QVERIFY(o->gatePanel()->helpOffered());
        f.key(Qt::Key_Down);
        f.key(Qt::Key_Return);
        QVERIFY(f.ov().isOpen(card));
        f.key(Qt::Key_Escape);
        QVERIFY(!f.ov().isOpen(card));
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(o));
        f.typeAscii(QStringLiteral("1357"));
        f.key(Qt::Key_Down);
        f.key(Qt::Key_Tab);
        QTest::mouseClick(o->gatePanel(), Qt::LeftButton, Qt::NoModifier, o->gatePanel()->helpButton().center());
        QVERIFY(f.ov().isOpen(card));
        f.key(Qt::Key_Escape);
        f.key(Qt::Key_Return);
        QVERIFY(!f.ov().isOpen(card));
        QTRY_VERIFY_WITH_TIMEOUT(o->gatePanel()->message().contains(shell::strings::wrongPinAttemptsLeft(security::kPinMaxFailures - 1)), 20000);
        QCOMPARE(f.backend.opens, 0);
    }

    void offlineExplainsTheHotspotAndEnterOpensItsSettings() {
        PairingFixture f;
        f.startPairing();
        PairingState s;
        s.network = PairingState::Network::Offline;
        s.hotspotPossible = true;
        f.backend.st = s;
        PairingOverlay* o = f.openPairing();
        QVERIFY(!o->qr());
        QCOMPARE(o->offlineParagraphs(), (QStringList{str(Str::OfflineText), str(Str::OfflineHotspot), str(Str::OfflineFirewall), str(Str::HotspotNote)}));
        f.key(Qt::Key_Return);
        QCOMPARE(f.backend.hotspot, 1);
        // when a LAN appears the same screen shows the code
        PairingState lan = lanState();
        f.backend.setState(lan);
        QVERIFY(o->qr());
        f.key(Qt::Key_Return);
        QCOMPARE(f.backend.hotspot, 1);  // Enter does nothing on a screen that has a code
    }

    /// P-4, P-M1. Before the change: every PC with no network is told to turn on the mobile hotspot and given a button that does nothing there.
    void withoutAHotspotTheOfflineScreenSpeaksOfTheNetworkOnly() {
        PairingFixture f;
        f.startPairing();
        PairingState s;
        s.network = PairingState::Network::Offline;
        f.backend.st = s;
        PairingOverlay* o = f.openPairing();
        QCOMPARE(str(Str::OfflineText),
                 QStringLiteral("الجهاز غير متصل بأي شبكة. صِله بالواي فاي أو بسلك الشبكة، ثم صِل الجوال بنفس الواي فاي."));
        QCOMPARE(o->offlineParagraphs(), (QStringList{str(Str::OfflineText), str(Str::OfflineFirewall)}));
        f.key(Qt::Key_Return);
        for (int x = 0; x < o->width(); x += 40)   // wherever the button stood
            for (int y = o->height() / 2; y < o->height(); y += 20) {
                const QPoint at(x, y);
                if (at.x() < o->width() / 2) continue;   // «إغلاق» is on the left
                QTest::mouseClick(o, Qt::LeftButton, Qt::NoModifier, at);
            }
        QCOMPARE(f.backend.hotspot, 0);
    }

    void theHotspotNeedsWindows10AWifiAdapterAndAConnectionToShare() {
        const Adapter wifiIdle{true, false, false}, cable{false, true, true}, cableDown{false, false, true}, noRoute{false, true, false};
        QVERIFY(hotspotCanWork(true, {wifiIdle, cable}));
        QVERIFY(!hotspotCanWork(false, {wifiIdle, cable}));   // Windows 7 has no such page
        QVERIFY(!hotspotCanWork(true, {cable}));              // a desktop with no Wi-Fi adapter
        QVERIFY(!hotspotCanWork(true, {wifiIdle}));           // nothing to share: Windows greys the hotspot out
        QVERIFY(!hotspotCanWork(true, {wifiIdle, cableDown, noRoute}));
        QVERIFY(!hotspotCanWork(true, {}));
    }

    /// P-6: the screen closes itself after ten quiet minutes, so the line after a pairing says how to leave.
    void afterAPairingTheScreenSaysHowToLeave() {
        QCOMPARE(str(Str::Paired), QStringLiteral("تم إقران «%1». يمكنك إقران جوال آخر بالرمز الجديد، أو اضغط «إغلاق» إن انتهيت"));
        QVERIFY(str(Str::Paired).contains(str(Str::Close)));   // the word is the button's own
    }

    void aStoppedServerShowsAMessageNotAnError() {
        PairingFixture f;
        f.startPairing();
        PairingBackend* null = nullptr;
        Q_UNUSED(null);
        f.ph->setBackend(nullptr);  // back to the null backend: a stopped server
        PairingOverlay* o = f.openPairing();
        QVERIFY(!o->isLocked());
        QCOMPARE(o->state().network, PairingState::Network::Stopped);
        QVERIFY(o->error().isEmpty());
        QVERIFY(!o->qr());
    }

    void aFailedOpenShowsAFriendlyLineWithoutTheCode() {
        PairingFixture f;
        f.startPairing();
        f.backend.openResult = common::Status::failure("pairing.random_failed", "secret=XYZ");
        f.backend.st.network = PairingState::Network::Lan;
        PairingOverlay* o = f.openPairing();
        QCOMPARE(o->error(), str(Str::OpenFailed));
        QVERIFY(!o->error().contains(QStringLiteral("XYZ")));
    }

    void whenTheServerClosesPairingTheScreenCloses() {
        PairingFixture f;
        f.startPairing();
        f.backend.st = lanState();
        f.backend.st.open = false;
        PairingOverlay* o = f.openPairing();
        QVERIFY(o);
        PairingState s = f.backend.st;
        s.open = false;  // the 10 minutes ran out
        f.backend.setState(s);
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(shell::ids::kPairing)));
    }

    void noSecretReachesTheDisk() {
        PairingFixture f;
        f.startPairing();
        f.backend.st = lanState();
        f.backend.st.open = false;
        QVERIFY(f.openPairing());
        f.win().toasts()->dismissCurrent();
        f.ov().closeTop();
        QVERIFY(!anyFileContains(f.dir.path(), QByteArray(kToken)));
        QVERIFY(!anyFileContains(f.dir.path(), QByteArray("482937")));
    }
};

QTEST_MAIN(TestPairingUi)
#include "test_pairing_ui.moc"
