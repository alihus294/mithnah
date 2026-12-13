// The USB stick at the wall (decision 1; rulings 76, 132): the forgotten-PIN marker and update packages, each a question answered by the
// wall's own keyboard only. Nothing is ever written to the stick.
#include <QtTest>

#include <QTemporaryDir>

#include "app_fixture.h"
#include "integration/usb_prompt.h"
#include "integration/usb_watch.h"
#include "shell/overlay_manager.h"
#include "../update/update_test_support.h"

using namespace mithnah;
using namespace mithnah::integration;
using namespace testutil;

namespace {

/// A list of removable roots the test controls (empty until it "puts the stick in").
struct Sticks {
    std::shared_ptr<QStringList> roots = std::make_shared<QStringList>();
    std::function<QStringList()> fn() const { return [r = roots] { return *r; }; }
};

UsbPrompt* prompt(App& a) { return qobject_cast<UsbPrompt*>(a.win().overlays()->top()); }

void key(App& a, Qt::Key k) { QTest::keyClick(QApplication::focusWidget() ? QApplication::focusWidget() : &a.win(), k); }

QMap<QString, QByteArray> stickFiles(const QString& dir) {
    QMap<QString, QByteArray> out;
    QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        QFile r(f);
        if (r.open(QIODevice::ReadOnly)) out.insert(f, r.readAll());
    }
    return out;
}

}  // namespace

class TestIntUsb : public QObject {
    Q_OBJECT
    QTemporaryDir full_;

    App::Options options(const Sticks& s) {
        App::Options o = App::defaults();
        o.integration.usbRoots = s.fn();
        o.integration.usbPollMs = 30;
        o.integration.update.trusted = update::test::trustA();
        return o;
    }

private slots:
    void initTestCase() {
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/data"), full_.path() + QStringLiteral("/data"));
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), full_.path() + QStringLiteral("/tz"));
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_INT_PACK), full_.filePath(QStringLiteral("content.pack"))));
    }

    /// Ruling 132 through the wall: the marker, Enter, and the PIN is gone; the paired phone stays; the stick is untouched.
    void theMarkerResetsThePinAfterEnter_data() {
        QTest::addColumn<bool>("enter");
        QTest::addColumn<bool>("gateOpen");
        QTest::newRow("Enter") << true << false;
        QTest::newRow("Esc") << false << false;
        QTest::newRow("Enter, the settings asking for the forgotten PIN") << true << true;
        QTest::newRow("Esc, the settings asking for the forgotten PIN") << false << true;
    }
    void theMarkerResetsThePinAfterEnter() {
        QFETCH(bool, enter);
        QFETCH(bool, gateOpen);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        QVERIFY(a.rt->secrets().addDevice(QStringLiteral("جوال الإمام")).ok());
        QTest::qWait(100);   // the drives already in are looked at first
        if (gateOpen) {   // the operator is in front of the PIN pad and does not know the PIN
            QVERIFY(a.win().overlays()->open(QString::fromLatin1(shell::ids::kSettings)));
            QTest::qWait(50);
        }
        const auto before = stickFiles(stick.path());
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        key(a, enter ? Qt::Key_Return : Qt::Key_Escape);   // to whatever has the focus, as a real key would go
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(a.rt->secrets().pinState(), enter ? security::PinState::NotSet : security::PinState::Set);
        // after the reset no gate is left asking for a PIN that no longer exists; without it, the gate is still there
        if (gateOpen) QCOMPARE(a.win().overlays()->isOpen(QString::fromLatin1(shell::ids::kSettings)), !enter);
        QCOMPARE(a.rt->secrets().devices().size(), 1);
        QCOMPARE(stickFiles(stick.path()), before);
        QCOMPARE(a.exits, std::vector<int>());
        // the same stick left in asks nothing again; taken out and put in, it asks again
        QTest::qWait(150);
        QVERIFY(!prompt(a));
        if (!enter) {
            s.roots->clear();
            QTest::qWait(100);
            *s.roots << stick.path();
            QTRY_VERIFY(prompt(a));
        }
    }
    /// Ruling 146: nothing closes for lack of input while a USB question is open (neither the question nor the panel under it); once it
    /// is answered, the panel's own idle time runs again.
    void noIdleCloseDuringAQuestion() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        QTest::qWait(100);
        QVERIFY(ov.open(QString::fromLatin1(shell::ids::kSettings)));
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        const qint64 panel = ov.idlePolicy().panelMs;
        for (int i = 0; i < 3; ++i) {   // hours go by with the question on the screen
            *clock += panel + ov.idlePolicy().retryMs;
            ov.idleCheck();
            QVERIFY(prompt(a));
            QVERIFY(ov.isOpen(QString::fromLatin1(shell::ids::kSettings)));
        }
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);   // not answered by the idle close either way
        key(a, Qt::Key_Escape);
        QTRY_VERIFY(!prompt(a));
        QVERIFY(ov.isOpen(QString::fromLatin1(shell::ids::kSettings)));
        *clock += panel + ov.idlePolicy().retryMs;
        ov.idleCheck();
        QTRY_COMPARE(ov.count(), 0);
    }
    /// Ruling 76: a secrets store that cannot be read (every gate denied) is reset from the stick too; the wall then has no PIN.
    void anUnreadableStoreIsResetToo() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("secrets.json")), "{ not json");
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Unavailable);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
    }
    /// Without a PIN the marker means nothing: no question.
    void noPinNoQuestion() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        *s.roots << stick.path();
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QTest::qWait(200);
        QVERIFY(!prompt(a));
    }
    /// An update package on the stick: verified off the UI thread, asked, staged on Enter, never on Esc; the stick stays as it was.
    void aPackageIsAskedAndStagedOnEnter_data() {
        QTest::addColumn<bool>("enter");
        QTest::newRow("Enter") << true;
        QTest::newRow("Esc") << false;
    }
    void aPackageIsAskedAndStagedOnEnter() {
        QFETCH(bool, enter);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        const QByteArray exe("new mithnah.exe");
        const QJsonObject m = update::test::manifestObject(QStringLiteral("99.0.0"), QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), exe)});
        update::test::writePackage(stick.filePath(QStringLiteral("mithnah-99.0.0.mup")), m, {{QStringLiteral("app/mithnah.exe"), exe}});
        Sticks s;
        App::Options o = options(s);
        o.integration.update.runAsync = {};   // the real worker threads: the scan and the staging off the UI thread
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        const auto before = stickFiles(stick.path());
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QVERIFY(prompt(a)->title().contains(QStringLiteral("99.0.0")));
        key(a, enter ? Qt::Key_Return : Qt::Key_Escape);
        QTRY_VERIFY(!prompt(a));
        using P = settings::UpdateStatus::Phase;
        if (enter) {
            QTRY_COMPARE(a.integration->updates()->status().phase, P::Ready);
            QCOMPARE(a.integration->updates()->status().version, QStringLiteral("99.0.0"));
        } else {
            QTest::qWait(200);
            QVERIFY(a.integration->updates()->status().phase != P::Ready);
        }
        QCOMPARE(stickFiles(stick.path()), before);
        QCOMPARE(a.exits, std::vector<int>());   // staged, armed only at a quiet moment under the launcher
    }
};

QTEST_MAIN(TestIntUsb)
#include "test_int_usb.moc"
