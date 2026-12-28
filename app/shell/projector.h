// The one button of the projector (ruling 902 as amended on 2026-12-28; the owner: «المهم المستخدم ابيه ب زر واحد يسوي كل شي»): the first entry of «القائمة».
// While Windows shows one desktop it makes the projector a screen of its own, and the window then parts by itself (MainWindow); while there are two it turns them
// round. Windows is touched on a press only, and never when it already shows two screens. The Windows calls are handed in, so tests need no Windows.
#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPoint>
#include <QString>
#include <QTimer>

#include <functional>
#include <optional>

#include "common/result.h"

namespace mithnah::shell {

class MainWindow;

struct ProjectorBackend {
    std::function<int()> connected;       ///< how many displays are plugged in, whatever Windows shows on them; -1: it does not say
    std::function<bool()> extend;         ///< tells Windows to extend the desktop; called on a worker thread, may take seconds
    std::function<std::optional<QPoint>()> laptop;   ///< the corner of the panel built into a laptop on the desktop; none: no such panel, or not in use
    std::function<bool()> openChooser;    ///< Windows' own list (DisplaySwitch.exe): the way that is left when extend() did not do it
};
/// The corner of the panel built into a laptop on the desktop; none: no such panel, not in use, or Windows does not say.
std::optional<QPoint> laptopCorner();
/// The real one; on anything but Windows nothing is connected.
ProjectorBackend windowsProjector();

class ProjectorSetup : public QObject {
    Q_OBJECT
public:
    /// `saveFailed` hears of a choice of the two screens that could not be kept.
    ProjectorSetup(MainWindow* window, ProjectorBackend backend, std::function<void(const common::Error&)> saveFailed, QObject* parent);

    QString label() const;   ///< what the entry says now
    void press();
    bool working() const { return working_; }

    static constexpr int kGiveUpMs = 8000;       ///< Windows answers in one to three seconds, and the window waits two more for quiet
    static constexpr int kPressHoldMs = 1000;    ///< a double click is one press

private:
    void say(const QString& text, bool error = false);
    void extended(bool ok);
    void finish(bool ok);

    MainWindow* window_;
    ProjectorBackend backend_;
    std::function<void(const common::Error&)> saveFailed_;
    QTimer giveUp_;
    QElapsedTimer lastPress_;
    bool working_ = false;
    bool asking_ = false;   ///< Windows has not answered yet: no giving up and no second question before it has
};

}  // namespace mithnah::shell
