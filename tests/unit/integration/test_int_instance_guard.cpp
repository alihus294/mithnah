// The single-instance policy on a fake channel (a hung first instance included), and the real channel of this platform.
#include <QtTest>

#include <QTemporaryDir>

#include "integration/instance_guard.h"

using namespace mithnah::integration;
using Outcome = InstanceGuard::Outcome;

namespace {

struct World {
    bool held = false;
    int holderQuitsAfterMs = -1;   ///< after askToQuit(); -1: it hangs
    bool quitAsked = false;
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
        QCOMPARE(w.listeners, 1);
    }
    void aSecondStartByHandShowsTheFirstAndLeavesWithoutWaiting() {
        World w;
        w.held = true;   // it may be hung: nobody asks
        QCOMPARE(claim(w, false), Outcome::Leave);
        QCOMPARE(w.shows, 1);
        QCOMPARE(w.quits, 0);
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
        QCOMPARE(w.listeners, 1);
    }
    void aHungFirstInstanceCannotKeepTheLaunchersChildWaiting() {
        World w;
        w.held = true;
        QCOMPARE(claim(w, true), Outcome::Beside);
        QCOMPARE(w.sleptMs, InstanceGuard::kTakeOverMs);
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
#endif
};

QTEST_GUILESS_MAIN(TestIntInstanceGuard)
#include "test_int_instance_guard.moc"
