// The USB stick at the wall (decision 1; rulings 76, 132): the forgotten-PIN marker and update packages, each a question answered by the
// wall's own keyboard or mouse only, and "no" by itself after five minutes without input (rulings 373, 374). Nothing is ever written to the
// stick.
#include <QtTest>

#include <QElapsedTimer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "app_fixture.h"
#include "errors/catalogue.h"
#include "integration/strings_ar.h"
#include "place_confirm/confirm_overlay.h"
#include "integration/usb_prompt.h"
#include "integration/usb_watch.h"
#include "launcher/client/exit_codes.h"
#include "settings/dialogs.h"
#include "settings/hub.h"
#include "settings/settings_overlay.h"
#include "settings/strings_ar.h"
#include "shell/error_presenter.h"
#include "shell/strings_ar.h"
#include "shell/key_map.h"
#include "shell/overlay_manager.h"
#include "shell/strings_ar.h"
#include "text/arabic_digits.h"
#include "text/text_layout.h"
#include "update/http_client.h"
#include "update/update_errors.h"
#include "update/usb_verdict.h"
#include "wall/prayer_instants.h"
#include "wall/wall_controller.h"
#include "wall/wall_state.h"
#include "wall/wall_widget.h"
#include "wall/wall_strings.h"
#include "../update/update_test_support.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace mithnah;
using namespace mithnah::integration;
using namespace testutil;

namespace {

/// A list of removable roots the test controls (empty until it "puts the stick in").
struct Sticks {
    std::shared_ptr<QStringList> roots = std::make_shared<QStringList>();
    std::shared_ptr<int> looks = std::make_shared<int>(0);   ///< how often the app has asked which sticks are in
    std::function<QStringList()> fn() const {
        return [r = roots, n = looks] {
            ++*n;
            return *r;
        };
    }
    /// The app has seen the sticks as they are now and has done what it does about it: the look after that one has begun.
    void seen() const {
        const int before = *looks;
        QTRY_VERIFY(*looks >= before + 2);
    }
};

UsbPrompt* prompt(App& a) { return qobject_cast<UsbPrompt*>(a.win().overlays()->top()); }

/// Ruling 435: an Enter counts only a second after the card appeared; the test's clock is put past that second at once.
void pastTheGuard(UsbPrompt* p) {
    auto t = std::make_shared<qint64>(0);
    p->setGuardClock([t] { return *t; });
    *t = UsbPrompt::kClickGuardMs;
}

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

/// The update package of version `v` with test key A (or `seed`), as the files of the release are named.
QString putPackage(const QString& dir, const QString& v, const QByteArray& seed = QByteArray(), const QString& base = QString(),
                   const QByteArray& payload = QByteArray("new mithnah.exe")) {
    const QString path = QDir(dir).filePath(QStringLiteral("Mithnah-%1-full.mup").arg(v));
    const QJsonObject m = update::test::manifestObject(v, QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), "new mithnah.exe")}, base);
    update::test::writePackage(path, m, {{QStringLiteral("app/mithnah.exe"), payload}}, seed);
    return path;
}

/// A stick whose one package is refused with `code` by a wall of version 1.0.0 that has rolled 98.0.0 back.
QString putRefused(const QString& dir, const char* code) {
    namespace E = update::errors;
    const std::string c = code;
    const QString named = QDir(dir).filePath(QStringLiteral("Mithnah-99.0.0-full.mup"));
    if (c == E::kNotAPackage) update::test::writeTreeFile(dir, QStringLiteral("Mithnah-99.0.0-full.mup"), "half a copy");
    else if (c == E::kUnsigned) update::test::writeZip(named, {{"mithnah-update.json", "{}"}});
    else if (c == E::kBadSignature) return putPackage(dir, QStringLiteral("99.0.0"), update::test::testSeed("test-key-b"));
    else if (c == E::kHashMismatch) return putPackage(dir, QStringLiteral("99.0.0"), {}, {}, "bad mithnah.exe");
    else if (c == E::kWrongBase) return putPackage(dir, QStringLiteral("99.0.0"), {}, QStringLiteral("0.9.0"));
    else if (c == E::kBadVersion) return putPackage(dir, QStringLiteral("98.0.0"));
    else if (c == E::kNotNewer) return putPackage(dir, QStringLiteral("1.0.0"));
    return named;
}

/// The file at `path` becomes the one at `other`: another package under the same name.
void swapFor(const QString& path, const QString& other) {
    QVERIFY(!QFile::exists(path) || QFile::remove(path));
    QVERIFY2(QFile::copy(other, path), qPrintable(other));
}

/// The update path's worker, which a test can make wait once (`holdNext`) or wrap (`around`); otherwise it works at once.
struct Worker {
    std::shared_ptr<bool> holdNext = std::make_shared<bool>(false);
    std::shared_ptr<std::function<void()>> held = std::make_shared<std::function<void()>>();
    std::shared_ptr<std::function<void(const std::function<void()>&)>> around = std::make_shared<std::function<void(const std::function<void()>&)>>();
    std::function<void(std::function<void()>)> fn() const {
        return [h = holdNext, w = held, a = around](std::function<void()> work) {
            if (*h) {
                *h = false;
                *w = std::move(work);
            } else if (*a) {
                (*a)(work);
            } else {
                work();
            }
        };
    }
};

/// The platform's files, with a disk that is full for new files in update\staging.tmp while `full` is set.
class FullDisk final : public storage::FileOps {
public:
    bool full = false;
    common::Result<QByteArray> readAll(const QString& p) override { return real_.readAll(p); }
    common::Result<std::unique_ptr<storage::WritableFile>> createTruncate(const QString& p) override {
        if (full && p.contains(QLatin1String("/staging.tmp/"))) return common::Error{storage::kErrNoSpace, "no space"};
        return real_.createTruncate(p);
    }
    common::Status replace(const QString& from, const QString& to) override { return real_.replace(from, to); }
    common::Status syncDir(const QString& d) override { return real_.syncDir(d); }
    common::Status remove(const QString& p) override { return real_.remove(p); }
    bool exists(const QString& p) override { return real_.exists(p); }
    common::Result<QStringList> listFiles(const QString& d) override { return real_.listFiles(d); }
    void pause(int ms) override { real_.pause(ms); }

private:
    storage::FileOps& real_ = storage::platformFileOps();
};

/// The platform's files, with a secrets.json that another program holds while `busy` is set. Says when it was asked for.
class BusySecrets final : public storage::FileOps {
public:
    bool busy = false;
    QElapsedTimer since;
    QVector<qint64> triesAt;   ///< ms since `since`, for each refused read
    common::Result<QByteArray> readAll(const QString& p) override {
        if (busy && p.endsWith(QLatin1String("/secrets.json"))) {
            if (since.isValid()) triesAt << since.elapsed();
            return common::Error{storage::kErrTransient, "held by another program"};
        }
        return real_.readAll(p);
    }
    common::Result<std::unique_ptr<storage::WritableFile>> createTruncate(const QString& p) override { return real_.createTruncate(p); }
    common::Status replace(const QString& from, const QString& to) override { return real_.replace(from, to); }
    common::Status syncDir(const QString& d) override { return real_.syncDir(d); }
    common::Status remove(const QString& p) override { return real_.remove(p); }
    bool exists(const QString& p) override { return real_.exists(p); }
    common::Result<QStringList> listFiles(const QString& d) override { return real_.listFiles(d); }
    void pause(int ms) override { real_.pause(ms); }

private:
    storage::FileOps& real_ = storage::platformFileOps();
};

const QString kPinName = QStringLiteral("mithnah-reset-pin");

settings::PinStick stickOnCard(App& a) { return a.win().findChild<settings::SettingsHub*>()->pinStick(); }
bool isOpen(App& a, const char* id) { return a.win().overlays()->isOpen(QString::fromLatin1(id)); }
QByteArray logOf(const QString& dataDir) { return readAll(dataDir + QStringLiteral("/logs/mithnah.log")); }

QString keyNameAr(Qt::Key k) {
    shell::KeyBinding b;
    b.key = k;
    return shell::KeyMap::keyNameAr(b);
}
/// A key press on a question that is in no window.
void press(UsbPrompt& p, Qt::Key k) {
    QKeyEvent e(QEvent::KeyPress, k, Qt::NoModifier);
    p.handleKey(&e);
}

/// The keys that answer «نعم»: under an unset clock the question opens on «لا» (ruling 759), and the right arrow goes to «نعم».
void pressYes(App& a) {
    if (prompt(a)->focusNow() == UsbPrompt::Focus::No) key(a, Qt::Key_Right);
    key(a, Qt::Key_Return);
}

/// Puts `stick` in, waits for its question, does `during`, and answers «نعم».
void sayYes(App& a, const Sticks& s, const QString& stick, const std::function<void()>& during = {}) {
    *s.roots = QStringList{stick};
    QTRY_VERIFY(prompt(a));
    if (during) during();
    pastTheGuard(prompt(a));
    pressYes(a);
    QTRY_VERIFY(!prompt(a));
}

QString toastKey(App& a) { return a.win().toasts()->currentKey(); }
int refusalsLogged(const QString& dataDir) { return readAll(dataDir + QStringLiteral("/logs/mithnah.log")).count("usb package refused: "); }

}  // namespace

class TestIntUsb : public QObject {
    Q_OBJECT
    QTemporaryDir full_;

    App::Options options(const Sticks& s) {
        App::Options o = App::defaults();
        o.integration.usbRoots = s.fn();
        o.now = kNow - 3 * 3600000;   // 09:00 at +3: more than an hour from any prayer (ruling 895)
        o.integration.usbPollMs = 30;
        o.integration.update.trusted = update::test::trustA();
        o.integration.securityWatchMs = 0;   // these tests count the store's own reads; the wall's look at the file (UX-B6) has its own tests below
        return o;
    }
    /// The wall's own time of a prayer on the tests' day, 12 December 2026, read from a first start.
    std::int64_t prayerOn12December(const QString& dataDir, const QString& prayer) {
        Sticks none;
        App first(full_.path(), dataDir, options(none));
        const auto day = wall::prayerDayFor(first.rt->config().config(), first.wall().data(), common::CivilDate{2026, 12, 12}).day;
        if (!first.settled() || !day) return 0;   // the caller's app then starts in 1970 and its question does not come as expected
        return (prayer == QLatin1String("fajr") ? day->fajr : prayer == QLatin1String("dhuhr") ? day->dhuhr : prayer == QLatin1String("asr") ? day->asr : day->maghrib).ms;
    }
    /// UX-B6 (ruling 817), the condition of the row's sentence, with the keys of the person at the wall: F3 (the real key, MainWindow binds it) opens the settings screen,
    /// and while the store cannot be read its gate is shut and shows the PIN prompt with the button «نسيت الرقم السري؟» the row names; Down and Enter on that button
    /// reach the card of the forgotten PIN. Nothing opens without the prompt.
    void f3AsksForThePinAndOffersTheHelp(App& a) {
        QVERIFY(wall::strings::securityFile().contains(QStringLiteral("«") + shell::strings::pinHelp() + QStringLiteral("»")));
        shell::OverlayManager& ov = *a.win().overlays();
        const QString settingsId = QString::fromLatin1(shell::ids::kSettings), helpId = QString::fromLatin1(shell::ids::kPinHelp);
        QVERIFY(!ov.isOpen(settingsId));
        key(a, Qt::Key_F3);
        QVERIFY2(ov.isOpen(settingsId), "F3 opens the settings screen");
        auto* screen = qobject_cast<settings::SettingsOverlay*>(ov.find(settingsId));
        QVERIFY(screen);
        QVERIFY2(!screen->gateStatus().open(), "the settings did not open without the PIN prompt");
        QVERIFY(screen->gateStatus().kind == settings::GateStatus::Kind::Unavailable);
        QVERIFY(!screen->gatePanel()->isHidden());
        QVERIFY2(screen->gatePanel()->helpOffered(), "the button the row names is on the prompt");
        key(a, Qt::Key_Down);   // the button
        key(a, Qt::Key_Return);
        QTRY_VERIFY2(ov.isOpen(helpId), "the button opens the card of the forgotten PIN");
        ov.forceClose(helpId);
        QVERIFY(ov.close(settingsId));
    }
    /// The same for the refused packages of putRefused: version 1.0.0, and 98.0.0 failed here before.
    App::Options optionsForRefused(const Sticks& s, const QString& installRoot) {
        App::Options o = options(s);
        o.integration.update.installed = Version{1, 0, 0};
        o.integration.update.installRoot = installRoot;
        update::test::writeTreeFile(installRoot, QStringLiteral("update/bad-versions.txt"), "mithnah-bad-versions 1\n98.0.0\n");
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
        pastTheGuard(prompt(a));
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
    /// UX-D10 guards, green before the recovery card exists (rulings 620, 636). Only the marker's presence is asked: one that cannot be written
    /// or cannot even be read, and a write-protected stick, reset the PIN like any other, and stay as they were.
    void aMarkerOrStickThatIsWriteProtectedOrUnreadableStillWorks_data() {
        QTest::addColumn<int>("markerPermissions");
        QTest::addColumn<bool>("stickReadOnly");
        QTest::newRow("read-only marker") << int(QFile::ReadOwner | QFile::ReadUser) << false;
#ifndef Q_OS_WIN   // Windows has no such permission here: Qt refuses to set it
        QTest::newRow("marker nobody may read") << 0 << false;
#endif
        QTest::newRow("write-protected stick") << int(QFile::ReadOwner | QFile::ReadUser) << true;
    }
    void aMarkerOrStickThatIsWriteProtectedOrUnreadableStillWorks() {
        QFETCH(int, markerPermissions);
        QFETCH(bool, stickReadOnly);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        const QString marker = stick.filePath(QStringLiteral("mithnah-reset-pin.txt"));
        writeAll(marker, "");
        const QFile::Permissions dirBefore = QFile::permissions(stick.path());
        const auto restore = qScopeGuard([&] {   // so that the folder can be removed at the end, also after a failure
            QFile::setPermissions(stick.path(), dirBefore);
            QFile::setPermissions(marker, QFile::ReadOwner | QFile::WriteOwner);
        });
        QVERIFY(QFile::setPermissions(marker, QFile::Permissions(markerPermissions)));
        if (stickReadOnly) QVERIFY(QFile::setPermissions(stick.path(), QFile::ReadOwner | QFile::ExeOwner));
        const QFile::Permissions markerBefore = QFile::permissions(marker);
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->title(), strings::usbResetTitle());
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
        QCOMPARE(QDir(stick.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{QStringLiteral("mithnah-reset-pin.txt")});
        QCOMPARE(QFileInfo(marker).size(), qint64(0));
        QVERIFY(QFile::permissions(marker) == markerBefore);
    }
    /// The marker counts in the root only, not even in the Mithnah folder where update packages are looked for.
    void aMarkerInAFolderAsksNothing_data() {
        QTest::addColumn<QString>("folder");
        QTest::newRow("the folder of the update packages") << QStringLiteral("Mithnah");
        QTest::newRow("another folder") << QStringLiteral("ملفات");
    }
    void aMarkerInAFolderAsksNothing() {
        QFETCH(QString, folder);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        QVERIFY(QDir(stick.path()).mkdir(folder));
        writeAll(stick.filePath(folder + QStringLiteral("/mithnah-reset-pin.txt")), "");
        Sticks s;
        App::Options o = options(s);
        auto looks = std::make_shared<int>(0);
        o.integration.usbRoots = [r = s.roots, looks] {
            ++*looks;
            return *r;
        };
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        *s.roots << stick.path();
        const int before = *looks;
        QTRY_VERIFY(*looks >= before + 3);   // the stick was noticed, its scan ran (in the same turn, here) and its answer came back
        QCoreApplication::processEvents();
        QVERIFY(!prompt(a));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
        // the same stick with the marker in its root does ask: the silence above was the folder's
        s.roots->clear();
        const int out = *looks;
        QTRY_VERIFY(*looks >= out + 2);
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->title(), strings::usbResetTitle());
    }
    // ---- UX-D10: the way back from a forgotten PIN (rulings 634-636, 664-666, 670) ----------------------------------------------------------

