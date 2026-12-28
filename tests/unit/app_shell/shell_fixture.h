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
#include <QWindow>

#include <functional>
#include <memory>
#include <vector>

#include "shell/app_runtime.h"
#include "shell/desk_window.h"

namespace testutil {

using namespace mithnah;

struct ShellFixture {
    QTemporaryDir dir;
    common::FakeClock clock{common::UtcMs{1760000000000LL}, 10800};
    std::vector<int> exits;
    std::vector<shell::screens::Screen> screens;   ///< what "Windows" says of the screens (ruling 902); empty: the plain window of every other test
    bool fullScreen = false;   ///< the first show, as in a mosque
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
        if (!screens.empty()) rt->window().setScreenSource([this] { return screens; });
        rt->window().showWall(fullScreen, QSize(1280, 720));
        QVERIFY2(QTest::qWaitForWindowExposed(&rt->window()), "window not exposed");
        rt->window().activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&rt->window()));
        rt->window().setFocus(Qt::OtherFocusReason);
    }

    /// A laptop and a projector beside it (ruling 902); the desk is the operator's window. Before start().
    void useTwoScreens(shell::screens::Rect projector = {1280, 0, 1024, 768}, shell::screens::Rect laptop = {0, 0, 1280, 720}) {
        screens = {{"laptop", laptop, true}, {"projector", projector, false}};
    }
    shell::DeskWindow* desk() { return rt->window().desk(); }
    /// A click on one of the buttons the operator's window always shows.
    void pressOnDesk(const QString& id) {
        QCoreApplication::processEvents();   // what it says follows a change from the event loop
        const QRect r = desk()->buttonRect(id);
        QVERIFY2(!r.isEmpty(), qPrintable(id));
        QTest::mouseClick(desk(), Qt::LeftButton, Qt::NoModifier, r.center());
        QCoreApplication::processEvents();
    }
    /// MITHNAH_DESK_PICTURES=<folder>: the two windows as pictures, for a person to look at. No golden.
    void savePicture(QWidget* w, const char* name) {
        const QString dir = qEnvironmentVariable("MITHNAH_DESK_PICTURES");
        if (!dir.isEmpty()) w->grab().save(dir + QLatin1Char('/') + QString::fromLatin1(name) + QStringLiteral(".png"));
    }

    shell::MainWindow& win() { return rt->window(); }
    shell::OverlayManager& ov() { return *rt->window().overlays(); }

    /// A double click as Windows delivers it, through the window: `opened` runs inside the first press, as a row of the library or the menu does.
    void doubleClickThatOpens(const QPoint& at, std::function<void()> opened) {
        struct AtThePress : QObject {
            std::function<void()> run;
            bool eventFilter(QObject* o, QEvent* e) override {
                if (!run || !o->isWidgetType() || e->type() != QEvent::MouseButtonPress) return false;
                const auto once = std::move(run);
                run = nullptr;
                once();
                return true;
            }
        } filter;
        filter.run = std::move(opened);
        qApp->installEventFilter(&filter);
        QWindow* w = win().windowHandle();
        QTest::mousePress(w, Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseRelease(w, Qt::LeftButton, Qt::NoModifier, at);
        QTest::mousePress(w, Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseRelease(w, Qt::LeftButton, Qt::NoModifier, at);
        QVERIFY2(!filter.run, "the first press never came");
    }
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
