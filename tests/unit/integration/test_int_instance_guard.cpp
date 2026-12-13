// The single-instance policy on a fake channel (a hung first instance included), and the real channel of this platform.
#include <QtTest>

#include <QProcess>
#include <QTemporaryDir>
#include <QThread>

#include <cstdio>

#include "integration/instance_guard.h"

using namespace mithnah::integration;
using Outcome = InstanceGuard::Outcome;

namespace {

struct World {
    bool held = false;
    int holderQuitsAfterMs = -1;   ///< after askToQuit(); -1: it hangs
    bool quitAsked = false;
    bool canBeEnded = false;
    int ends = 0;
    int shows = 0, quits = 0, sleptMs = 0, listeners = 0;
};

class FakeChannel final : public InstanceChannel {
public:
    explicit FakeChannel(World& w) : w_(w) {}
    bool tryClaim() override {
        if (w_.held && w_.quitAsked && w_.holderQuitsAfterMs >= 0 && w_.sleptMs >= w_.holderQuitsAfterMs) w_.held = false;
        if (w_.held) return false;
        w_.held = true;
        return true;
    }
    void askToShow() override { ++w_.shows; }
    void askToQuit() override {
        ++w_.quits;
        w_.quitAsked = true;
    }
    bool endHolder() override {
        ++w_.ends;
        if (w_.canBeEnded) w_.held = false;
        return w_.canBeEnded;
    }
    void sleepMs(int ms) override { w_.sleptMs += ms; }
    void listen(QObject*, std::function<void()>, std::function<void()>) override { ++w_.listeners; }

private:
    World& w_;
};

Outcome claim(World& w, bool underLauncher) {
    InstanceGuard g(std::make_unique<FakeChannel>(w));
    const Outcome o = g.claim(underLauncher);
    g.listen(nullptr, [] {}, [] {});
    return o;
}

}  // namespace