    /// Ruling 634: a folder or a file, with the bare name or with the endings Windows hides. Only the root, only these names.
    void everyFormOfTheNameAsks_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("folder");
        QTest::addColumn<bool>("asks");
        QTest::newRow("folder") << kPinName << true << true;
        QTest::newRow("file without an ending") << kPinName << false << true;
        QTest::newRow("file of 1.0.2") << kPinName + QStringLiteral(".txt") << false << true;
        QTest::newRow("hidden ending twice") << kPinName + QStringLiteral(".txt.txt") << false << true;
        QTest::newRow("folder with the ending") << kPinName + QStringLiteral(".txt") << true << true;
        QTest::newRow("another name") << kPinName + QStringLiteral("s") << true << false;
        QTest::newRow("another ending") << kPinName + QStringLiteral(".doc") << false << false;
    }
    void everyFormOfTheNameAsks() {
        QFETCH(QString, name);
        QFETCH(bool, folder);
        QFETCH(bool, asks);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        if (folder) QVERIFY(QDir(stick.path()).mkdir(name));
        else writeAll(stick.filePath(name), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        *s.roots << stick.path();
        if (asks) {
            QTRY_VERIFY(prompt(a));
            QCOMPARE(prompt(a)->title(), strings::usbResetTitle());
            QTRY_VERIFY(logOf(data.path()).contains("usb pin marker: found"));
        } else {
            QTRY_VERIFY(logOf(data.path()).contains("usb pin marker: not found"));
            QVERIFY(!prompt(a));
        }
    }

    /// Rulings 665, 670: a security file that is only busy is not asked about with "the phones go". The wall waits without a word and asks with the
    /// true body as soon as the file can be read; «نعم» then keeps the phones.
    void aBusySecurityFileIsWaitedFor() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        QVERIFY(QDir(stick.path()).mkdir(kPinName));
        Sticks s;
        BusySecrets files;
        App::Options o = options(s);
        o.runtime.fileOps = &files;
        o.integration.pinRereadSecondMs = 100;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        QVERIFY(a.rt->secrets().addDevice(QStringLiteral("جوال الإمام")).ok());
        files.busy = true;
        QVERIFY(!a.rt->secrets().load().ok());
        files.since.start();
        *s.roots << stick.path();
        QTRY_VERIFY(files.triesAt.size() >= 2);
        QVERIFY(!prompt(a));
        files.busy = false;
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->body(), strings::usbResetBody(true));
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
        QCOMPARE(a.rt->secrets().devices().size(), 1);
        QTest::qWait(150);
        QVERIFY(!prompt(a));   // one question for one stick
    }

    /// The file stays busy: it is tried again at 1, 3, 6 and 10 seconds (here tenths), from a timer, with the event loop running all the time; then
    /// the question comes with the body that says the phones go.
    void aFileBusyPastTheWaitIsAskedAboutAsItIs() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        QVERIFY(QDir(stick.path()).mkdir(kPinName));
        Sticks s;
        BusySecrets files;
        App::Options o = options(s);
        o.runtime.fileOps = &files;
        o.integration.pinRereadSecondMs = 100;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        files.busy = true;
        QVERIFY(!a.rt->secrets().load().ok());
        int turns = 0;
        QTimer beat;
        connect(&beat, &QTimer::timeout, this, [&turns] { ++turns; });
        beat.start(10);
        files.since.start();
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->body(), strings::usbResetBody(false));
        QVERIFY2(turns >= 20, qPrintable(QString::number(turns)));
        // The first refused read is the arrival's ("is there a PIN at all"), the second starts the wait, and the next four are its tries. Counted, not
        // sorted by time, and each against the one before it: a slow machine can only make a gap longer, and a try that is missing leaves one near 0.
        QVERIFY2(files.triesAt.size() >= 6, qPrintable(QString::number(files.triesAt.size())));
        const int gap[] = {100, 200, 300, 400};
        for (int i = 0; i < 4; ++i) {
            const qint64 after = files.triesAt[i + 2] - files.triesAt[i + 1];
            QVERIFY2(after >= gap[i] - 5, qPrintable(QStringLiteral("try %1 after %2 ms").arg(i + 1).arg(after)));
        }
        key(a, Qt::Key_Escape);
        QTRY_VERIFY(!prompt(a));
        files.busy = false;
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
    }

    /// Ruling 665: a stick taken out during the wait asks nothing, and one that comes back during it asks once.
    void aStickTakenOutDuringTheWaitAsksNothing() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        QVERIFY(QDir(stick.path()).mkdir(kPinName));
        Sticks s;
        BusySecrets files;
        App::Options o = options(s);
        o.runtime.fileOps = &files;
        o.integration.pinRereadSecondMs = 100;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        files.busy = true;
        QVERIFY(!a.rt->secrets().load().ok());
        files.since.start();
        *s.roots << stick.path();
        QTRY_VERIFY(!files.triesAt.isEmpty());
        s.roots->clear();
        QTest::qWait(1300);   // longer than the whole wait
        QVERIFY(!prompt(a));
        *s.roots << stick.path();
        const int tries = files.triesAt.size();
        QTRY_VERIFY(files.triesAt.size() > tries);
        s.roots->clear();
        QTest::qWait(100);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        key(a, Qt::Key_Escape);
        QTRY_VERIFY(!prompt(a));
        QTest::qWait(1300);
        QVERIFY(!prompt(a));
        files.busy = false;
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
    }

    /// The same for a second stick that is put in during the wait and is gone before its look has answered: it does not keep the wait alive.
    void aSecondStickThatHasLeftDoesNotKeepTheWait() {
        QTemporaryDir data, one, two;
        seedConfig(data.path());
        QVERIFY(QDir(one.path()).mkdir(kPinName));
        QVERIFY(QDir(two.path()).mkdir(kPinName));
        Sticks s;
        Worker worker;
        BusySecrets files;
        App::Options o = options(s);
        o.runtime.fileOps = &files;
        o.integration.update.runAsync = worker.fn();
        o.integration.pinRereadSecondMs = 200;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        files.busy = true;
        QVERIFY(!a.rt->secrets().load().ok());
        *s.roots << one.path();
        QTRY_COMPARE(logOf(data.path()).count("usb pin marker: found"), 1);
        *worker.holdNext = true;
        *s.roots << two.path();
        QTRY_VERIFY(*worker.held);
        s.roots->removeAll(two.path());
        s.seen();
        (*worker.held)();
        QTRY_COMPARE(logOf(data.path()).count("usb pin marker: found"), 2);
        QVERIFY(!prompt(a));   // the wait for the first stick is still running
        s.roots->clear();
        QTest::qWait(2300);   // longer than the whole wait
        QVERIFY(!prompt(a));
        files.busy = false;
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
    }

    /// A file that a newer version wrote is not busy: it is asked about at once (a wait would last minutes here), and «لا» leaves it as it is.
    void aNewerSecurityFileIsAskedAboutAtOnce() {
        const QByteArray newer = "{\"schema\":2,\"devices\":[]}";
        QTemporaryDir data, stick;
        seedConfig(data.path());
        QVERIFY(QDir(stick.path()).mkdir(kPinName));
        writeAll(data.filePath(QStringLiteral("secrets.json")), newer);
        Sticks s;
        App::Options o = options(s);
        o.integration.pinRereadSecondMs = 60000;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Unavailable);
        QCOMPARE(a.rt->secrets().unavailableCode(), std::string(security::kErrReadOnly));
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->body(), strings::usbResetBody(false));
        key(a, Qt::Key_Escape);
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(readAll(data.filePath(QStringLiteral("secrets.json"))), newer);
    }

    /// Ruling 635 b: the body said that the phones stay and the file cannot be read any more: «نعم» removes nothing and the question comes again with
    /// the other body. Ruling 666: that one said they go, and the file can be read again: only the PIN goes.
    void yesNeverRemovesMoreThanTheBodySaid() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        QVERIFY(QDir(stick.path()).mkdir(kPinName));
        Sticks s;
        BusySecrets files;
        App::Options o = options(s);
        o.runtime.fileOps = &files;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        QVERIFY(a.rt->secrets().addDevice(QStringLiteral("جوال الإمام")).ok());
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->body(), strings::usbResetBody(true));
        files.busy = true;
        QVERIFY(!a.rt->secrets().load().ok());
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_VERIFY(prompt(a) && prompt(a)->body() == strings::usbResetBody(false));
        QVERIFY(prompt(a)->focusNow() == UsbPrompt::Focus::No);   // asked again with the body that says the phones go: on «لا» (ruling 759; row 27)
        QVERIFY(QFile::exists(data.filePath(QStringLiteral("secrets.json"))));
        QVERIFY(toastKey(a) != QLatin1String("pin-reset"));
        files.busy = false;
        pastTheGuard(prompt(a));
        pressYes(a);   // the body says every pairing goes: it opens on «لا» (ruling 759; row 27)
        QTRY_COMPARE(toastKey(a), QStringLiteral("pin-reset"));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
        QCOMPARE(a.rt->secrets().devices().size(), 1);
        QCOMPARE(a.win().toasts()->current()->hint, strings::resetDoneHint(true));   // what happened, not what the last body said
        QTRY_VERIFY(logOf(data.path()).contains("usb pin reset: ok, phones kept"));
        QVERIFY(!logOf(data.path()).contains("phones removed"));
    }

    /// A damaged file: asked about at once with the body that says so, and what is said afterwards is what happened.
    void aDamagedSecurityFileIsRemovedWithThePhones() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        QVERIFY(QDir(stick.path()).mkdir(kPinName));
        writeAll(data.filePath(QStringLiteral("secrets.json")), "{ this is not json");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Unavailable);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->body(), strings::usbResetBody(false));
        pastTheGuard(prompt(a));
        pressYes(a);   // the body says every pairing goes: it opens on «لا» (ruling 759; row 27)
        QTRY_COMPARE(toastKey(a), QStringLiteral("pin-reset"));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
        QTRY_VERIFY(logOf(data.path()).contains("usb pin reset: ok, phones removed"));
        QCOMPARE(a.win().toasts()->current()->hint, strings::resetDoneHint(false));
    }

    /// UX-B6 (ruling 817): a security file that is damaged (or a newer version's) is not busy: after one more read the wall says so at once, in the shared notice row, and
    /// F3 then opens the PIN prompt with its help button. The row goes when the file reads again, with no countdown and nothing to press.
    void aSecurityFileThatCannotBeReadIsSaidOnTheWallAndGoesWhenItReads_data() {
        QTest::addColumn<QByteArray>("secrets");
        QTest::newRow("damaged") << QByteArray("{ this is not json");
        QTest::newRow("a newer version's") << QByteArray("{\"schema\":2,\"devices\":[]}");
    }
    void aSecurityFileThatCannotBeReadIsSaidOnTheWallAndGoesWhenItReads() {
        QFETCH(QByteArray, secrets);
        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("secrets.json")), secrets);
        App::Options o = App::defaults();
        o.integration.securityWatchMs = 50;
        o.integration.securityRowWatchMs = 50;   // the slow look while the row shows (5 minutes in production) is as quick as the other here
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Unavailable);
        QTRY_VERIFY(a.wall().state().securityFile);
        QVERIFY(wall::noticeRowFor(a.wall().state()) == wall::NoticeRow::SecurityFile);
        auto* widget = a.win().findChild<wall::WallWidget*>();
        QVERIFY(widget);
        QVERIFY2(!widget->layout().notice.isEmpty(), "the row is in the layout that is painted");
        QTRY_VERIFY(logOf(data.path()).contains("security file: unreadable, said on the wall"));
        f3AsksForThePinAndOffersTheHelp(a);
        QVERIFY(a.wall().state().securityFile);   // the prompt's own tries do not mend a damaged file
        QVERIFY(QFile::remove(data.filePath(QStringLiteral("secrets.json"))));   // no file: an empty store, usable
        QTRY_VERIFY(!a.wall().state().securityFile);
        QVERIFY(wall::noticeRowFor(a.wall().state()) == wall::NoticeRow::None);
        // the line is the default place's alone again, where the place was never set; else there is no line
        QVERIFY(wall::visibleNotice(a.wall().state()) == (a.wall().state().defaultLocation ? wall::NoticeRow::DefaultLocation : wall::NoticeRow::None));
        QCOMPARE(widget->layout().notice.isEmpty(), !a.wall().state().defaultLocation);
        QTRY_VERIFY(logOf(data.path()).contains("security file: readable again, the row is gone"));
    }

    /// UX-B6: a file that is only busy never flashes the row: it is read again at 1, 3, 6 and 10 seconds (here tenths) first, and the row comes only when the
    /// four re-reads were refused too. It goes when the file can be read again, and F3 during that time shows the prompt with the help button.
    void aBusySecurityFileShowsTheRowOnlyAfterTheFourRereads() {
        QTemporaryDir data;
        seedConfig(data.path());
        BusySecrets files;
        App::Options o = App::defaults();
        o.runtime.fileOps = &files;
        o.integration.pinRereadSecondMs = 100;
        o.integration.securityWatchMs = 50;
        o.integration.securityRowWatchMs = 50;   // the slow look while the row shows (5 minutes in production) is as quick as the other here
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        QVERIFY(!a.wall().state().securityFile);
        int refusedWhenSaid = -1;
        QTimer beat;
        connect(&beat, &QTimer::timeout, this, [&] {
            if (refusedWhenSaid < 0 && a.wall().state().securityFile) refusedWhenSaid = int(files.triesAt.size());
        });
        beat.start(2);
        files.since.start();
        files.busy = true;
        QVERIFY(!a.rt->secrets().load().ok());
        QTRY_VERIFY(a.wall().state().securityFile);
        // QTRY_VERIFY may see the row before the beat's next tick (seen under ASan, run 50608475670); no event has run since, so the count is still that moment's
        if (refusedWhenSaid < 0) refusedWhenSaid = int(files.triesAt.size());
        // the test's own refused read, the look that found it busy and the four re-reads, each refused, came before the row (other readers of the file may have added more)
        QVERIFY2(refusedWhenSaid >= 6, qPrintable(QString::number(refusedWhenSaid)));
        QVERIFY(wall::noticeRowFor(a.wall().state()) == wall::NoticeRow::SecurityFile);
        f3AsksForThePinAndOffersTheHelp(a);
        files.busy = false;
        QTRY_VERIFY(!a.wall().state().securityFile);
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
    }

    /// M1 of the review: while the row shows, every failed read of the store is a warning line in the log (a day of looks every 15 s would push the history of the fault
    /// out of the rotated log in about 8 days), so the look slows to securityRowWatchMs (5 minutes; here 400 ms against a look every 20 ms while the file reads), and
    /// the row still goes when the file is released.
    void whileTheRowShowsTheFileIsLookedAtSlowly() {
        QTemporaryDir data;
        seedConfig(data.path());
        BusySecrets files;
        App::Options o = App::defaults();
        o.runtime.fileOps = &files;
        o.integration.pinRereadSecondMs = 20;
        o.integration.securityWatchMs = 20;
        o.integration.securityRowWatchMs = 400;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        files.since.start();
        files.busy = true;
        QVERIFY(!a.rt->secrets().load().ok());
        QTRY_VERIFY(a.wall().state().securityFile);
        const int before = files.triesAt.size();
        QTest::qWait(1700);   // four slow intervals; a look every 20 ms would have been 80 refused reads
        const int during = files.triesAt.size() - before;
        QVERIFY2(during >= 2 && during <= 6, qPrintable(QStringLiteral("%1 refused reads in 1.7 s with the row showing").arg(during)));
        QVERIFY(a.wall().state().securityFile);
        files.busy = false;
        QTRY_VERIFY(!a.wall().state().securityFile);   // the slow look finds it (and the quick ones resume)
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
    }

    /// L3 of the review: the two readers as production has them, together: a stick with the name is in, the forgotten-PIN question waits for a busy file (re-reads at
    /// 1, 3, 6 and 10 seconds), and the wall's own look runs on the same store. The question comes with the body that says the phones go, the row comes, and both
    /// the question and the row are there to see; the file read again takes the row off.
    void theForgottenPinWaitAndTheWallsLookWorkTogether() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        QVERIFY(QDir(stick.path()).mkdir(kPinName));
        Sticks s;
        BusySecrets files;
        App::Options o = options(s);
        o.runtime.fileOps = &files;
        o.integration.pinRereadSecondMs = 100;
        o.integration.securityWatchMs = 30;   // not 0 as options() has it: the look is on
        o.integration.securityRowWatchMs = 300;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        files.since.start();
        files.busy = true;
        QVERIFY(!a.rt->secrets().load().ok());
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->body(), strings::usbResetBody(false));
        QTRY_VERIFY(a.wall().state().securityFile);
        QVERIFY2(files.triesAt.size() >= 6, qPrintable(QString::number(files.triesAt.size())));   // two readers: at least the one reader's six
        QVERIFY(wall::noticeRowFor(a.wall().state()) == wall::NoticeRow::SecurityFile);
        key(a, Qt::Key_Escape);   // «لا»: the stick stays in
        QTRY_VERIFY(!prompt(a));
        files.busy = false;
        QTRY_VERIFY2(!a.wall().state().securityFile, "the row goes with the next look at the readable file");
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
    }

    /// L1 of the review: the row goes with the toast. The row is up (a damaged file, the slow look 10 minutes away); «نعم» replaces the file and the wall looks at
    /// once, so there is no moment where the toast says the PIN is gone and the row says the file cannot be read. And ONE chain of looks: a look made on the side
    /// restarts the same timer (a second chain would double the looks that follow).
    void theRowGoesWithTheToastWhenThePinIsReset() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        QVERIFY(QDir(stick.path()).mkdir(kPinName));
        writeAll(data.filePath(QStringLiteral("secrets.json")), "{ this is not json");
        Sticks s;
        App::Options o = options(s);
        o.integration.securityWatchMs = 20;
        o.integration.securityRowWatchMs = 600000;   // no look by the timer while the row shows
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.wall().state().securityFile);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->body(), strings::usbResetBody(false));
        pastTheGuard(prompt(a));
        pressYes(a);   // the body says every pairing goes: it opens on «لا» (ruling 759; row 27)
        QTRY_COMPARE(toastKey(a), QStringLiteral("pin-reset"));
        QVERIFY2(!a.wall().state().securityFile, "the row is gone when the toast is there");
        QVERIFY(wall::noticeRowFor(a.wall().state()) == wall::NoticeRow::None);
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
        QTRY_VERIFY(logOf(data.path()).contains("security file: readable again, the row is gone"));
        // one chain: from now on the look comes every 20 ms, not twice as often (the reset's own look is the first of them)
        const int before = a.integration->securityLooks();
        QTest::qWait(600);
        const int looks = a.integration->securityLooks() - before;
        QVERIFY2(looks >= 5 && looks <= 34, qPrintable(QStringLiteral("%1 looks in 0.6 s at 20 ms").arg(looks)));
    }

    /// UX-B6: a file that reads says nothing, at the start and later; and a file that was busy for a moment only never flashes the row.
    void aReadableSecurityFileSaysNothing() {
        QTemporaryDir data;
        seedConfig(data.path());
        BusySecrets files;
        App::Options o = App::defaults();
        o.runtime.fileOps = &files;
        o.integration.pinRereadSecondMs = 100;
        o.integration.securityWatchMs = 50;
        o.integration.securityRowWatchMs = 50;   // the slow look while the row shows (5 minutes in production) is as quick as the other here
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QVERIFY(!a.wall().state().securityFile);
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        bool ever = false;
        QTimer beat;
        connect(&beat, &QTimer::timeout, this, [&] { ever = ever || a.wall().state().securityFile; });
        beat.start(2);
        files.since.start();
        files.busy = true;
        QVERIFY(!a.rt->secrets().load().ok());
        QTest::qWait(250);    // the look and the first re-read are refused (four re-reads need a second); the row would come after about 1 s...
        files.busy = false;   // ...and the next finds the file
        QTest::qWait(1500);
        QVERIFY2(files.triesAt.size() >= 2, "the wall did look at the busy file");
        QVERIFY2(!ever, "a file that was only busy never showed the row");
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
    }

    /// Ruling 635 c: the open card says whether the stick has the name. The look goes through the worker, raises no question, and an answer that comes
    /// after the card closed or the stick left is dropped.
    void theCardSaysWhetherTheStickHasTheName() {
        QTemporaryDir data, named, plain;
        seedConfig(data.path());
        QVERIFY(QDir(named.path()).mkdir(kPinName));
        Sticks s;
        Worker worker;
        App::Options o = options(s);
        o.integration.update.runAsync = worker.fn();
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        shell::OverlayManager& ov = *a.win().overlays();
        *s.roots << named.path();
        QTRY_VERIFY(prompt(a));
        key(a, Qt::Key_Escape);   // «لا»: the stick stays in
        QTRY_VERIFY(!prompt(a));
        s.seen();   // the app looks at the stick once more when the question has gone; that look is not the one held below
        QVERIFY(ov.open(QString::fromLatin1(shell::ids::kSettings)));
        QCOMPARE(stickOnCard(a), settings::PinStick::None);
        // the look waits in the worker; the card is there and says nothing yet
        *worker.holdNext = true;
        QVERIFY(ov.open(QString::fromLatin1(shell::ids::kPinHelp)));
        QVERIFY(*worker.held);
        QTest::qWait(50);
        QCOMPARE(stickOnCard(a), settings::PinStick::None);
        (*worker.held)();
        QTRY_COMPARE(stickOnCard(a), settings::PinStick::Found);
        QVERIFY(!prompt(a));   // looking raises no question
        ov.forceClose(QString::fromLatin1(shell::ids::kPinHelp));
        QCOMPARE(stickOnCard(a), settings::PinStick::None);
        // closed before the answer came: dropped
        *worker.held = nullptr;
        *worker.holdNext = true;
        QVERIFY(ov.open(QString::fromLatin1(shell::ids::kPinHelp)));
        QVERIFY(*worker.held);
        ov.forceClose(QString::fromLatin1(shell::ids::kPinHelp));
        (*worker.held)();
        QTest::qWait(50);
        QCOMPARE(stickOnCard(a), settings::PinStick::None);
        // another stick, without the name; then none
        QVERIFY(ov.open(QString::fromLatin1(shell::ids::kPinHelp)));
        QTRY_COMPARE(stickOnCard(a), settings::PinStick::Found);
        *s.roots = QStringList{plain.path()};
        QTRY_COMPARE(stickOnCard(a), settings::PinStick::NoName);
        s.roots->clear();
        QTRY_COMPARE(stickOnCard(a), settings::PinStick::None);
        // the right one put in while the card is open: the question comes above the card, and the card says nothing beside it
        *s.roots << named.path();
        QTRY_VERIFY(prompt(a));
        QVERIFY(isOpen(a, shell::ids::kPinHelp));
        QCOMPARE(stickOnCard(a), settings::PinStick::None);
        key(a, Qt::Key_Escape);
        QTRY_COMPARE(stickOnCard(a), settings::PinStick::Found);
        // the stick leaves while the look is under way: its answer is about a stick that is gone
        ov.forceClose(QString::fromLatin1(shell::ids::kPinHelp));
        *worker.held = nullptr;
        *worker.holdNext = true;
        QVERIFY(ov.open(QString::fromLatin1(shell::ids::kPinHelp)));
        QVERIFY(*worker.held);
        s.roots->clear();
        s.seen();
        (*worker.held)();
        QTest::qWait(50);
        QCOMPARE(stickOnCard(a), settings::PinStick::None);
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
    }

    /// The card names the question as the question names itself.
    void theCardAndTheQuestionUseOneName() {
        QVERIFY(settings::str(settings::Str::PinHelpStep2).contains(strings::usbResetTitle()));
        QCOMPARE(QString::fromLatin1(settings::kPinResetName), kPinName);
    }

    /// After «نعم» nothing is left asking for a PIN that no longer exists, whichever prompt the person came from.
    void aResetClosesTheCardAndEveryPrompt_data() {
        QTest::addColumn<QString>("from");
        for (const char* id : {"settings", "settings.pin", "pairing", "quit"}) QTest::newRow(id) << QString::fromLatin1(id);
    }
    void aResetClosesTheCardAndEveryPrompt() {
        QFETCH(QString, from);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        QVERIFY(QDir(stick.path()).mkdir(kPinName));
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        shell::OverlayManager& ov = *a.win().overlays();
        if (from == QLatin1String("settings.pin")) {
            auto* screen = qobject_cast<settings::SettingsOverlay*>(ov.open(QString::fromLatin1(shell::ids::kSettings)));
            QVERIFY(screen);
            screen->submitGatePin(QStringLiteral("2468"));
            QTRY_VERIFY(!screen->isLocked());
            screen->setTab(settings::Tab::Phones);
            screen->activateRow(QStringLiteral("pin.change"));
        } else {
            QVERIFY(ov.open(from));
        }
        QCOMPARE(ov.top()->overlayId(), from);
        QVERIFY(ov.open(QString::fromLatin1(shell::ids::kPinHelp)));
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_COMPARE(toastKey(a), QStringLiteral("pin-reset"));
        QTRY_COMPARE(ov.count(), 0);
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
        QCOMPARE(a.exits, std::vector<int>());
    }

    /// Two sticks with the name: «نعم» to the first leaves nothing to ask about the second.
    void aSecondStickIsNotAskedAboutAfterYes() {
        QTemporaryDir data, one, two;
        seedConfig(data.path());
        QVERIFY(QDir(one.path()).mkdir(kPinName));
        QVERIFY(QDir(two.path()).mkdir(kPinName));
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        *s.roots << one.path();
        QTRY_VERIFY(prompt(a));
        *s.roots << two.path();
        QTRY_COMPARE(logOf(data.path()).count("usb pin marker: found"), 2);   // the second question waits behind the first
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_VERIFY(!prompt(a));
        QTest::qWait(100);
        QVERIFY(!prompt(a));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
    }

    /// The log says what happened on the way back, and holds neither the PIN nor the support contact.
    void theWayBackIsInTheLog() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        QVERIFY(QDir(stick.path()).mkdir(kPinName));
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->config().update([](config::Config& c) { c.supportContact = QStringLiteral("0551239876"); }).ok());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("90817263"), QString()).granted());
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        QVERIFY(ov.open(QString::fromLatin1(shell::ids::kSettings)));
        QVERIFY(ov.open(QString::fromLatin1(shell::ids::kPinHelp)));
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        *clock += UsbPrompt::kCloseAfterMs;
        ov.idleCheck();
        QTRY_VERIFY(logOf(data.path()).contains("usb pin question: closed by itself"));
        QTRY_VERIFY(logOf(data.path()).contains("pin help: name on the stick found"));
        for (const bool yes : {false, true}) {
            s.roots->clear();
            QTest::qWait(100);
            *s.roots << stick.path();
            QTRY_VERIFY(prompt(a));
            pastTheGuard(prompt(a));
            key(a, yes ? Qt::Key_Return : Qt::Key_Escape);
            QTRY_VERIFY(logOf(data.path()).contains(yes ? "usb pin question: yes" : "usb pin question: no"));
        }
        const QByteArray log = logOf(data.path());
        QVERIFY(log.contains("pin help: opened from settings"));
        QVERIFY(log.contains("usb pin reset: ok, phones kept"));
        QVERIFY(!log.contains("90817263"));
        QVERIFY(!log.contains("0551239876"));
    }

    /// Rulings 373, 374 (they amend ruling 146 for the USB question): a key or a mouse movement keeps the question open, however long the
    /// operator takes; after five minutes with neither it answers "no", exactly once, and closes. It never answers "yes" by itself, the panel
    /// under it keeps its own idle time, and the same stick asks again only when it is put in again.
    void aQuestionAnswersNoAfterFiveMinutesWithoutInput() {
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
        QSignalSpy spy(prompt(a), &UsbPrompt::answered);
        QCOMPARE(ov.idleTimeoutFor(prompt(a)), UsbPrompt::kCloseAfterMs);
        // twenty minutes at the question, with a key or a mouse movement every four: it stays
        for (int i = 0; i < 5; ++i) {
            *clock += UsbPrompt::kCloseAfterMs - 60 * 1000;
            if (i % 2 == 0) {
                key(a, Qt::Key_A);   // swallowed by the question, counted as input
            } else {
                QMouseEvent move(QEvent::MouseMove, QPointF(40 + i, 40), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(prompt(a), &move);
            }
            ov.idleCheck();
            QVERIFY(prompt(a));
            QVERIFY(spy.isEmpty());
        }
        // then nobody touches anything
        *clock += UsbPrompt::kCloseAfterMs - 1;
        ov.idleCheck();
        QVERIFY(prompt(a));
        QVERIFY(spy.isEmpty());
        *clock += 1;
        ov.idleCheck();
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);   // "no": the PIN stays
        QVERIFY(ov.isOpen(QString::fromLatin1(shell::ids::kSettings)));   // the panel's own ten minutes are not up
        // hours later: nothing more is answered and the stick left in asks nothing
        for (int i = 0; i < 3; ++i) {
            *clock += ov.idlePolicy().panelMs + ov.idlePolicy().retryMs;
            ov.idleCheck();
        }
        QTest::qWait(150);
        QVERIFY(!prompt(a));
        QCOMPARE(spy.size(), 1);
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
        QCOMPARE(a.exits, std::vector<int>());
        // taken out and put in again, it asks again
        s.roots->clear();
        QTest::qWait(100);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
    }
    /// Two questions from one stick (the PIN marker and a package): each gets its own five minutes from the moment it is on the screen, each
    /// answers "no" once, and nothing says "yes" without a person.
    void queuedQuestionsEachGetTheirOwnTime() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        const QByteArray exe("new mithnah.exe");
        const QJsonObject m = update::test::manifestObject(QStringLiteral("99.0.0"), QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), exe)});
        update::test::writePackage(stick.filePath(QStringLiteral("mithnah-99.0.0.mup")), m, {{QStringLiteral("app/mithnah.exe"), exe}});
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        auto answers = std::make_shared<QList<bool>>();
        QStringList titles;
        *s.roots << stick.path();
        for (int n = 0; n < 2; ++n) {
            QTRY_VERIFY(prompt(a));
            QPointer<UsbPrompt> p = prompt(a);
            QVERIFY(!titles.contains(p->title()));
            titles << p->title();
            connect(p, &UsbPrompt::answered, this, [answers](bool yes) { answers->append(yes); });
            *clock += 2 * 60 * 1000;   // the time the earlier question took does not count for this one
            ov.idleCheck();
            *clock += UsbPrompt::kCloseAfterMs - 2 * 60 * 1000 - 1;
            ov.idleCheck();
            QCOMPARE(prompt(a), p.data());
            QCOMPARE(answers->size(), n);
            *clock += 1;
            ov.idleCheck();
            QCOMPARE(answers->size(), n + 1);
            QVERIFY(!ov.isOpen(QString::fromLatin1(UsbPrompt::kId)) || prompt(a) != p.data());
            QTRY_VERIFY(p.isNull());
        }
        QTest::qWait(150);
        QVERIFY(!prompt(a));
        QCOMPARE(*answers, (QList<bool>{false, false}));
        QVERIFY(titles.at(1).contains(QStringLiteral("99.0.0")));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
        QVERIFY(a.integration->updates()->status().phase != settings::UpdateStatus::Phase::Ready);
    }
    /// The large «نعم» and «لا» buttons take the mouse; the keys stand beside them by their Arabic names. A click on «نعم» in the first second
    /// after the card appeared is not taken as an answer.
    void eachButtonAnswersWithTheMouse_data() {
        QTest::addColumn<bool>("yes");
        QTest::newRow("نعم") << true;
        QTest::newRow("لا") << false;
    }
    void eachButtonAnswersWithTheMouse() {
        QFETCH(bool, yes);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        QTest::qWait(100);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QPointer<UsbPrompt> p = prompt(a);
        auto clock = std::make_shared<qint64>(5000);
        p->setGuardClock([clock] { return *clock; });   // the guard counts from now, on the test's clock
        QSignalSpy spy(p.data(), &UsbPrompt::answered);
        QVERIFY(!p->yesButton().isEmpty() && !p->noButton().isEmpty());
        QVERIFY(p->yesButton().left() > p->noButton().left());   // right to left: «نعم» at the right
        QVERIFY(p->rect().contains(p->yesButton()) && p->rect().contains(p->noButton()));
        if (yes) {   // too soon after the card appeared: the click is ignored, up to the last millisecond of the guard
            QTest::mouseClick(p.data(), Qt::LeftButton, Qt::NoModifier, p->yesButton().center());
            *clock += UsbPrompt::kClickGuardMs - 1;
            QTest::mouseClick(p.data(), Qt::LeftButton, Qt::NoModifier, p->yesButton().center());
            QCoreApplication::processEvents();
            QVERIFY(p);
            QCOMPARE(prompt(a), p.data());
            QVERIFY(spy.isEmpty());
            *clock += 1;
        }
        QTest::mouseClick(p.data(), Qt::LeftButton, Qt::NoModifier, (yes ? p->yesButton() : p->noButton()).center());
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), yes);
        QCOMPARE(a.rt->secrets().pinState(), yes ? security::PinState::NotSet : security::PinState::Set);
    }
    /// Ruling 144's bound: quitting while a USB question is on the screen ends within 2 s and answers nothing.
    void quittingDuringAQuestionDoesNotWait() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        auto a = std::make_unique<App>(full_.path(), data.path(), options(s));
        QVERIFY(a->settled());
        QVERIFY(a->rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        QTest::qWait(100);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(*a));
        QSignalSpy spy(prompt(*a), &UsbPrompt::answered);
        QElapsedTimer t;
        t.start();
        a->win().quitNow(0);
        QCOMPARE(a->exits, std::vector<int>{0});
        QCOMPARE(a->rt->secrets().pinState(), security::PinState::Set);
        a.reset();   // the runtime and the integration go, as at the end of main()
        QVERIFY2(t.elapsed() < 2000, qPrintable(QString::number(t.elapsed())));
        for (const QList<QVariant>& args : spy) QVERIFY(!args.at(0).toBool());   // never "yes" on the way out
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
        pastTheGuard(prompt(a));
        pressYes(a);   // the body says every pairing goes: it opens on «لا» (ruling 759; row 27)
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
    }
    /// Ruling 635(a): the question says what «نعم» removes. A usable store loses the PIN only; one that cannot be used is deleted whole, with
    /// every pairing, so there the question warns of it and never promises that the phones stay.
    /// Before the change: one body for all, and it promises the phones; every row fails, the last two on a false promise.
    void theResetQuestionSaysWhatGoes_data() {
        QTest::addColumn<QByteArray>("secrets");
        QTest::addColumn<QString>("body");
        const QString all = QStringLiteral("على الفلاش طلب إزالة الرقم السري، وتعذّرت قراءة ملف الأمان. إن اخترت «نعم» يُزال الرقم السري وإقران كل الجوالات، وتبقى الإعدادات.");
        QTest::newRow("usable") << QByteArray()
                                << QStringLiteral("على الفلاش طلب إزالة الرقم السري. إن اخترت «نعم» يُزال الرقم السري، وتبقى الإعدادات والجوالات المقترنة.");
        QTest::newRow("damaged") << QByteArray("{ not json") << all;
        QTest::newRow("written by a newer version") << QByteArray("{\"schema\":2}") << all;
    }
    void theResetQuestionSaysWhatGoes() {
        QFETCH(QByteArray, secrets);
        QFETCH(QString, body);
        const bool usable = secrets.isEmpty();
        QTemporaryDir data, stick;
        seedConfig(data.path());
        if (!usable) writeAll(data.filePath(QStringLiteral("secrets.json")), secrets);
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        if (usable) {
            QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
            QVERIFY(a.rt->secrets().addDevice(QStringLiteral("جوال الإمام")).ok());
        }
        QCOMPARE(a.rt->secrets().pinState(), usable ? security::PinState::Set : security::PinState::Unavailable);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->body().contains(QStringLiteral("الجوالات المقترنة")), usable);   // the promise
        QCOMPARE(prompt(a)->body(), body);
        QCOMPARE(prompt(a)->focusNow() == UsbPrompt::Focus::No, !usable);   // ruling 759: a body that warns of the pairings does not open on «نعم» (row 27)
        pastTheGuard(prompt(a));
        pressYes(a);   // where the body says every pairing goes it opens on «لا» (ruling 759; row 27)
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
        QCOMPARE(a.rt->secrets().devices().size(), usable ? 1 : 0);   // as the body said
    }
    /// Row 27 of 1.0.4 (rulings 759, 797): the reset question whose body says that every pairing goes opens with the border on «لا». Enter past the
    /// guard answers «لا» there and removes nothing; asked again, the right arrow brings the border to «نعم» and then Enter removes.
    /// Before the change every reset question opened on «نعم», and the first Enter deleted the file with every pairing.
    void theResetThatRemovesEveryPairingOpensOnNo() {
        const QByteArray damaged("{ not json");
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("secrets.json")), damaged);
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Unavailable);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->body(), strings::usbResetBody(false));
        QVERIFY(prompt(a)->focusNow() == UsbPrompt::Focus::No);
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_VERIFY(!prompt(a));
        QTRY_VERIFY(logOf(data.path()).contains("usb pin question: no"));
        QCOMPARE(readAll(data.filePath(QStringLiteral("secrets.json"))), damaged);
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Unavailable);
        QVERIFY(toastKey(a) != QLatin1String("pin-reset"));
        s.roots->clear();
        QTest::qWait(100);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QVERIFY(prompt(a)->focusNow() == UsbPrompt::Focus::No);
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Right);
        QVERIFY(prompt(a)->focusNow() == UsbPrompt::Focus::Yes);
        key(a, Qt::Key_Return);
        QTRY_COMPARE(toastKey(a), QStringLiteral("pin-reset"));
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
        pastTheGuard(prompt(a));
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
    /// Ruling 895 (the owner: «ما ابيها تطلع لا قبل الصلاة بساعة ولا بعدها بساعة»): within an hour of a prayer the wall shows, a stick with an update asks
    /// nothing, says nothing and writes one line in the log. Asr and isha are not on the wall and do not count.
    void noUpdateQuestionWithinTheHour_data() {
        QTest::addColumn<QString>("prayer");
        QTest::addColumn<int>("minutes");
        QTest::addColumn<bool>("asked");
        for (const QString& p : {QStringLiteral("fajr"), QStringLiteral("dhuhr"), QStringLiteral("maghrib")})
            for (const int m : {-61, -59, 0, 59, 61})
                QTest::newRow(qPrintable(p + QLatin1Char(' ') + QString::number(m))) << p << m << (m < -60 || m > 60);
        QTest::newRow("asr") << QStringLiteral("asr") << 0 << true;
    }
    void noUpdateQuestionWithinTheHour() {
        QFETCH(QString, prayer);
        QFETCH(int, minutes);
        QFETCH(bool, asked);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = options(s);
        o.now = prayerOn12December(data.path(), prayer) + minutes * qint64(60000);
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        if (asked) {
            QTRY_VERIFY(prompt(a));
            QCOMPARE(prompt(a)->body(), strings::usbUpdateBody());
            QCOMPARE(logOf(data.path()).count("usb update not asked"), 0);
            return;
        }
        QTRY_COMPARE(logOf(data.path()).count("usb update not asked"), 1);
        QTest::qWait(200);
        QVERIFY(!prompt(a));
        QVERIFY(!a.win().toasts()->isShowing());
        QVERIFY(!a.integration->updates()->staged());
        a.clock.advanceMs((61 - minutes) * qint64(60000));   // the hour is over: nothing comes by itself, the next insertion asks
        QTest::qWait(200);
        QVERIFY(!prompt(a));
        s.roots->clear();
        s.seen();
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
    }
    /// Ruling 895: why a file was refused is not said in the hour either, and it is not remembered as said.
    void noRefusalToastWithinTheHour() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putRefused(stick.path(), update::errors::kBadSignature);
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        o.now = prayerOn12December(data.path(), QStringLiteral("dhuhr"));
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        QTRY_COMPARE(refusalsLogged(data.path()), 1);
        QTest::qWait(200);
        QVERIFY(!a.win().toasts()->isShowing());
        QVERIFY(!QFile::exists(data.filePath(QStringLiteral("usb-refused.txt"))));
        a.clock.advanceMs(61 * qint64(60000));
        s.roots->clear();
        s.seen();
        *s.roots << stick.path();
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kBadSignature));
    }
    /// Ruling 895: a stick left in, and the power comes back at prayer time: the start asks nothing.
    void aStickLeftInAsksNothingAtAStartWithinTheHour() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = options(s);
        o.now = prayerOn12December(data.path(), QStringLiteral("maghrib")) + 5 * qint64(60000);
        *s.roots << stick.path();
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_COMPARE(logOf(data.path()).count("usb update not asked"), 1);
        QTest::qWait(200);
        QVERIFY(!prompt(a));
        QVERIFY(!a.win().toasts()->isShowing());
    }
    /// Ruling 895: somebody who is locked out is asked at any hour; the update on the same stick is not, also when the hour begins while it waits behind
    /// the first question.
    void thePinQuestionIgnoresTheHour_data() {
        QTest::addColumn<int>("minutes");
        QTest::newRow("at dhuhr") << 0;
        QTest::newRow("the hour begins meanwhile") << -61;
    }
    void thePinQuestionIgnoresTheHour() {
        QFETCH(int, minutes);
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = options(s);
        o.now = prayerOn12December(data.path(), QStringLiteral("dhuhr")) + minutes * qint64(60000);
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->title(), strings::usbResetTitle());
        a.clock.advanceMs(2 * qint64(60000));
        key(a, Qt::Key_Escape);
        QTRY_COMPARE(logOf(data.path()).count("usb update not asked"), 1);
        QTest::qWait(200);
        QVERIFY(!prompt(a));
    }
    /// Ruling 895: a question that is open when the hour begins is not taken away from the person answering it.
    void anOpenQuestionStaysIntoTheHour() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = options(s);
        o.now = prayerOn12December(data.path(), QStringLiteral("dhuhr")) - 61 * qint64(60000);
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        sayYes(a, s, stick.path(), [&] {
            a.clock.advanceMs(2 * qint64(60000));
            s.seen();
            QVERIFY(prompt(a));
        });
        QTRY_VERIFY(a.integration->updates()->staged());
    }
    /// The acceptance runs' switch shows no question, so the hour does not hold it back.
    void theTestSwitchIsNotGated() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = options(s);
        o.now = prayerOn12December(data.path(), QStringLiteral("dhuhr"));
        o.integration.answerUsbQuestionsYes = true;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        QTRY_VERIFY(a.integration->updates()->staged());
    }
    /// The whole card (the buttons and the key names under them included) stays inside the window at every text size the settings offer, at
    /// the two smallest sizes of the order, with each of the texts.
    void theCardFitsAtEveryTextSize() {
        QTemporaryDir data;
        seedConfig(data.path());
        Sticks s;
        App a(full_.path(), data.path(), options(s));   // the bundled fonts, as on the wall
        QVERIFY(a.settled());
        const QVector<QPair<QString, QString>> texts = {
            {strings::usbUpdateTitle(text::ltrIsolate(QStringLiteral("10.20.30"))), strings::usbUpdateBody()},
            {strings::usbUpdateTitle(text::ltrIsolate(QStringLiteral("10.20.30"))), strings::usbUpdateBody(update::ClockHold::Unset)},
            {strings::usbUpdateTitle(text::ltrIsolate(QStringLiteral("10.20.30"))), strings::usbUpdateBody(update::ClockHold::LostAtRestart)},
            {strings::usbResetTitle(), strings::usbResetBody(true)},
            {strings::usbResetTitle(), strings::usbResetBody(false)}};
        for (const QString& textSize : {QStringLiteral("normal"), QStringLiteral("large"), QStringLiteral("x-large")}) {
            theme::ThemeController theme;
            theme.setTextSize(textSize);
            for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                for (const auto& t : texts) {
                    // rulings 759, 763: the two bodies that warn open on «لا» (the unset clock; the reset that removes every pairing, row 27)
                    const bool opensOnNo = t.second == strings::usbUpdateBody(update::ClockHold::Unset) || t.second == strings::usbResetBody(false);
                    UsbPrompt p(&theme, t.first, t.second, opensOnNo ? UsbPrompt::Focus::No : UsbPrompt::Focus::Yes);
                    p.resize(size);
                    const QString what = textSize + QLatin1Char(' ') + QString::number(size.width());
                    QVERIFY2(p.rect().contains(p.cardRect()), qPrintable(what));
                    QVERIFY2(p.cardRect().contains(p.yesButton()) && p.cardRect().contains(p.noButton()), qPrintable(what));
                    QVERIFY2(p.yesButton().height() >= 44 && p.noButton().height() >= 44, qPrintable(what));   // large targets
                    if (!opensOnNo) continue;
                    // ruling 763: one line under «نعم» with either focus, and the card does not move when the focus does
                    text::TextStyle keyStyle = text::uiStyle(static_cast<int>(theme.metrics(size).textPx(theme::type::kSmall)), theme.palette().textSecondary);
                    keyStyle.align = Qt::AlignHCenter;
                    pastTheGuard(&p);
                    const QRect card = p.cardRect();
                    const QString onNo = p.yesKeys();
                    QVERIFY2(text::layoutText(onNo, keyStyle, p.yesButton().width()).lineCount() == 1, qPrintable(what + QLatin1Char(' ') + onNo));
                    // the short form only where the full one needs a second line
                    const QString full = strings::usbArrowThen(keyNameAr(Qt::Key_Right), keyNameAr(Qt::Key_Return));
                    QCOMPARE(onNo == full, text::layoutText(full, keyStyle, p.yesButton().width()).lineCount() == 1);
                    press(p, Qt::Key_Right);
                    QVERIFY2(text::layoutText(p.yesKeys(), keyStyle, p.yesButton().width()).lineCount() == 1, qPrintable(what));
                    QCOMPARE(p.cardRect(), card);
                }
            }
        }
    }
    /// The place confirmation (rulings 193, 202) holds every idle close, the USB question's too: while it is open the question does not answer
    /// by itself, however long; once it goes, the question answers "no" at the manager's first retry (within a minute), not five minutes on.
    void thePlaceConfirmationHoldsTheQuestion() {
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
        // a stand-in under the confirmation's id: the integration's blocker looks at the id only
        QVERIFY(ov.open(new shell::Overlay(QString::fromLatin1(place_confirm::ids::kPlaceConfirm), shell::level::kModal, &a.win())));
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QSignalSpy spy(prompt(a), &UsbPrompt::answered);
        for (int i = 0; i < 3; ++i) {   // fifteen minutes and more with nobody at the keyboard
            *clock += UsbPrompt::kCloseAfterMs + ov.idlePolicy().retryMs;
            ov.idleCheck();
            QVERIFY(prompt(a));
            QVERIFY(spy.isEmpty());
        }
        ov.forceClose(QString::fromLatin1(place_confirm::ids::kPlaceConfirm));   // its 60 s expiry: no input
        QVERIFY(!ov.isOpen(QString::fromLatin1(place_confirm::ids::kPlaceConfirm)));
        *clock += ov.idlePolicy().retryMs - 1;   // the last blocked check asked again a minute after it
        ov.idleCheck();
        QVERIFY(prompt(a));
        QVERIFY(spy.isEmpty());
        *clock += 1;   // that retry: the question's own five minutes are long over
        ov.idleCheck();
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
    }
    /// A paired phone that proposes a location again and again (60 s on the wall, then 60 s suppressed, ruling 202) cannot keep the USB
    /// question: it answers "no" at most five minutes plus one retry after the last real input, even when the deadline falls inside a proposal.
    void aPhoneProposingAgainAndAgainDoesNotHoldTheQuestion() {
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
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QSignalSpy spy(prompt(a), &UsbPrompt::answered);
        *clock += 20 * 1000;
        key(a, Qt::Key_A);   // the last real input
        const qint64 last = *clock;
        constexpr qint64 sec = 1000;
        const QString id = QString::fromLatin1(place_confirm::ids::kPlaceConfirm);
        // the proposals: from last + 30 s, 60 s open and 60 s closed, over and over; one of them covers last + 5 minutes
        const auto openAt = [&](qint64 t) {
            const qint64 r = t - (last + 30 * sec);
            return r >= 0 && r % (120 * sec) < 60 * sec;
        };
        const auto at = [&](qint64 t) {
            *clock = t;
            const bool want = openAt(t);
            if (want && !ov.isOpen(id)) ov.open(new shell::Overlay(id, shell::level::kModal, &a.win()));
            if (!want && ov.isOpen(id)) ov.forceClose(id);   // its expiry: no input
            ov.idleCheck();
        };
        const qint64 deadline = last + UsbPrompt::kCloseAfterMs;
        QVERIFY(openAt(deadline));
        int opened = 0;
        for (qint64 t = last + 10 * sec; t <= deadline; t += 10 * sec) {
            const bool wasOpen = ov.isOpen(id);
            at(t);
            if (!wasOpen && ov.isOpen(id)) ++opened;
            QVERIFY(prompt(a));
            QVERIFY(spy.isEmpty());
        }
        QVERIFY(opened >= 2);   // the question did see the phone's proposals come and go
        QVERIFY(ov.isOpen(id));   // held at its deadline
        for (qint64 t = deadline + 10 * sec; spy.isEmpty() && t <= deadline + ov.idlePolicy().retryMs; t += 10 * sec) at(t);
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), false);
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
    }
    /// Ruling 435: Enter answers on its release, after a fresh press that came a second or more after the card appeared; auto-repeat never
    /// answers. An Enter held through the first question's answer therefore never answers the second one, and neither does a quick press
    /// in the second's first second. Esc stays immediate.
    void aHeldEnterDoesNotAnswerTheNextQuestion() {
        QTemporaryDir data, stick;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        const QByteArray exe("new mithnah.exe");
        const QJsonObject m = update::test::manifestObject(QStringLiteral("99.0.0"), QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), exe)});
        update::test::writePackage(stick.filePath(QStringLiteral("mithnah-99.0.0.mup")), m, {{QStringLiteral("app/mithnah.exe"), exe}});
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        auto send = [&](QEvent::Type type, bool autoRepeat) {
            QWidget* target = QApplication::focusWidget() ? QApplication::focusWidget() : &a.win();
            QKeyEvent e(type, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"), autoRepeat);
            QApplication::sendEvent(target, &e);
        };
        auto answers = std::make_shared<QList<bool>>();
        *s.roots << stick.path();
        // the first question: the PIN marker
        QTRY_VERIFY(prompt(a));
        QPointer<UsbPrompt> first = prompt(a);
        QVERIFY(first->title() == strings::usbResetTitle());
        connect(first.data(), &UsbPrompt::answered, this, [answers](bool yes) { answers->append(yes); });
        pastTheGuard(first);
        send(QEvent::KeyPress, false);   // the key goes down ...
        for (int i = 0; i < 5; ++i) {     // ... and is held: auto-repeat
            send(QEvent::KeyRelease, true);
            send(QEvent::KeyPress, true);
        }
        QCoreApplication::processEvents();
        QVERIFY(first);
        QVERIFY(answers->isEmpty());     // nothing until it is let go
        send(QEvent::KeyRelease, false);
        QCOMPARE(*answers, QList<bool>{true});
        QTRY_COMPARE(a.rt->secrets().pinState(), security::PinState::NotSet);
        // the second question: the package. The same Enter pressed again at once, and held, then let go
        QTRY_VERIFY(prompt(a) && prompt(a)->title().contains(QStringLiteral("99.0.0")));
        QPointer<UsbPrompt> second = prompt(a);
        auto clock = std::make_shared<qint64>(0);
        second->setGuardClock([clock] { return *clock; });
        connect(second.data(), &UsbPrompt::answered, this, [answers](bool yes) { answers->append(yes); });
        for (int i = 0; i < 5; ++i) {   // auto-repeat of a key still down, past the guard as well
            send(QEvent::KeyPress, true);
            send(QEvent::KeyRelease, true);
            *clock += UsbPrompt::kClickGuardMs / 2;
        }
        send(QEvent::KeyRelease, false);   // let go: there was no fresh press for this card
        *clock = UsbPrompt::kClickGuardMs - 1;
        send(QEvent::KeyPress, false);     // a fresh press, but in the card's first second
        send(QEvent::KeyRelease, false);
        QCoreApplication::processEvents();
        QVERIFY(second);
        QCOMPARE(prompt(a), second.data());
        QCOMPARE(*answers, QList<bool>{true});
        key(a, Qt::Key_Escape);   // Esc: at once
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(*answers, (QList<bool>{true, false}));
        QVERIFY(a.integration->updates()->status().phase != settings::UpdateStatus::Phase::Ready);
    }

    // ---- UX-D7: a refused package says why (rulings 567-569) ----

    /// A stick put in while the app runs: one toast with the reason and what to do, no question.
    /// On 3842c20: no toast, for every row.
    void aBadStickSaysWhy_data() {
        QTest::addColumn<QString>("code");
        for (const char* c : {update::errors::kNotAPackage, update::errors::kHashMismatch, update::errors::kWrongBase, update::errors::kUnsigned,
                              update::errors::kBadSignature, update::errors::kBadVersion, update::errors::kNotNewer})
            QTest::newRow(c) << QString::fromLatin1(c);
    }
    void aBadStickSaysWhy() {
        QFETCH(QString, code);
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putRefused(stick.path(), qPrintable(code));
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        const auto before = stickFiles(stick.path());
        *s.roots << stick.path();
        QTRY_COMPARE(toastKey(a), code);
        QVERIFY(!prompt(a));
        const shell::ToastSpec& t = *a.win().toasts()->current();
        QCOMPARE(t.hint, errors::describe(code.toStdString()).hint);
        const bool fault = code != QLatin1String(update::errors::kNotNewer);
        QCOMPARE(t.kind, fault ? shell::ToastSpec::Kind::Error : shell::ToastSpec::Kind::Info);
        QCOMPARE(t.footer.isEmpty(), !fault);   // the support number only where somebody has to be called
        QCOMPARE(t.durationMs, shell::ErrorPresenter::readingTimeMs(t.title, t.hint, t.footer));
        QCOMPARE(stickFiles(stick.path()), before);
        QCOMPARE(a.exits, std::vector<int>());
        // taken out and put in again, it answers again, however often
        a.win().toasts()->dismissCurrent();
        s.roots->clear();
        QTest::qWait(100);
        *s.roots << stick.path();
        QTRY_COMPARE(toastKey(a), code);
    }
    /// The barred version can be OLDER than the one that runs: 1.0.3 was rolled back, 1.0.4 went in fine, then the old 1.0.3 stick comes back
    /// (the bar is checked before "not newer", and nothing lifts it). The words must be true there too: nothing about a previous version.
    /// On 3842c20: no toast. On 14fb255: the hint says that the app runs the previous version.
    void aBarredVersionOlderThanTheInstalledOne() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("1.0.3"));
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        o.integration.update.installed = Version{1, 0, 4};
        update::test::writeTreeFile(root.path(), QStringLiteral("update/bad-versions.txt"), "mithnah-bad-versions 1\n1.0.3\n");
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kBadVersion));
        const QString hint = a.win().toasts()->current()->hint;
        QVERIFY(!hint.contains(QStringLiteral("السابق")));
        QVERIFY(hint.startsWith(QStringLiteral("لم يُثبَّت شيء.")));
        QVERIFY(!prompt(a));
    }
    /// A stick that is not about us raises nothing: documents, other programs' .mup files, empty ones, the shadow files of macOS.
    /// On 3842c20: the log line is missing there; the silence itself is a guard (it fails when the "ours" rule is taken out of refusalToAnnounce).
    void anUnrelatedStickIsSilent() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah.docx")), "a letter");
        writeAll(stick.filePath(QStringLiteral("music.mup")), "not a zip");
        writeAll(stick.filePath(QStringLiteral("empty.mup")), "");
        writeAll(stick.filePath(QStringLiteral("._Mithnah-99.0.0-full.mup")), "shadow");
        update::test::writeZip(stick.filePath(QStringLiteral("project.mup")), {{"song.txt", "la"}});
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        QTRY_VERIFY(refusalsLogged(data.path()) >= 2);   // it was looked at: music.mup and project.mup
        QTest::qWait(200);
        QVERIFY(!a.win().toasts()->isShowing());
        QVERIFY(!prompt(a));
        QVERIFY(!QFile::exists(data.filePath(QStringLiteral("usb-refused.txt"))));
    }
    /// What an interrupted copy leaves: our name, no bytes.
    /// On 3842c20: the scan skips an empty file, so there is no toast.
    void anEmptyCopyIsDamaged() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("Mithnah-99.0.0-full.mup")), "");
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kNotAPackage));
    }
    /// Already in at the start: a bad file speaks; "not newer" (the stick of the last successful update, forgotten) and "failed here before"
    /// do not.
    /// On 3842c20: the refusal is neither logged nor said.
    void aStickThatWasThereAtTheStart_data() {
        QTest::addColumn<QString>("code");
        QTest::addColumn<bool>("speaks");
        QTest::newRow("damaged") << QString::fromLatin1(update::errors::kHashMismatch) << true;
        QTest::newRow("wrong base") << QString::fromLatin1(update::errors::kWrongBase) << true;
        QTest::newRow("unsigned") << QString::fromLatin1(update::errors::kUnsigned) << true;
        QTest::newRow("failed here") << QString::fromLatin1(update::errors::kBadVersion) << false;
        QTest::newRow("not newer") << QString::fromLatin1(update::errors::kNotNewer) << false;
    }
    void aStickThatWasThereAtTheStart() {
        QFETCH(QString, code);
        QFETCH(bool, speaks);
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putRefused(stick.path(), qPrintable(code));
        Sticks s;
        *s.roots << stick.path();
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_COMPARE(refusalsLogged(data.path()), 1);
        if (speaks) {
            QTRY_COMPARE(toastKey(a), code);
        } else {
            QTest::qWait(200);
            QVERIFY(!a.win().toasts()->isShowing());
        }
    }
    /// Ruling 569: a bad stick left in is announced once, not after every power cut. A different file is announced, and the same stick put in
    /// while the app runs always speaks. What is kept holds no name and nothing from inside the file.
    /// On 3842c20: the first start has no toast.
    void aBadStickLeftInSpeaksOnce() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putRefused(stick.path(), update::errors::kBadSignature);
        Sticks s;
        *s.roots << stick.path();
        const QString key = QString::fromLatin1(update::errors::kBadSignature);
        {
            App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
            QVERIFY(a.settled());
            QTRY_COMPARE(toastKey(a), key);
        }
        const QByteArray kept = readAll(data.filePath(QStringLiteral("usb-refused.txt")));
        const auto marks = update::parseUsbMarks(kept);
        QVERIFY(marks.has_value());
        QCOMPARE(marks->size(), 1);
        QVERIFY(!kept.contains("99.0.0") && !kept.toLower().contains(".mup"));
        {   // the power came back: logged, not said
            App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
            QVERIFY(a.settled());
            QTRY_COMPARE(refusalsLogged(data.path()), 2);
            QTest::qWait(200);
            QVERIFY(!a.win().toasts()->isShowing());
            s.roots->clear();   // taken out and put in by somebody: said
            QTest::qWait(100);
            *s.roots << stick.path();
            QTRY_COMPARE(toastKey(a), key);
        }
        QVERIFY(QFile::remove(stick.filePath(QStringLiteral("Mithnah-99.0.0-full.mup"))));
        putRefused(stick.path(), update::errors::kHashMismatch);   // the same name, another file
        {
            App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
            QVERIFY(a.settled());
            QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kHashMismatch));
        }
    }
    /// A memory that cannot be read costs a repeated message, never a missing one.
    /// On 3842c20: no toast.
    void aBrokenMemoryStillSpeaks() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("usb-refused.txt")), "garbage");
        putRefused(stick.path(), update::errors::kUnsigned);
        Sticks s;
        *s.roots << stick.path();
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kUnsigned));
        QVERIFY(update::parseUsbMarks(readAll(data.filePath(QStringLiteral("usb-refused.txt")))).has_value());
    }
    /// A memory that a later version of the app wrote is left as it is; until then the message repeats.
    /// On 3842c20: no toast. On 14fb255: the file is replaced.
    void aLaterMemoryIsLeftAlone() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        const QByteArray later("mithnah-usb-refused 2\nsomething new\n");
        writeAll(data.filePath(QStringLiteral("usb-refused.txt")), later);
        putRefused(stick.path(), update::errors::kUnsigned);
        Sticks s;
        *s.roots << stick.path();
        for (int start = 0; start < 2; ++start) {
            App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
            QVERIFY(a.settled());
            QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kUnsigned));
            QCOMPARE(readAll(data.filePath(QStringLiteral("usb-refused.txt"))), later);
        }
    }
    /// A memory that cannot be written (here: a folder has its name): said at every start, and the log says why. On 3842c20: no toast.
    void anUnwritableMemoryStillSpeaks() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        QVERIFY(QDir().mkpath(data.filePath(QStringLiteral("usb-refused.txt"))));
        putRefused(stick.path(), update::errors::kUnsigned);
        Sticks s;
        *s.roots << stick.path();
        for (int start = 1; start <= 2; ++start) {
            App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
            QVERIFY(a.settled());
            QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kUnsigned));
            QTRY_COMPARE(readAll(data.filePath(QStringLiteral("logs/mithnah.log"))).count("usb refusal not remembered: "), start);
        }
    }
    /// A file that is there and cannot be opened: 9101, "take it out and put it in again". On 3842c20: no toast.
    void aFileThatCannotBeOpenedSaysSo() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        const QString package = putPackage(stick.path(), QStringLiteral("99.0.0"));
