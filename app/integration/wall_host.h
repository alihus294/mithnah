// The wall plus, only while it is needed, one warning line above it (config_guard.h). The wall's own two warning rows have no input for a
// third reason (WallState is built by the wall's controller alone), so the line takes its space from the top and the wall lays itself out
// in the rest: nothing on the wall is covered. Without a warning the wall fills everything and this widget paints nothing.
// Replaced by a row of the wall itself once WallController offers one ("Needs from U1" in README.md).
#pragma once

#include <QString>
#include <QWidget>

#include "theme/theme_controller.h"

namespace mithnah::integration {

class NoticeLine : public QWidget {
    Q_OBJECT
public:
    NoticeLine(theme::ThemeController* theme, QWidget* parent);
    void setText(const QString& text);
    const QString& text() const { return text_; }
    /// The line's height for a window of this size.
    int preferredHeight(const QSize& window) const;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    theme::ThemeController* theme_;
    QString text_;
};

class WallHost : public QWidget {
    Q_OBJECT
public:
    WallHost(theme::ThemeController* theme, QWidget* parent);
    /// Takes ownership.
    void setWall(QWidget* wall);
    QWidget* wall() const { return wall_; }
    /// Empty: no warning line.
    void setNotice(const QString& text);
    const NoticeLine& notice() const { return *notice_; }

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void relayout();

    QWidget* wall_ = nullptr;
    NoticeLine* notice_;
};

}  // namespace mithnah::integration