class TestIntInstanceGuard : public QObject {
    Q_OBJECT
private slots:
    void theFirstRuns() {
        World w;
        QCOMPARE(claim(w, false), Outcome::First);
        QCOMPARE(w.sleptMs, 0);
        QCOMPARE(w.ends, 0);
        QCOMPARE(w.listeners, 1);
    }
    void aSecondStartByHandShowsTheFirstAndLeavesWithoutWaiting() {
        World w;
        w.held = true;   // it may be hung: nobody asks
        QCOMPARE(claim(w, false), Outcome::Leave);
        QCOMPARE(w.shows, 1);
        QCOMPARE(w.quits, 0);
        QCOMPARE(w.ends, 0);   // only a launcher's child may end another wall
        QCOMPARE(w.sleptMs, 0);
    }
    void theLaunchersChildTakesOver() {
        World w;
        w.held = true;
        w.holderQuitsAfterMs = 700;
        QCOMPARE(claim(w, true), Outcome::TookOver);
        QCOMPARE(w.quits, 1);
        QCOMPARE(w.shows, 0);
        QCOMPARE(w.sleptMs, 700);
        QCOMPARE(w.ends, 0);   // it went by itself
        QCOMPARE(w.listeners, 1);
    }
    void aHungFirstInstanceIsEndedAfterTheWait() {   // ruling 82
        World w;
        w.held = true;
        w.canBeEnded = true;
        QCOMPARE(claim(w, true), Outcome::Replaced);
        QCOMPARE(w.quits, 1);
        QCOMPARE(w.ends, 1);
        QCOMPARE(w.sleptMs, InstanceGuard::kTakeOverMs);   // asked first, for the whole time
        QCOMPARE(w.listeners, 1);
    }
    void whoseProcessMayBeEnded_data() {
        QTest::addColumn<QString>("other");
        QTest::addColumn<bool>("ours");
        QTest::newRow("the same file") << QStringLiteral("C:\\Users\\m\\AppData\\Local\\Programs\\Mithnah\\app\\mithnah.exe") << true;
        QTest::newRow("other case and slashes") << QStringLiteral("c:/users/M/appdata/local/programs/MITHNAH/App/Mithnah.EXE") << true;
        QTest::newRow("app.old of this installation") << QStringLiteral("C:\\Users\\m\\AppData\\Local\\Programs\\Mithnah\\app.old\\mithnah.exe") << true;
        QTest::newRow("its launcher") << QStringLiteral("C:\\Users\\m\\AppData\\Local\\Programs\\Mithnah\\launcher.exe") << false;
        QTest::newRow("another program in app") << QStringLiteral("C:\\Users\\m\\AppData\\Local\\Programs\\Mithnah\\app\\other.exe") << false;
        QTest::newRow("another folder of it") << QStringLiteral("C:\\Users\\m\\AppData\\Local\\Programs\\Mithnah\\update\\mithnah.exe") << false;
        QTest::newRow("another installation") << QStringLiteral("D:\\Mithnah\\app\\mithnah.exe") << false;
        QTest::newRow("another user's installation") << QStringLiteral("C:\\Users\\n\\AppData\\Local\\Programs\\Mithnah\\app\\mithnah.exe") << false;
        QTest::newRow("a longer name") << QStringLiteral("C:\\Users\\m\\AppData\\Local\\Programs\\Mithnah2\\app\\mithnah.exe") << false;
        QTest::newRow("not readable") << QString() << false;
    }
    void whoseProcessMayBeEnded() {
        QFETCH(QString, other);
        QFETCH(bool, ours);
        const QString own = QStringLiteral("C:\\Users\\m\\AppData\\Local\\Programs\\Mithnah\\app\\mithnah.exe");
        QCOMPARE(sameInstallation(own, other), ours);
        QCOMPARE(sameInstallation(other, own), ours);
        QVERIFY(!sameInstallation(QString(), QString()));
    }
    void aHungFirstInstanceThatCannotBeEndedCannotKeepTheLaunchersChildWaiting() {
        World w;
        w.held = true;
        QCOMPARE(claim(w, true), Outcome::Beside);
        QCOMPARE(w.sleptMs, InstanceGuard::kTakeOverMs);
        QCOMPARE(w.ends, 1);
        QCOMPARE(w.listeners, 0);   // the pending "quit" is for the other one
    }
    void theRealChannelIsPerDataFolder() {
        QTemporaryDir a, b;
        auto first = systemInstanceChannel(a.path());
        QVERIFY(first->tryClaim());
        QVERIFY(!systemInstanceChannel(a.path() + QStringLiteral("/../") + QFileInfo(a.path()).fileName())->tryClaim());   // the same folder
        QVERIFY(systemInstanceChannel(b.path())->tryClaim());
        QCOMPARE(QDir(a.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size(), 0);   // nothing in the data folder
        first.reset();
        QVERIFY(systemInstanceChannel(a.path())->tryClaim());
    }
#ifdef Q_OS_WIN
    void messagesReachTheHolder() {
        QTemporaryDir d;
        auto first = systemInstanceChannel(d.path());
        QVERIFY(first->tryClaim());
        bool canBeEnded = false;
    int ends = 0;
    int shows = 0, quits = 0;
        first->listen(this, [&shows] { ++shows; }, [&quits] { ++quits; });
        auto second = systemInstanceChannel(d.path());
        QVERIFY(!second->tryClaim());
        second->askToShow();
        QTRY_COMPARE(shows, 1);
        second->askToShow();
        QTRY_COMPARE(shows, 2);
        second->askToQuit();
        QTRY_COMPARE(quits, 1);
    }

    // The holder is this test program started again, doing nothing: a wall that hangs.
    void aHangingProcessOfTheSameProgramIsEnded() {
        QTemporaryDir d;
        QProcess hung;
        QVERIFY(hold(hung, QCoreApplication::applicationFilePath(), d.path()));
        auto mine = systemInstanceChannel(d.path());
        QVERIFY(!mine->tryClaim());
        QVERIFY(mine->endHolder());
        QVERIFY(hung.waitForFinished(5000));
        QVERIFY(mine->tryClaim());
    }
    void aProcessOfAnotherInstallationIsLeftAlone() {
        QTemporaryDir d, elsewhere;
        const QString copy = elsewhere.filePath(QStringLiteral("test_int_instance_guard.exe"));
        QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), copy));
        QProcess other;
        QVERIFY(hold(other, copy, d.path()));
        auto mine = systemInstanceChannel(d.path());
        QVERIFY(!mine->tryClaim());
        QVERIFY(!mine->endHolder());
        QCOMPARE(other.state(), QProcess::Running);
        other.kill();
        other.waitForFinished(5000);
    }
    void nobodyEndsItselfOrAnEmptyPlace() {
        QTemporaryDir d;
        auto mine = systemInstanceChannel(d.path());
        QVERIFY(!mine->endHolder());   // no holder
        QVERIFY(mine->tryClaim());
        QVERIFY(!systemInstanceChannel(d.path())->endHolder());   // the holder is this very process
    }

private:
    static bool hold(QProcess& p, const QString& exe, const QString& dataDir) {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("PATH"), QCoreApplication::applicationDirPath() + QLatin1Char(';') + env.value(QStringLiteral("PATH")));
        p.setProcessEnvironment(env);
        p.start(exe, {QStringLiteral("--hold"), dataDir});
        return p.waitForStarted(10000) && p.waitForReadyRead(20000) && p.readAll().contains("held");
    }
#endif
};

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
#ifdef Q_OS_WIN
    if (argc == 3 && QByteArray(argv[1]) == "--hold") {
        auto channel = systemInstanceChannel(QString::fromLocal8Bit(argv[2]));
        if (!channel->tryClaim()) return 1;
        fputs("held\n", stdout);
        fflush(stdout);
        QThread::sleep(60);
        return 0;
    }
#endif
    TestIntInstanceGuard test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_int_instance_guard.moc"