#ifdef Q_OS_WIN
        const HANDLE lock = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(package).utf16()), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(lock != INVALID_HANDLE_VALUE);
        struct Unlock { HANDLE h; ~Unlock() { CloseHandle(h); } } unlock{lock};
#else
        QVERIFY(QFile::setPermissions(package, QFile::Permissions()));
        if (QFile(package).open(QIODevice::ReadOnly)) QSKIP("root opens every file; Windows runs this one");
#endif
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kOpenFailed));
        QVERIFY(!prompt(a));
    }
    /// At the start a refusal waits for the toast that is up, and counts as announced only once it is said. Its stick taken out meanwhile:
    /// nothing is said, and the next start speaks. On 3842c20: never a toast. On 14fb255 the second row speaks about a stick that is gone.
    void anAtStartRefusalWaitsBehindAnotherToast_data() {
        QTest::addColumn<bool>("pulled");
        QTest::newRow("left in") << false;
        QTest::newRow("taken out") << true;
    }
    void anAtStartRefusalWaitsBehindAnotherToast() {
        QFETCH(bool, pulled);
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putRefused(stick.path(), update::errors::kUnsigned);
        Sticks s;
        *s.roots << stick.path();
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        shell::ToastSpec other;
        other.key = QStringLiteral("other-news");
        other.title = QStringLiteral("خبر آخر");
        other.durationMs = 60 * 1000;
        a.win().toasts()->post(other);
        QVERIFY(a.settled());
        QTRY_COMPARE(refusalsLogged(data.path()), 1);
        if (pulled) s.roots->clear();
        QTest::qWait(200);
        QCOMPARE(toastKey(a), other.key);
        QVERIFY(!QFile::exists(data.filePath(QStringLiteral("usb-refused.txt"))));
        a.win().toasts()->dismissCurrent();
        if (pulled) {
            QTest::qWait(200);
            QVERIFY(!a.win().toasts()->isShowing());
            QVERIFY(!QFile::exists(data.filePath(QStringLiteral("usb-refused.txt"))));
        } else {
            QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kUnsigned));
            QTRY_VERIFY(QFile::exists(data.filePath(QStringLiteral("usb-refused.txt"))));
        }
    }
    /// A stick pulled while it is being looked at: the result comes when the drive is gone, and is logged only.
    /// On 3842c20: no log line. On 14fb255: a toast about a stick that is gone.
    void aStickPulledDuringTheLookIsSilent() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putRefused(stick.path(), update::errors::kUnsigned);
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        auto holdNext = std::make_shared<bool>(false);
        auto held = std::make_shared<std::function<void()>>();
        o.integration.update.runAsync = [holdNext, held](std::function<void()> work) {
            if (!*holdNext) return work();
            *holdNext = false;
            *held = std::move(work);
        };
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *holdNext = true;
        *s.roots << stick.path();
        QTRY_VERIFY(*held);
        s.roots->clear();
        QTest::qWait(200);
        (*held)();   // the files are still readable here: only the watch knows that the drive went
        QTRY_COMPARE(refusalsLogged(data.path()), 1);
        QTest::qWait(200);
        QVERIFY(!a.win().toasts()->isShowing());
    }
    /// Seventeen packages that are not newer: the look stopped before the last one, so the wall does not claim to be up to date.
    /// On 3842c20: no log line. On 14fb255: the "up to date" message.
    void tooManyPackagesNeverMeanUpToDate() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        for (int i = 1; i <= 17; ++i) putPackage(stick.path(), QStringLiteral("0.%1.0").arg(i));
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        QTRY_COMPARE(readAll(data.filePath(QStringLiteral("logs/mithnah.log"))).count("usb scan stopped at 16 packages on one drive"), 1);
        QTest::qWait(200);
        QVERIFY(!a.win().toasts()->isShowing());
        QVERIFY(!prompt(a));
    }
    /// A good package beside a bad one: only the question. It also takes away the message about the stick before it.
    /// On 3842c20: the first stick has no toast; the question itself is as before.
    void aGoodPackageSilencesTheRest() {
        QTemporaryDir data, bad, good, root;
        seedConfig(data.path());
        putRefused(bad.path(), update::errors::kNotAPackage);
        putPackage(good.path(), QStringLiteral("99.1.0"));
        putRefused(good.path(), update::errors::kNotAPackage);
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << bad.path();
        QTRY_VERIFY(a.win().toasts()->isShowing());
        *s.roots = QStringList{good.path()};
        QTRY_VERIFY(prompt(a));
        QVERIFY(prompt(a)->title().contains(QStringLiteral("99.1.0")));
        QVERIFY(!a.win().toasts()->isShowing());
        key(a, Qt::Key_Escape);
        QTRY_VERIFY(!prompt(a));
        QTest::qWait(200);
        QVERIFY(!a.win().toasts()->isShowing());
    }
    /// Three bad files, one message: the damaged one speaks.
    /// On 3842c20: no toast.
    void oneMessagePerInsertion() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putRefused(stick.path(), update::errors::kBadVersion);
        putRefused(stick.path(), update::errors::kNotNewer);
        putRefused(stick.path(), update::errors::kNotAPackage);
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kNotAPackage));
        QCOMPARE(refusalsLogged(data.path()), 3);
        a.win().toasts()->dismissCurrent();
        QTest::qWait(200);
        QVERIFY(!a.win().toasts()->isShowing());
    }
    /// The PIN question of the same stick comes first; the message waits for it, and does not cover what the reset has to say.
    /// On 3842c20: nothing follows the PIN reset.
    void theMessageWaitsForTheQuestion() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        putRefused(stick.path(), update::errors::kNotAPackage);
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QTest::qWait(100);
        QVERIFY(!a.win().toasts()->isShowing());
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_COMPARE(toastKey(a), QStringLiteral("pin-reset"));
        QTest::qWait(100);
        QCOMPARE(toastKey(a), QStringLiteral("pin-reset"));
        a.win().toasts()->dismissCurrent();
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kNotAPackage));
    }
    /// The stick pulled out between the question and «نعم»: the wall says that nothing was prepared.
    /// On 3842c20: the failure returns without a word.
    void aFailureAfterYesIsSaid() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        const QString package = putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QVERIFY(QFile::remove(package));
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kOpenFailed));
        QVERIFY(a.integration->updates()->status().phase != settings::UpdateStatus::Phase::Ready);
    }
    /// The same with an older update already prepared: the status stays "ready" for that one, and the wall must not say that this one is.
    /// On 3842c20: the wall says "prepared" for a package that was not (the older one is still "ready").
    void aFailureBesideAnOlderUpdateIsSaid() {
        QTemporaryDir data, first, second, root;
        seedConfig(data.path());
        putPackage(first.path(), QStringLiteral("99.0.0"));
        const QString package = putPackage(second.path(), QStringLiteral("99.1.0"));
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << first.path();
        QTRY_VERIFY(prompt(a));
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_COMPARE(toastKey(a), QStringLiteral("usb-update"));
        a.win().toasts()->dismissCurrent();
        *s.roots = QStringList{second.path()};
        QTRY_VERIFY(prompt(a));
        QVERIFY(QFile::remove(package));
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kOpenFailed));
        QCOMPARE(a.integration->updates()->status().version, QStringLiteral("99.0.0"));
    }
    /// «نعم» while the online check is running: staged when the check is over, and the check's own failure is not told as the stick's.
    /// On 3842c20: stageFromUsb returns because it is busy: never Ready.
    void aYesDuringACheckIsKept() {
        struct Down final : update::HttpClient {
            common::Result<void> get(const update::HttpGet&, update::HttpSink&) override { return common::Error{update::errors::kTransport, "offline"}; }
        };
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        o.integration.update.feedUrl = QStringLiteral("https://example.invalid/latest.json");
        o.integration.update.http = [] { return std::unique_ptr<update::HttpClient>(new Down()); };
        auto holdNext = std::make_shared<bool>(false);
        auto held = std::make_shared<std::function<void()>>();
        o.integration.update.runAsync = [holdNext, held](std::function<void()> work) {
            if (!*holdNext) return work();
            *holdNext = false;
            *held = std::move(work);
        };
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        using P = settings::UpdateStatus::Phase;
        QTRY_VERIFY(a.integration->updates()->status().phase != P::Checking);
        *holdNext = true;
        a.integration->updates()->checkNow();
        QVERIFY(*held);
        QCOMPARE(a.integration->updates()->status().phase, P::Checking);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_VERIFY(!prompt(a));
        QVERIFY(!a.win().toasts()->isShowing());
        (*held)();   // the check ends: offline
        QTRY_COMPARE(a.integration->updates()->status().phase, P::Ready);
        QCOMPARE(a.integration->updates()->status().version, QStringLiteral("99.0.0"));
        QTRY_COMPARE(toastKey(a), QStringLiteral("usb-update"));
    }
    /// The same, and the stick is pulled out while the «نعم» waits: the wall says that the file cannot be opened; nothing is prepared, and the
    /// «نعم» is spent (the stick put in again is asked about again).
    /// On 3842c20: stageFromUsb returns because it is busy, without a word.
    void aKeptYesWhoseStickIsPulledIsSaid() {
        struct Down final : update::HttpClient {
            common::Result<void> get(const update::HttpGet&, update::HttpSink&) override { return common::Error{update::errors::kTransport, "offline"}; }
        };
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        const QString path = putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        o.integration.update.feedUrl = QStringLiteral("https://example.invalid/latest.json");
        o.integration.update.http = [] { return std::unique_ptr<update::HttpClient>(new Down()); };
        auto holdNext = std::make_shared<bool>(false);
        auto held = std::make_shared<std::function<void()>>();
        o.integration.update.runAsync = [holdNext, held](std::function<void()> work) {
            if (!*holdNext) return work();
            *holdNext = false;
            *held = std::move(work);
        };
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        using P = settings::UpdateStatus::Phase;
        QTRY_VERIFY(a.integration->updates()->status().phase != P::Checking);
        *holdNext = true;
        a.integration->updates()->checkNow();
        QVERIFY(*held);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_VERIFY(!prompt(a));
        QVERIFY(QFile::remove(path));   // the stick goes, with its file
        s.roots->clear();
        QTest::qWait(100);              // seen by the watch
        QVERIFY(!a.win().toasts()->isShowing());
        (*held)();   // the check ends: offline
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kOpenFailed));
        QVERIFY(!a.integration->updates()->staged());
        a.win().toasts()->dismissCurrent();
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
    }
    /// A package made by a later Mithnah: signed with our key, but its manifest has a format this version does not know. It is refused with a
    /// reason even under a name that is not ours, because the signature has already proved it is.
    /// On 3842c20: no toast.
    void aSignedPackageOfALaterFormatSaysWhy_data() {
        QTest::addColumn<bool>("newKey");
        QTest::newRow("format 2") << false;
        QTest::newRow("format 2 with a key this version does not know") << true;
    }
    void aSignedPackageOfALaterFormatSaysWhy() {
        QFETCH(bool, newKey);
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        QJsonObject m = update::test::manifestObject(QStringLiteral("99.0.0"), QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), "new mithnah.exe")});
        m.insert(QStringLiteral("format"), 2);
        if (newKey) m.insert(QStringLiteral("channel"), QStringLiteral("stable"));
        update::test::writePackage(stick.filePath(QStringLiteral("update.mup")), m, {{QStringLiteral("app/mithnah.exe"), "new mithnah.exe"}});
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kBadManifest));
        QVERIFY(!prompt(a));
        QVERIFY(!a.integration->updates()->staged());
    }
    /// Ruling 626, the wiring: the staging is stamped with the wall's time, a confirmed phone time included, and not at all while the clock
    /// cannot be trusted. Windows' zone alone being another one than the mosque's does not count as that (ruling 655). (What the stamp does:
    /// test_int_update.)
    /// Before ruling 626: Windows' own time, in every row. Before ruling 655: no stamp in the zone row.
    void aStagingIsStampedWithTheWallsTime_data() {
        QTest::addColumn<qint64>("now");
        QTest::addColumn<qint64>("phone");   // 0: none
        QTest::addColumn<int>("windowsZone");
        QTest::addColumn<qint64>("stamp");
        const qint64 hour = 3600000;
        QTest::newRow("a phone time three hours ahead") << qint64(kNow) << qint64(kNow + 3 * hour) << 10800 << qint64(kNow + 3 * hour);
        QTest::newRow("a clock before the build") << qint64(kBuild - 24 * hour) << qint64(0) << 10800 << qint64(-1);
        // Windows shows an hour more than it should for the mosque's zone: the wall follows what Windows shows
        QTest::newRow("only another zone in Windows") << qint64(kNow) << qint64(0) << 14400 << qint64(kNow + hour);
    }
    void aStagingIsStampedWithTheWallsTime() {
        QFETCH(qint64, now);
        QFETCH(qint64, phone);
        QFETCH(int, windowsZone);
        QFETCH(qint64, stamp);
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        o.now = now;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        a.clock.setOsOffsetSeconds(windowsZone);
        if (phone != 0) {
            const time::TimeProposal p = a.integration->timeSource()->proposeFromPhone(common::UtcMs{phone});
            QVERIFY(a.integration->timeSource()->confirmProposal(p.id).ok());
        }
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        pastTheGuard(prompt(a));
        pressYes(a);
        QTRY_VERIFY(a.integration->updates()->staged());
        QCOMPARE(a.integration->updates()->ledger().stagedAtMs, std::int64_t(stamp));
    }
    /// R9 (rulings 567 A4, 641): «نعم» to a stick under a clock before the build, at the dhuhr of that wrong date: prepared, and installed at the next
    /// tick. Before the change: it waits with near_prayer.
    void aYesGoesAheadUnderAnUnsetClock() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        o.now = kBuild - 10LL * 86400000;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        const common::CivilDate today = a.integration->timeSource()->read().wall.date;
        const auto day = wall::prayerDayFor(a.rt->config().config(), a.wall().data(), today).day;
        QVERIFY(day);
        a.clock.advanceMs(day->dhuhr.ms - a.clock.nowUtc().ms);
        QCOMPARE(a.integration->timeSource()->read().warnings, unsigned(time::kTimeWarningBeforeBuild));
        sayYes(a, s, stick.path());
        QTRY_VERIFY(a.integration->updates()->staged());
        QCOMPARE(a.exits, std::vector<int>());   // never without the yes, and not in the same moment
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    /// What the wall says then: the question leaves the judgement of prayer time to the person, and the toast says that the screen stops within a
    /// minute; where that is not so, the toast does not say it.
    /// Before the change: "in a quiet moment, away from the prayer times", which nobody can keep with this clock.
    void theQuestionUnderAnUnsetClock_data() {
        QTest::addColumn<QString>("hold");
        QTest::newRow("nothing else is open") << QString();
        QTest::newRow("over the settings") << QStringLiteral("settings");
        QTest::newRow("another stick's question comes next") << QStringLiteral("question");
        QTest::newRow("started without the launcher") << QStringLiteral("no launcher");
    }
    void theQuestionUnderAnUnsetClock() {
        QFETCH(QString, hold);
        QTemporaryDir data, stick, other, root;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        o.now = kBuild - 10LL * 86400000;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        if (hold == QLatin1String("settings")) QVERIFY(a.win().overlays()->open(QString::fromLatin1(shell::ids::kSettings)));
        if (hold == QLatin1String("no launcher")) a.launcher->present = false;
        if (hold == QLatin1String("question")) {
            QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
            writeAll(other.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        }
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        const bool here = hold != QLatin1String("no launcher");   // ruling 725 (855 Q8): without the launcher the body says it does not install here
        QCOMPARE(prompt(a)->body(), strings::usbUpdateBody(update::ClockHold::Unset, here));
        QCOMPARE(prompt(a)->body().contains(QStringLiteral("وقت الجهاز غير مضبوط")), here);
        if (hold == QLatin1String("question")) {
            *s.roots << other.path();
            QTest::qWait(200);   // seen while the first question is open
        }
        pastTheGuard(prompt(a));
        pressYes(a);
        QTRY_COMPARE(toastKey(a), QStringLiteral("usb-update"));
        QCOMPARE(a.win().toasts()->current()->hint,
                 strings::usbStagedHint(hold.isEmpty() ? strings::UsbStaged::AtOnce : here ? strings::UsbStaged::Quiet : strings::UsbStaged::NotHere));
        if (hold == QLatin1String("question")) QTRY_VERIFY(prompt(a) && prompt(a)->title() == strings::usbResetTitle());
    }
    /// Ruling 700: the question promised a quiet moment away from the prayers, and the clock is lost before the answer. The «نعم» was given to that text:
    /// the update is prepared and does not go, and the toast says so and where to install it (ruling 705). With the clock still good it says "a quiet
    /// moment", and goes (a guard).
    /// Before ruling 700: the toast says "within a minute", and the next tick exits with 75. On b5e1001: it promises a quiet moment.
    /// Ruling 751: the same when Windows falls before the build and a phone's time is confirmed over it, which a restart would lose. On 2d8129b: the
    /// toast promises a quiet moment, and the next tick exits with 75.
    void theClockIsLostWhileTheQuestionIsOpen_data() {
        QTest::addColumn<int>("clock");
        QTest::newRow("the clock is lost") << int(update::ClockHold::Unset);
        QTest::newRow("a restart would lose the time") << int(update::ClockHold::LostAtRestart);
        QTest::newRow("the clock stays") << int(update::ClockHold::None);
    }
    void theClockIsLostWhileTheQuestionIsOpen() {
        QFETCH(int, clock);
        const update::ClockHold hold = update::ClockHold(clock);
        const bool lost = hold != update::ClockHold::None;
        const bool unset = hold == update::ClockHold::Unset;
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        o.now = kNow - 3 * 3600000;   // 09:00 at +3, between the prayers
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        sayYes(a, s, stick.path(), [&] {
            QCOMPARE(prompt(a)->body(), strings::usbUpdateBody());
            if (lost) a.clock.setUtc(common::UtcMs{kBuild - 10LL * 86400000});
            if (lost && !unset) {
                time::TimeSource& source = *a.integration->timeSource();
                QVERIFY(source.confirmProposal(source.proposeFromPhone(common::UtcMs{kNow - 3 * 3600000}).id).ok());
            }
        });
        QTRY_COMPARE(toastKey(a), QStringLiteral("usb-update"));
        QCOMPARE(a.win().toasts()->current()->hint, strings::usbStagedHint(unset ? strings::UsbStaged::ClockLost : lost ? strings::UsbStaged::TimeNotKept : strings::UsbStaged::Quiet));
        QVERIFY(a.integration->updates()->staged());
        if (!lost) {
            a.integration->updates()->tick();
            QCOMPARE(a.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
            return;
        }
        QCOMPARE(int(a.integration->updates()->clockHold()), clock);
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>());
        QCOMPARE(int(a.integration->updates()->status().wait), int(unset ? settings::UpdateStatus::Wait::ClockUnset : settings::UpdateStatus::Wait::ClockLostAtRestart));
    }
    /// Rulings 759, 763: under an unset clock the question opens on «لا», and Enter answers the focused button.
    /// On adf066b: Enter at opening installs (the first row), and so does Enter after the left arrow or after a move there and back.
    void enterUnderAnUnsetClockAnswersTheFocusedButton_data() {
        QTest::addColumn<QVector<int>>("moves");
        QTest::addColumn<bool>("yes");
        QTest::newRow("at opening") << QVector<int>{} << false;
        QTest::newRow("right") << QVector<int>{Qt::Key_Right} << true;
        QTest::newRow("right twice") << QVector<int>{Qt::Key_Right, Qt::Key_Right} << true;
        QTest::newRow("left") << QVector<int>{Qt::Key_Left} << false;
        QTest::newRow("there and back") << QVector<int>{Qt::Key_Right, Qt::Key_Left} << false;
        QTest::newRow("tab") << QVector<int>{Qt::Key_Tab} << true;
    }
    void enterUnderAnUnsetClockAnswersTheFocusedButton() {
        QFETCH(QVector<int>, moves);
        QFETCH(bool, yes);
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        o.now = kBuild - 10LL * 86400000;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QSignalSpy spy(prompt(a), &UsbPrompt::answered);
        pastTheGuard(prompt(a));
        for (const int k : moves) key(a, Qt::Key(k));
        auto send = [&](QEvent::Type type, bool autoRepeat) {
            QWidget* target = QApplication::focusWidget() ? QApplication::focusWidget() : &a.win();
            QKeyEvent e(type, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"), autoRepeat);
            QApplication::sendEvent(target, &e);
        };
        send(QEvent::KeyPress, false);   // held a while (rulings 435, 701): one answer, when it is let go
        for (int i = 0; i < 5; ++i) {
            send(QEvent::KeyRelease, true);
            send(QEvent::KeyPress, true);
        }
        QCOMPARE(spy.size(), 0);
        send(QEvent::KeyRelease, false);
        QTRY_COMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(0).toBool(), yes);
        QTRY_VERIFY(!prompt(a));
        if (yes) QTRY_VERIFY(a.integration->updates()->staged());
        else QTest::qWait(200);   // what a «نعم» would have started
        QCOMPARE(a.integration->updates()->staged(), yes);
        a.integration->updates()->tick();
        QCOMPARE(a.exits, yes ? std::vector<int>{mithnah::launcher::kExitApplyUpdate} : std::vector<int>());
    }
    /// Ruling 763: the key names say what the keys do at that moment, and the arrow they name is the one that goes to «نعم» as it is drawn.
    /// On adf066b: «زر الإدخال (Enter)» under «نعم» whatever has the focus. The ordinary question is a guard.
    void theKeyNamesFollowTheFocus() {
        QTemporaryDir data;
        seedConfig(data.path());
        Sticks s;
        App a(full_.path(), data.path(), options(s));   // the bundled fonts, as on the wall
        QVERIFY(a.settled());
        theme::ThemeController theme;
        theme.setTextSize(QStringLiteral("normal"));   // room for the full name; theCardFitsAtEveryTextSize has the rest
        const QString title = strings::usbUpdateTitle(QStringLiteral("99.0.0"));
        const QString enter = keyNameAr(Qt::Key_Return), esc = keyNameAr(Qt::Key_Escape);
        QVector<Qt::Key> named;
        for (const Qt::Key k : {Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down}) {
            UsbPrompt p(&theme, title, strings::usbUpdateBody(update::ClockHold::Unset), UsbPrompt::Focus::No);
            p.resize(1920, 1080);
            pastTheGuard(&p);
            QCOMPARE(p.yesKeys(), QStringLiteral("السهم الأيمن ثم ") + enter);
            QCOMPARE(p.noKeys(), esc);
            if (!p.yesKeys().startsWith(keyNameAr(k))) continue;
            named << k;
            // the side that the named arrow points to is the side of «نعم»
            QCOMPARE(k == Qt::Key_Right, p.yesButton().center().x() > p.noButton().center().x());
            press(p, k);
            QVERIFY(p.focusNow() == UsbPrompt::Focus::Yes);
            QCOMPARE(p.yesKeys(), enter);
            QCOMPARE(p.noKeys(), esc);
            press(p, Qt::Key_Left);
            QVERIFY(p.focusNow() == UsbPrompt::Focus::No);
            QCOMPARE(p.yesKeys(), QStringLiteral("السهم الأيمن ثم ") + enter);
        }
        QCOMPARE(named.size(), 1);
        UsbPrompt ordinary(&theme, title, strings::usbUpdateBody());
        ordinary.resize(1920, 1080);
        pastTheGuard(&ordinary);
        for (const Qt::Key k : {Qt::Key_Left, Qt::Key_Right, Qt::Key_Tab}) {
            press(ordinary, k);
            QVERIFY(ordinary.focusNow() == UsbPrompt::Focus::Yes);
            QCOMPARE(ordinary.yesKeys(), enter);
            QCOMPARE(ordinary.noKeys(), esc);
        }
    }
    /// An Enter that went down on one button and is let go after the focus moved answers neither.
    void anEnterHeldAcrossAMoveAnswersNothing() {
        theme::ThemeController theme;
        UsbPrompt p(&theme, strings::usbUpdateTitle(QStringLiteral("99.0.0")), strings::usbUpdateBody(update::ClockHold::Unset), UsbPrompt::Focus::No);
        QSignalSpy answers(&p, &UsbPrompt::answered), closes(&p, &shell::Overlay::closeRequested);
        pastTheGuard(&p);
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
        press(p, Qt::Key_Return);
        press(p, Qt::Key_Right);
        QApplication::sendEvent(&p, &release);
        QCOMPARE(answers.size() + closes.size(), 0);
        press(p, Qt::Key_Return);   // a press of its own does
        QApplication::sendEvent(&p, &release);
        QCOMPARE(answers.size(), 1);
        QVERIFY(answers.at(0).at(0).toBool());
    }
    /// The question comes up over a screen that somebody is paging with the arrows: a press in its first second, or a key held since before, leaves
    /// the focus on «لا», so his next Enter does not install. A fresh press after that second moves it.
    /// On 86151ae: each of them moves it.
    void aKeyForTheScreenBeforeDoesNotMoveTheFocus_data() {
        QTest::addColumn<int>("pressed");
        QTest::newRow("right") << int(Qt::Key_Right);
        QTest::newRow("tab") << int(Qt::Key_Tab);
    }
    void aKeyForTheScreenBeforeDoesNotMoveTheFocus() {
        QFETCH(int, pressed);
        theme::ThemeController theme;
        UsbPrompt p(&theme, strings::usbUpdateTitle(QStringLiteral("99.0.0")), strings::usbUpdateBody(update::ClockHold::Unset), UsbPrompt::Focus::No);
        auto clock = std::make_shared<qint64>(0);
        p.setGuardClock([clock] { return *clock; });
        *clock = UsbPrompt::kClickGuardMs - 1;
        press(p, Qt::Key(pressed));
        QVERIFY(p.focusNow() == UsbPrompt::Focus::No);
        *clock = UsbPrompt::kClickGuardMs;
        QKeyEvent held(QEvent::KeyPress, pressed, Qt::NoModifier, QString(), true);
        p.handleKey(&held);
        QVERIFY(p.focusNow() == UsbPrompt::Focus::No);
        press(p, Qt::Key(pressed));
        QVERIFY(p.focusNow() == UsbPrompt::Focus::Yes);
    }
    /// The question about a time that a restart would lose knows the prayer times, so it opens on «نعم» and Enter answers that.
    /// A guard: red when any hold of the clock, not only an unset one, opens the question on «لا».
    void theQuestionOfATimeThatARestartLosesOpensOnYes() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        o.now = kNow - 3 * 3600000;   // 09:00 at +3, between the prayers
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        a.clock.setUtc(common::UtcMs{kBuild - 10LL * 86400000});
        time::TimeSource& source = *a.integration->timeSource();
        QVERIFY(source.confirmProposal(source.proposeFromPhone(common::UtcMs{kNow - 3 * 3600000}).id).ok());
        QCOMPARE(int(a.integration->updates()->clockHold()), int(update::ClockHold::LostAtRestart));
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QCOMPARE(prompt(a)->body(), strings::usbUpdateBody(update::ClockHold::LostAtRestart));
        QVERIFY(prompt(a)->focusNow() == UsbPrompt::Focus::Yes);
        QSignalSpy spy(prompt(a), &UsbPrompt::answered);
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Return);
        QTRY_COMPARE(spy.size(), 1);
        QVERIFY(spy.at(0).at(0).toBool());
        QTRY_VERIFY(a.integration->updates()->staged());
    }
    /// Under an unset clock with the focus moved to «نعم»: Esc, and five minutes without input, still answer "no", and nothing is installed.
    /// A guard: neither way looks at the focus.
    void theFocusOnYesDoesNotAnswerByItself_data() {
        QTest::addColumn<bool>("esc");
        QTest::newRow("five minutes without input") << false;
        QTest::newRow("Esc") << true;
    }
    void theFocusOnYesDoesNotAnswerByItself() {
        QFETCH(bool, esc);
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        o.now = kBuild - 10LL * 86400000;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QSignalSpy spy(prompt(a), &UsbPrompt::answered);
        pastTheGuard(prompt(a));
        key(a, Qt::Key_Right);
        QVERIFY(prompt(a)->focusNow() == UsbPrompt::Focus::Yes);
        if (esc) {
            key(a, Qt::Key_Escape);
        } else {
            *clock += UsbPrompt::kCloseAfterMs - 1;
            ov.idleCheck();
            QVERIFY(prompt(a));
            *clock += 1;
            ov.idleCheck();
        }
        QTRY_VERIFY(!prompt(a));
        QCOMPARE(spy.size(), 1);
        QVERIFY(!spy.at(0).at(0).toBool());
        QTest::qWait(200);   // what a «نعم» would have started
        QVERIFY(!a.integration->updates()->staged());
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>());
    }
    // ---- Rulings 611, 617-619: only the version the person confirmed, and the stick's own reason on the wall ----

    /// While the question is open the stick is swapped for another good package under the same name: refused, said, nothing prepared or armed.
    /// On 14fb255: the other version is staged and armed at the next quiet minute.
    void aStickSwappedDuringTheQuestionIsRefused() {
        QTemporaryDir data, stick, other, root;
        seedConfig(data.path());
        const QString path = putPackage(stick.path(), QStringLiteral("99.0.0"));
        const QString another = putPackage(other.path(), QStringLiteral("99.1.0"));
        Sticks s;
        App::Options o = optionsForRefused(s, root.path());
        o.now = kNow - 3 * 3600000;   // 09:00 at +3, between the prayers: a confirmed package would go at the next minute
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        sayYes(a, s, stick.path(), [&] { swapFor(path, another); });
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kNotConfirmed));
        QVERIFY(!a.integration->updates()->staged());
        QVERIFY(!QFile::exists(root.filePath(QStringLiteral("update/staging"))));
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>());
        const QByteArray log = readAll(data.filePath(QStringLiteral("logs/mithnah.log")));
        QCOMPARE(log.count("usb package not staged: update.not_confirmed"), 1);
        // what the message asks for: taken out and put in again, the wall asks about what is really on it
        a.win().toasts()->dismissCurrent();
        s.roots->clear();
        QTest::qWait(100);
        *s.roots << stick.path();
        QTRY_VERIFY(prompt(a));
        QVERIFY(prompt(a)->title().contains(QStringLiteral("99.1.0")));
    }
    /// The same, but the file it was swapped for is refused for itself: that is what the wall says.
    /// A guard: red if the confirmed version were looked at before the package is verified. (On 3842c20: no toast.)
    void aSwappedFileKeepsItsOwnRefusal_data() {
        QTest::addColumn<QString>("code");
        for (const char* c : {update::errors::kNotNewer, update::errors::kUnsigned, update::errors::kWrongBase}) QTest::newRow(c) << QString::fromLatin1(c);
    }
    void aSwappedFileKeepsItsOwnRefusal() {
        QFETCH(QString, code);
        QTemporaryDir data, stick, other, root;
        seedConfig(data.path());
        const QString path = putPackage(stick.path(), QStringLiteral("99.0.0"));
        const QString another = putRefused(other.path(), code.toLatin1().constData());
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        sayYes(a, s, stick.path(), [&] { swapFor(path, another); });
        QTRY_COMPARE(toastKey(a), code);
        QVERIFY(!a.integration->updates()->staged());
    }
    /// A version already stopped after three failures: the wall says what is wrong with this stick or this disk, and the settings go on saying
    /// that the version needs attention (ruling 619). On 14fb255: the toast has 9127 in both rows.
    void needsAttentionDoesNotHideTheReason_data() {
        QTest::addColumn<QString>("code");
        QTest::newRow("9101, the stick pulled out") << QString::fromLatin1(update::errors::kOpenFailed);
        QTest::newRow("9115, the disk full") << QString::fromLatin1(update::errors::kIo);
    }
    void needsAttentionDoesNotHideTheReason() {
        QFETCH(QString, code);
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        UpdateLedger ledger;
        ledger.version = QStringLiteral("99.0.0");
        ledger.discards = update::kMaxDiscards;
        writeAll(data.filePath(QStringLiteral("update-state.json")), renderLedger(ledger));
        const QString path = putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        FullDisk disk;
        App::Options o = optionsForRefused(s, root.path());
        o.integration.update.ops = &disk;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QCOMPARE(a.integration->updates()->status().errorCode, std::string(kErrUpdateNeedsAttention));
        sayYes(a, s, stick.path(), [&] {
            if (code == QLatin1String(update::errors::kIo)) disk.full = true;
            else QVERIFY(QFile::remove(path));
        });
        QTRY_COMPARE(toastKey(a), code);
        QCOMPARE(a.integration->updates()->status().errorCode, std::string(kErrUpdateNeedsAttention));
        QVERIFY(!a.integration->updates()->staged());
    }
    /// The worker cannot open the file, and it is there again when the answer arrives (a stick with a bad contact): the wall says what the
    /// worker found, and does not look at the drive itself. An older update is prepared, so the status says "ready".
    /// On 14fb255: 9115, because the UI thread finds the file there.
    void theAnswerDoesNotTouchTheDrive() {
        QTemporaryDir data, first, second, root;
        seedConfig(data.path());
        putPackage(first.path(), QStringLiteral("99.0.0"));
        const QString path = putPackage(second.path(), QStringLiteral("99.1.0"));
        Sticks s;
        Worker worker;
        App::Options o = optionsForRefused(s, root.path());
        o.integration.update.runAsync = worker.fn();
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        sayYes(a, s, first.path());
        QTRY_COMPARE(toastKey(a), QStringLiteral("usb-update"));
        a.win().toasts()->dismissCurrent();
        sayYes(a, s, second.path(), [&] {
            *worker.around = [path](const std::function<void()>& work) {
                QVERIFY(QFile::rename(path, path + QStringLiteral(".away")));
                work();
                QVERIFY(QFile::rename(path + QStringLiteral(".away"), path));
            };
        });
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kOpenFailed));
        QVERIFY(QFile::exists(path));
        QCOMPARE(a.integration->updates()->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(a.integration->updates()->status().version, QStringLiteral("99.0.0"));
    }
    /// The «نعم» waits for an online check, and the stick is swapped meanwhile: the version that was confirmed is still what counts.
    /// On 14fb255: the other version is staged.
    void aStickSwappedWhileTheYesWaitsIsRefused() {
        struct Down final : update::HttpClient {
            common::Result<void> get(const update::HttpGet&, update::HttpSink&) override { return common::Error{update::errors::kTransport, "offline"}; }
        };
        QTemporaryDir data, stick, other, root;
        seedConfig(data.path());
        const QString path = putPackage(stick.path(), QStringLiteral("99.0.0"));
        const QString another = putPackage(other.path(), QStringLiteral("99.1.0"));
        Sticks s;
        Worker worker;
        App::Options o = optionsForRefused(s, root.path());
        o.integration.update.feedUrl = QStringLiteral("https://example.invalid/latest.json");
        o.integration.update.http = [] { return std::unique_ptr<update::HttpClient>(new Down()); };
        o.integration.update.runAsync = worker.fn();
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QTRY_VERIFY(a.integration->updates()->status().phase != settings::UpdateStatus::Phase::Checking);
        *worker.holdNext = true;
        a.integration->updates()->checkNow();
        QVERIFY(*worker.held);
        sayYes(a, s, stick.path());
        swapFor(path, another);
        QTest::qWait(100);
        QVERIFY(!a.win().toasts()->isShowing());   // "busy" is not a message
        (*worker.held)();   // the check ends: offline
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kNotConfirmed));
        QVERIFY(!a.integration->updates()->staged());
    }
    /// The version that is already prepared, offered again, and the stick pulled out before «نعم»: the wall does not say "prepared" for it.
    /// On 14fb255: it does, because the status is "ready" with the same version.
    void theSameVersionAgainFromAPulledStick() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        const QString path = putPackage(stick.path(), QStringLiteral("99.0.0"));
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        sayYes(a, s, stick.path());
        QTRY_COMPARE(toastKey(a), QStringLiteral("usb-update"));
        a.win().toasts()->dismissCurrent();
        s.roots->clear();
        QTest::qWait(100);
        sayYes(a, s, stick.path(), [&] { QVERIFY(QFile::remove(path)); });
        QTRY_COMPARE(toastKey(a), QString::fromLatin1(update::errors::kOpenFailed));
        QCOMPARE(a.integration->updates()->status().phase, settings::UpdateStatus::Phase::Ready);
        QCOMPARE(a.integration->updates()->status().version, QStringLiteral("99.0.0"));
    }
    /// One line a refusal, with the code and nothing from the file: neither its name nor the verifier's detail, which can quote names from
    /// inside an unverified zip.
    /// On 3842c20: no line.
    void theRefusalIsLogged() {
        QTemporaryDir data, stick, root;
        seedConfig(data.path());
        update::test::writeZip(stick.filePath(QStringLiteral("Mithnah-99.0.0-full.mup")), {{"planted-name.txt", "x"}});
        Sticks s;
        App a(full_.path(), data.path(), optionsForRefused(s, root.path()));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        *s.roots << stick.path();
        QTRY_COMPARE(refusalsLogged(data.path()), 1);
        QTest::qWait(100);
        const QByteArray log = readAll(data.filePath(QStringLiteral("logs/mithnah.log")));
        QCOMPARE(log.count("usb package refused: update.package_mismatch"), 1);
        QVERIFY(!log.contains("planted-name"));
        QVERIFY(!log.contains("99.0.0"));
    }
    /// UX-D1 (ruling 810): the refusals are full toasts (title, hint, the support code and whom to call); the one good-news refusal, a file that is not newer, is an
    /// Info toast of title and hint with no support lines.
    void theRefusalsAreFullToastsAndTheGoodNewsOneIsNot() {
        const QString contact = QStringLiteral("0770 000 0000");
        for (const char* c : {update::errors::kOpenFailed, update::errors::kNotAPackage, update::errors::kBadSignature, update::errors::kNoTrustedKey, update::errors::kWrongBase,
                              update::errors::kBadVersion, update::errors::kNotConfirmed}) {
            const shell::ToastSpec t = updateRefusalToast(c, contact);
            QVERIFY2(!t.title.isEmpty() && !t.hint.isEmpty() && t.footer.contains(shell::strings::supportCodeLabel()), c);
        }
        const shell::ToastSpec good = updateRefusalToast(update::errors::kNotNewer, contact);
        QVERIFY(!good.title.isEmpty() && !good.hint.isEmpty() && good.footer.isEmpty());
        QCOMPARE(good.kind, shell::ToastSpec::Kind::Info);
    }
    /// Every message, with a support contact, stays inside the window at every text size the settings offer.
    /// On 3842c20: the function that makes the toast is new; a guard on the length of the texts.
    void theMessagesFitAtEveryTextSize() {
        QTemporaryDir data;
        seedConfig(data.path());
        Sticks s;
        App a(full_.path(), data.path(), options(s));
        QVERIFY(a.settled());
        for (const QString& textSize : {QStringLiteral("normal"), QStringLiteral("large"), QStringLiteral("x-large")}) {
            a.rt->host().theme.setTextSize(textSize);
            for (const QSize& size : {QSize(1280, 720), QSize(1366, 768)}) {
                a.win().resize(size);
                QTRY_COMPARE(a.win().size(), size);
                for (const char* c : {update::errors::kOpenFailed, update::errors::kNotAPackage, update::errors::kBadSignature, update::errors::kNoTrustedKey,
                                      update::errors::kWrongBase, update::errors::kBadVersion, update::errors::kNotNewer, update::errors::kNotConfirmed}) {
                    a.win().toasts()->post(updateRefusalToast(c, QStringLiteral("أبو أحمد 0770 000 0000")));
                    QVERIFY2(a.win().rect().contains(a.win().toasts()->geometry()), c);
                }
                shell::ToastSpec staged;   // the longest toast after a «نعم» (ruling 751)
                staged.key = QStringLiteral("usb-update");
                staged.title = strings::usbStagedTitle();
                staged.hint = strings::usbStagedHint(strings::UsbStaged::TimeNotKept);
                a.win().toasts()->post(staged);
                QVERIFY(a.win().rect().contains(a.win().toasts()->geometry()));
                for (const bool kept : {true, false}) {
                    shell::ToastSpec done;
                    done.key = QStringLiteral("pin-reset");
                    done.title = strings::resetDoneTitle();
                    done.hint = strings::resetDoneHint(kept);
                    a.win().toasts()->post(done);
                    QVERIFY(a.win().rect().contains(a.win().toasts()->geometry()));
                }
            }
        }
    }
};

QTEST_MAIN(TestIntUsb)
#include "test_int_usb.moc"
