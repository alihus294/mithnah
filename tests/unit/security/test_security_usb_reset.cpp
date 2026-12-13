// The forgotten-PIN reset from a USB stick (phase 7 rulings 76 and 132), security::UsbPinReset::run() -> SecretsStore::resetPinFromUsb():
// a usable store loses the PIN and the attempt log and keeps the phones, with a stuck last-good replaced or removed; an unusable store has
// both files removed; a power cut after any step leaves the old state or the reset state, never a PIN-less store with an old lockout and
// never an unreadable one; and nothing under remote/ can reach it.
#include <QtTest>

#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>

#include <memory>
#include <type_traits>
#include <utility>

#include "common/clock.h"
#include "security/secrets_store.h"
#include "security/usb_pin_reset.h"
#include "storage/memory_file_ops.h"
#include "test_random.h"

using namespace mithnah;
using namespace mithnah::security;
using storage::MemoryFileOps;
using Op = MemoryFileOps::Op;

namespace {

const QString kPath = QStringLiteral("/data/secrets.json");
const QString kLastGood = QStringLiteral("/data/secrets.json.last-good");
const QString kPin = QStringLiteral("4321");
const QString kOther = QStringLiteral("1111");
constexpr std::int64_t kT0 = 1767225600000LL;

// At the API level: whatever holds a SecretsStore& (the phone server does) cannot call the reset.
// A function template, not a class partial specialization: GCC 8 (the shipped MinGW 8.1) makes an access error inside a partial
// specialization a hard error instead of a substitution failure.
template <typename T>
auto hasPublicReset(int) -> decltype(std::declval<T&>().resetPinFromUsb(), std::true_type{});
template <typename T>
std::false_type hasPublicReset(...);
static_assert(!decltype(hasPublicReset<SecretsStore>(0))::value, "resetPinFromUsb() must stay private: only security::UsbPinReset may call it");

std::unique_ptr<SecretsStore> open(storage::DurableFiles& df, common::FakeClock& clock, test::SeededRandom& rnd) {
    SecretsOptions o;
    o.pinIterations = 50;
    auto s = std::make_unique<SecretsStore>(df, kPath, clock, rnd, o);
    s->load();
    return s;
}

QJsonObject json(const QByteArray& bytes) { return QJsonDocument::fromJson(bytes).object(); }

/// A PIN, a lockout and two phones on `fs`.
void lockedOutWithPhones(MemoryFileOps& fs) {
    storage::DurableFiles df(fs);
    common::FakeClock clock{common::UtcMs{kT0}};
    test::SeededRandom rnd("setup");
    auto s = open(df, clock, rnd);
    if (!s->setPin(kPin, QString()).granted()) qFatal("no PIN");
    for (const char* name : {"هاتف الإمام", "هاتف المؤذن"})
        if (!s->addDevice(QString::fromUtf8(name)).ok()) qFatal("no phone");
    for (int i = 0; i < kPinMaxFailures; ++i) (void)s->authorize(kOther);
    if (s->pinLockedForMs() <= 0) qFatal("not locked");
}

/// What a fresh start finds on `fs`.
struct Seen {
    bool loads = false;
    PinState pin = PinState::Unavailable;
    int failures = -1;
    int devices = -1;
};
Seen look(MemoryFileOps& fs) {
    storage::DurableFiles df(fs);
    common::FakeClock clock{common::UtcMs{kT0}};
    test::SeededRandom rnd("look");
    auto s = open(df, clock, rnd);
    Seen out;
    out.loads = s->unavailableCode().empty();
    out.pin = s->pinState();
    if (out.loads) {
        const QByteArray main = fs.exists(kPath) ? fs.readAll(kPath).valueOr(QByteArray()) : fs.readAll(kLastGood).valueOr(QByteArray());
        out.failures = json(main).value(QStringLiteral("pinFailuresUtcMs")).toArray().size();
        out.devices = s->devices().size();
    }
    return out;
}

}  // namespace

class TestSecurityUsbReset : public QObject {
    Q_OBJECT
private slots:
    void aUsableStoreKeepsThePhones() {
        MemoryFileOps fs;
        lockedOutWithPhones(fs);
        storage::DurableFiles df(fs);
        common::FakeClock clock{common::UtcMs{kT0}};
        test::SeededRandom rnd("run");
        auto s = open(df, clock, rnd);
        const QVector<DeviceInfo> phones = s->devices();
        QCOMPARE(phones.size(), 2);
        QSignalSpy pinChanged(s.get(), &SecretsStore::pinStateChanged);
        QSignalSpy devicesChanged(s.get(), &SecretsStore::devicesChanged);
        QVERIFY(UsbPinReset::run(*s).ok());
        QCOMPARE(s->pinState(), PinState::NotSet);
        QCOMPARE(s->pinLockedForMs(), std::int64_t(0));
        QCOMPARE(s->devices().size(), 2);
        QCOMPARE(s->devices().at(0).id, phones.at(0).id);
        QCOMPARE(pinChanged.count(), 1);
        QCOMPARE(pinChanged.at(0).at(0).toBool(), false);
        QCOMPARE(devicesChanged.count(), 0);
        for (const QString& p : {kPath, kLastGood}) {  // both copies hold the reset state
            const QJsonObject o = json(fs.readAll(p).value());
            QVERIFY2(!o.contains(QStringLiteral("pin")), qPrintable(p));
            QVERIFY2(o.value(QStringLiteral("pinFailuresUtcMs")).toArray().isEmpty(), qPrintable(p));
            QCOMPARE(o.value(QStringLiteral("devices")).toArray().size(), 2);
        }
        QVERIFY(s->setPin(QStringLiteral("8642"), QString()).granted());  // a new PIN at once
        const Seen after = look(fs);
        QVERIFY(after.loads && after.pin == PinState::Set && after.devices == 2);
    }

