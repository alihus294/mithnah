// Shared fixture of the shell tests: a real AppRuntime on an offscreen platform, a temp data folder, a fake clock, a low PIN cost, and
// a recorded "exit" instead of QCoreApplication::exit. Keys are sent through the real path (QTest::keyClick on the QWindow -> QWidgetWindow ->
// focus widget -> application event filters), never by calling the router.
#pragma once

#include <QApplication>
#include <QFile>
#include <QKeyEvent>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>
#include <vector>

#include "shell/app_runtime.h"

namespace testutil {

using namespace mithnah;

struct ShellFixture {
    QTemporaryDir dir;
    common::FakeClock clock{common::UtcMs{1760000000000LL}, 10800};
    std::vector<int> exits;
    std::unique_ptr<shell::AppRuntime> rt;

    // A test of the wall and not of a set clock: setUtc() moves the date here as time passing, so the judgement of a set clock (M-J plan 2.4) is off, as in 1.0.3.
    ShellFixture() { clock.setJudgesJumps(false); }

    /// `beforeStart` runs after the data folder exists and before the stores load (corrupt a file, pre-seed a PIN file ...).
    void start(std::vector<shell::FeatureEntry> features = {}, const std::function<void(const QString&)>& beforeStart = nullptr) {
        shell::RuntimeOptions o;
        o.dataDir = dir.path();
        o.osClock = &clock;
        o.secrets.pinIterations = 100;
        o.features = std::move(features);
        if (beforeStart) beforeStart(dir.path());
        rt = std::make_unique<shell::AppRuntime>(std::move(o));
        rt->start();
        rt->window().setExitFunction([this](int code) { exits.push_back(code); });
        rt->window().showWall(false, QSize(1280, 720));
        QVERIFY2(QTest::qWaitForWindowExposed(&rt->window()), "window not exposed");
        rt->window().activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&rt->window()));
        rt->window().setFocus(Qt::OtherFocusReason);
    }

    shell::MainWindow& win() { return rt->window(); }
    shell::OverlayManager& ov() { return *rt->window().overlays(); }

    void key(int k, Qt::KeyboardModifiers m = Qt::NoModifier) { QTest::keyClick(win().windowHandle(), static_cast<Qt::Key>(k), m); }
    /// A key press with arbitrary text (an Arabic-Indic digit from an Arabic layout), delivered to the focus widget.
    void keyText(int k, const QString& text) {
        QWidget* target = QApplication::focusWidget() ? QApplication::focusWidget() : &win();
        QKeyEvent press(QEvent::KeyPress, k, Qt::NoModifier, text);
        QApplication::sendEvent(target, &press);
        QKeyEvent release(QEvent::KeyRelease, k, Qt::NoModifier, text);
        QApplication::sendEvent(target, &release);
    }
    /// A key that is held down: one fresh press, `repeats` auto-repeated ones, and the release, each to whatever has the focus by then.
    void hold(int k, int repeats = 5, Qt::KeyboardModifiers m = Qt::NoModifier) {
        sendKey(QEvent::KeyPress, k, false, m);
        repeatKey(k, repeats, m);
        sendKey(QEvent::KeyRelease, k, false, m);
    }
    /// The auto-repeat of a key that is still down: Windows sends presses; a release before each, as X11 does, must change nothing.
    void repeatKey(int k, int repeats = 5, Qt::KeyboardModifiers m = Qt::NoModifier) {
        for (int i = 0; i < repeats; ++i) {
            sendKey(QEvent::KeyRelease, k, true, m);
            sendKey(QEvent::KeyPress, k, true, m);
        }
    }
    void sendKey(QEvent::Type type, int k, bool autoRepeat, Qt::KeyboardModifiers m = Qt::NoModifier) {
        QWidget* target = QApplication::focusWidget() ? QApplication::focusWidget() : &win();
        const QString text = k == Qt::Key_Space ? QStringLiteral(" ") : k == Qt::Key_Return || k == Qt::Key_Enter ? QStringLiteral("\r") : QString();
        QKeyEvent e(type, k, m, text, autoRepeat);
        QApplication::sendEvent(target, &e);
    }
    void typeAscii(const QString& digits) {
        for (const QChar c : digits) QTest::keyClick(win().windowHandle(), static_cast<Qt::Key>(Qt::Key_0 + (c.unicode() - '0')), Qt::NoModifier);
    }
};

}  // namespace testutil
