// Idle tracking without polling: every watch owns one single-shot timer that is restarted by user activity (mouse move/press/wheel, touch,
// key). Used for the floating menu fade (12 s), the slideshow/tracker chrome (10 s), the cursor hide, and by anything else that "hides
// itself when nobody is touching the screen" (old defect 18: two separate implementations of the same idea).
#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <memory>
#include <vector>

namespace mithnah::shell {

class IdleWatch : public QObject {
    Q_OBJECT
public:
    explicit IdleWatch(int timeoutMs, QObject* parent = nullptr);
    int timeoutMs() const { return timeoutMs_; }
    bool idle() const { return idle_; }
    /// Counts as activity now (also called by the monitor).
    void touch();
    /// Pauses idling while something holds the user's attention (a focused text field): the watch stays active.
    void setHeld(bool held);

signals:
    void becameIdle();
    void becameActive();

private:
    int timeoutMs_;
    bool idle_ = false;
    bool held_ = false;
    QTimer timer_;
};

class IdleMonitor : public QObject {
    Q_OBJECT
public:
    explicit IdleMonitor(QObject* parent = nullptr) : QObject(parent) {}
    /// Starts watching user input application-wide.
    void install();
    /// A new watch (owned by the monitor). Starts active.
    IdleWatch* watch(int timeoutMs);
    /// The same, but keys do not count: the watch of the mouse pointer, which a key must not bring back over a dua (ruling 901).
    IdleWatch* watchPointer(int timeoutMs);
    /// Activity from a source that is not an input event (a phone command, a state change).
    void noteActivity();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void note(bool byKey);
    std::vector<IdleWatch*> watches_;
    std::vector<IdleWatch*> pointerWatches_;
    QElapsedTimer sinceLastTouch_;
};

}  // namespace mithnah::shell