    // Ruling 76: a last-good that cannot be refreshed must not keep the old PIN: it is replaced, or removed when that fails.
    void aStuckLastGoodIsReplacedOrRemoved_data() {
        QTest::addColumn<int>("how");
        QTest::newRow("cannot be replaced") << 0;
        QTest::newRow("cannot be read") << 1;
        QTest::newRow("neither replaced nor removed") << 2;
    }
    void aStuckLastGoodIsReplacedOrRemoved() {
        QFETCH(int, how);
        MemoryFileOps fs;
        lockedOutWithPhones(fs);
        const QByteArray oldLastGood = fs.readAll(kLastGood).value();
        if (how == 1) fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrIo, 1000000);
        else fs.injectFailure(Op::Replace, kLastGood, storage::kErrIo, 1000000);
        if (how == 2) fs.injectFailure(Op::Remove, kLastGood, storage::kErrIo, 1000000);
        storage::DurableFiles df(fs);
        common::FakeClock clock{common::UtcMs{kT0}};
        test::SeededRandom rnd("run");
        auto s = open(df, clock, rnd);
        QVERIFY(UsbPinReset::run(*s).ok());
        QCOMPARE(s->pinState(), PinState::NotSet);
        QCOMPARE(s->devices().size(), 2);
        fs.clearFailures();
        QVERIFY(!json(fs.readAll(kPath).value()).contains(QStringLiteral("pin")));
        if (how < 2) {  // gone, or replaced by the reset state
            QVERIFY(!fs.exists(kLastGood) || !json(fs.readAll(kLastGood).value()).contains(QStringLiteral("pin")));
        } else {  // the documented limit: logged, and main holds the reset state
            QCOMPARE(fs.readAll(kLastGood).value(), oldLastGood);
        }
    }

    void anUnusableStoreLosesBothFiles_data() {
        QTest::addColumn<int>("how");
        QTest::newRow("no intact copy") << 0;
        QTest::newRow("a newer version's file") << 1;
    }
    void anUnusableStoreLosesBothFiles() {
        QFETCH(int, how);
        MemoryFileOps fs;
        if (how == 0) {
            fs.putDurable(kPath, "{torn");
            fs.putDurable(kLastGood, "{torn too");
        } else {
            fs.putDurable(kPath, "{\"schema\":2,\"devices\":[]}");
        }
        storage::DurableFiles df(fs);
        common::FakeClock clock{common::UtcMs{kT0}};
        test::SeededRandom rnd("run");
        auto s = open(df, clock, rnd);
        QCOMPARE(s->pinState(), PinState::Unavailable);
        QSignalSpy pinChanged(s.get(), &SecretsStore::pinStateChanged);
        const common::Status reset = UsbPinReset::run(*s);
        QVERIFY2(reset.ok(), reset.ok() ? "" : (reset.error().code + " " + reset.error().message).c_str());
        QCOMPARE(s->pinState(), PinState::NotSet);
        QVERIFY(s->devices().isEmpty());
        QCOMPARE(pinChanged.count(), 1);
        QVERIFY(!fs.exists(kPath));
        QVERIFY(!fs.exists(kLastGood));
        QVERIFY(s->setPin(kPin, QString()).granted());
    }

    // A file that cannot be removed (locked): the reset fails, says so, and leaves the store as it was (closed). Also a damaged main beside
    // a last-good that is locked, so neither readable nor removable.
    void whatCannotBeRemovedFailsTheReset() {
        {
            MemoryFileOps fs;
            lockedOutWithPhones(fs);
            fs.putDurable(kPath, "{torn");
            fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrIo, 1000000);
            fs.injectFailure(Op::Remove, kLastGood, storage::kErrIo, 1000000);
            storage::DurableFiles df(fs);
            common::FakeClock clock{common::UtcMs{kT0}};
            test::SeededRandom rnd("run");
            auto s = open(df, clock, rnd);
            const common::Status failed = UsbPinReset::run(*s);
            QVERIFY(!failed.ok());
            QCOMPARE(failed.error().code, std::string(kErrStorage));  // the removal's failure, not a later load's
            QCOMPARE(s->pinState(), PinState::Unavailable);
            fs.clearFailures();
            QVERIFY(fs.exists(kLastGood));
        }
        MemoryFileOps fs;
        fs.putDurable(kPath, "{torn");
        fs.injectFailure(Op::Remove, kPath, storage::kErrIo, 1000000);
        storage::DurableFiles df(fs);
        common::FakeClock clock{common::UtcMs{kT0}};
        test::SeededRandom rnd("run");
        auto s = open(df, clock, rnd);
        const common::Status failed = UsbPinReset::run(*s);
        QVERIFY(!failed.ok());
        QCOMPARE(failed.error().code, std::string(kErrStorage));
        QCOMPARE(s->pinState(), PinState::Unavailable);
        fs.clearFailures();
        QVERIFY(UsbPinReset::run(*s).ok());  // and works once it can
        QCOMPARE(s->pinState(), PinState::NotSet);
    }

    // The power goes after any step of the reset: every disk state it can leave is the old state or the reset state.
    void powerCutsLeaveTheOldOrTheResetState_data() {
        QTest::addColumn<int>("how");
        QTest::newRow("usable") << 0;
        QTest::newRow("usable, last-good stuck") << 1;
        QTest::newRow("usable, last-good neither replaced nor removed") << 2;
        QTest::newRow("unusable: no intact copy") << 3;
        QTest::newRow("unusable: a newer version's file") << 4;
    }
    void powerCutsLeaveTheOldOrTheResetState() {
        QFETCH(int, how);
        const bool usable = how <= 2;
        int states = 0;
        int sawOld = 0;
        int sawReset = 0;
        bool finished = false;
        for (int cut = 0; cut < 200 && !finished; ++cut) {
            MemoryFileOps fs;
            if (usable) {
                lockedOutWithPhones(fs);
            } else if (how == 3) {
                fs.putDurable(kPath, "{torn");
                fs.putDurable(kLastGood, "{torn too");
            } else {
                fs.putDurable(kPath, "{\"schema\":2,\"devices\":[]}");
                fs.putDurable(kLastGood, "{\"schema\":2,\"devices\":[]}");
            }
            if (how == 1 || how == 2) fs.injectFailure(Op::Replace, kLastGood, storage::kErrIo, 1000000);
            if (how == 2) fs.injectFailure(Op::Remove, kLastGood, storage::kErrIo, 1000000);
            storage::DurableFiles df(fs);
            common::FakeClock clock{common::UtcMs{kT0}};
            test::SeededRandom rnd("run");
            auto s = open(df, clock, rnd);
            fs.resetCounters();
            fs.failAfterSteps(cut);
            (void)UsbPinReset::run(*s);
            finished = !fs.powerCut();
            const auto disks = finished ? std::vector<std::unique_ptr<MemoryFileOps>>() : fs.powerCutStates();
            for (const auto& disk : disks) {
                disk->clearFailures();
                ++states;
                const Seen seen = look(*disk);
                const QString where = QStringLiteral("cut %1").arg(cut);
                if (usable) {
                    QVERIFY2(seen.loads, qPrintable(where + QStringLiteral(": unreadable")));
                    QCOMPARE(seen.devices, 2);
                    const bool old = seen.pin == PinState::Set && seen.failures == kPinMaxFailures;
                    const bool reset = seen.pin == PinState::NotSet && seen.failures == 0;
                    QVERIFY2(old || reset, qPrintable(where + QStringLiteral(": pin=%1 failures=%2").arg(int(seen.pin)).arg(seen.failures)));
                    sawOld += old;
                    sawReset += reset;
                } else {
                    const bool old = !seen.loads;
                    const bool reset = seen.loads && seen.pin == PinState::NotSet && seen.devices == 0;
                    QVERIFY2(old || reset, qPrintable(where));
                    sawOld += old;
                    sawReset += reset;
                }
            }
        }
        QVERIFY(finished);
        // the cuts landed on both sides of the change, so both outcomes were really checked
        QVERIFY2(sawOld > 0 && sawReset > 0, qPrintable(QStringLiteral("old %1, reset %2 of %3").arg(sawOld).arg(sawReset).arg(states)));
        qWarning("event=usb_reset.power_cut how=%d states_checked=%d old=%d reset=%d", how, states, sawOld, sawReset);
    }

    // Nothing a phone can reach may name the reset: not the server, not the protocol, not the web page.
    void remoteNeverNamesIt() {
        int scanned = 0;
        QDirIterator it(QStringLiteral(MITHNAH_SOURCE_DIR "/remote"), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QFile f(it.next());
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray text = f.readAll();
            ++scanned;
            for (const char* name : {"usb_pin_reset", "UsbPinReset", "resetPinFromUsb"})
                QVERIFY2(!text.contains(name), qPrintable(f.fileName() + QStringLiteral(" names ") + QLatin1String(name)));
        }
        QVERIFY(scanned > 20);
    }
};

QTEST_GUILESS_MAIN(TestSecurityUsbReset)
#include "test_security_usb_reset.moc"
