// The base layer until the real wall (work order 4-2, app/wall) registers its own: a patterned background, the mosque name and the clock
// in Arabic-Indic digits, repainted once a minute (timer to the next minute boundary, no polling). It exists so the app has something true
// to show, to paint and to screenshot (CI cold-start and footprint gates run the real exe) from the first day of the shell.
#pragma once

#include <QPixmap>
#include <QTimer>
#include <QWidget>

#include "common/clock.h"
#include "theme/theme_controller.h"

namespace mithnah::shell {

class PlaceholderWall : public QWidget {
    Q_OBJECT
public:
    PlaceholderWall(theme::ThemeController* theme, const common::Clock* clock, QWidget* parent);
    QString clockText() const;

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void scheduleNextMinute();
    void ensureBackground();

    theme::ThemeController* theme_;
    const common::Clock* clock_;
    QTimer timer_;
    QPixmap background_;
    QString backgroundKey_;
};

}  // namespace mithnah::shell
