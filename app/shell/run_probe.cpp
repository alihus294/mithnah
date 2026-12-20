#include "shell/run_probe.h"

#include <QApplication>
#include <QGuiApplication>
#include <QTimer>

#include "common/clock.h"
#include "mithnah/version.h"

namespace mithnah::shell {

RunProbe::RunProbe(MainWindow* window, const CliOptions& options, ProbeContext context, QObject* parent)
    : QObject(parent), window_(window), options_(options), context_(context) {
    active_ = !options.tickLog.isEmpty() || !options.screenshot.isEmpty() || options.exitAfterSeconds > 0 || options.exitAfterPaintSeconds > 0;
    if (!active_) return;
    if (!options.tickLog.isEmpty()) {
        tickLog_.setFileName(options.tickLog);
        if (tickLog_.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) tickLog_.write("seq,expected_ms,actual_ms,late_ms\n");
    }
    qApp->installEventFilter(this);  // paint counting (only in probe runs)
    connect(window_, &MainWindow::firstPaint, this, &RunProbe::onFirstPaint);
    if (options.exitAfterSeconds > 0) QTimer::singleShot(static_cast<int>(options.exitAfterSeconds * 1000), qApp, &QCoreApplication::quit);
}

QString RunProbe::hintingName() {
    switch (QApplication::font().hintingPreference()) {
        case QFont::PreferNoHinting: return QStringLiteral("none");
        case QFont::PreferVerticalHinting: return QStringLiteral("vertical");
        case QFont::PreferFullHinting: return QStringLiteral("full");
        default: return QStringLiteral("default");
    }
}

bool RunProbe::eventFilter(QObject* watched, QEvent* event) {
    // "paints" counts Paint events of the window's widgets (a repaint of the whole window is several): it explains idle CPU, nothing gates on it
    if (event->type() == QEvent::Paint) {
        auto* w = qobject_cast<QWidget*>(watched);
        if (w && (w == window_ || window_->isAncestorOf(w))) {
            ++paints_;
        }
    }
    return false;
}

void RunProbe::onFirstPaint() {
    const qint64 ms = context_.process ? context_.process->elapsed() : 0;
    if (!options_.tickLog.isEmpty()) {
        QFile f(options_.tickLog + QStringLiteral(".startup"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            f.write(QStringLiteral("first_paint_ms=%1\nshown_ms=%2\nfont_engine_request=%3\nhinting=%4\nplatform=%5\nversion=%6\ngit_rev=%7\n")
                        .arg(ms).arg(context_.shownMs).arg(context_.fontEngineRequest).arg(hintingName()).arg(QGuiApplication::platformName())
                        .arg(QLatin1String(mithnah::versionString())).arg(QLatin1String(mithnah::gitRevision()))
                        .toUtf8());
        }
        QTimer::singleShot(0, this, [this] {
            if (!ticking_) {
                ticking_ = true;
                scheduleTick();
            }
        });
    }
    if (options_.exitAfterPaintSeconds > 0) QTimer::singleShot(static_cast<int>(options_.exitAfterPaintSeconds * 1000), qApp, &QCoreApplication::quit);
    if (!options_.screenshot.isEmpty()) {
        QTimer::singleShot(500, this, [this] { screenshotOk_ = window_->grab().save(options_.screenshot, "PNG"); });
    }
}

void RunProbe::scheduleTick() {
    const qint64 now = common::systemClock().nowUtc().ms;
    expected_ = (now / 1000 + 1) * 1000;
    QTimer::singleShot(static_cast<int>(expected_ - now), Qt::PreciseTimer, this, [this] { onTick(); });
}

void RunProbe::onTick() {
    const qint64 now = common::systemClock().nowUtc().ms;
    const qint64 late = now - expected_;
    maxLate_ = qMax(maxLate_, late);
    ++seq_;
    if (tickLog_.isOpen()) {
        tickLog_.write(QStringLiteral("%1,%2,%3,%4\n").arg(seq_).arg(expected_).arg(now).arg(late).toUtf8());
        tickLog_.flush();
    }
    scheduleTick();
}

void RunProbe::writeExitStats() {
    if (options_.tickLog.isEmpty()) return;
    QFile f(options_.tickLog + QStringLiteral(".exit"));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        // paint_total_ms is kept for the CI parsers; the shell does not time paints (the Paint event filter cannot see where a paint ends): -1
        f.write(QStringLiteral("paints=%1\npaint_total_ms=%2\nticks=%3\nmax_late_ms=%4\nscreenshot=%5\n")
                    .arg(paints_).arg(-1).arg(seq_).arg(maxLate_)
                    .arg(options_.screenshot.isEmpty() ? QStringLiteral("none") : (screenshotOk_ ? QStringLiteral("ok") : QStringLiteral("failed")))
                    .toUtf8());
    }
}

}  // namespace mithnah::shell
