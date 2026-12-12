// The CI measurement hooks of the old skeleton, kept as one small object so the shell stays production code:
//   <tick-log>           per-second lateness CSV (header "seq,expected_ms,actual_ms,late_ms"); the tick starts after the first paint
//   <tick-log>.startup   first_paint_ms, shown_ms, font_engine_request, hinting, platform, version, git_rev
//   <tick-log>.exit      paints, paint_total_ms (always -1: not measured), ticks, max_late_ms, screenshot (ok|failed|none)
//   --screenshot <png>   grab() of the window 0.5 s after the first paint
//   --exit-after-first-paint <s>, --exit-after <s>
// With none of these options the probe does nothing and costs nothing: no tick timer exists in a normal run (idle CPU gate).
// The wall-clock reads here measure timer lateness against the OS clock, they are not application time (core's clock rule is for core).
#pragma once

#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <QString>

#include "shell/cli_options.h"
#include "shell/main_window.h"

namespace mithnah::shell {

struct ProbeContext {
    const QElapsedTimer* process = nullptr;   ///< started at the top of main()
    qint64 shownMs = 0;                       ///< process start -> end of show()
    QString fontEngineRequest = QStringLiteral("none");
};

class RunProbe : public QObject {
    Q_OBJECT
public:
    RunProbe(MainWindow* window, const CliOptions& options, ProbeContext context, QObject* parent = nullptr);
    bool active() const { return active_; }
    /// Writes <tick-log>.exit (connected to aboutToQuit by the owner; callable from tests).
    void writeExitStats();
    int tickCount() const { return seq_; }
    qint64 paintCount() const { return paints_; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void onFirstPaint();
    void scheduleTick();
    void onTick();
    static QString hintingName();

    MainWindow* window_;
    CliOptions options_;
    ProbeContext context_;
    bool active_ = false;
    QFile tickLog_;
    qint64 expected_ = 0;
    qint64 maxLate_ = 0;
    int seq_ = 0;
    qint64 paints_ = 0;
    bool ticking_ = false;
    bool screenshotOk_ = false;
};

}  // namespace mithnah::shell
