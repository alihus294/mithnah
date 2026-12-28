// The toast host: short messages at the bottom of the window (friendly errors, "saved - undo", clock warnings). Not an overlay: it never
// owns keys or focus. Newest wins (one toast at a time); a toast with the same key refreshes the visible one instead of stacking.
// The countdown pauses while the pointer is over the toast and a click anywhere on it dismisses it. An optional action button (undo)
// runs its callback and dismisses.
#pragma once

#include <QElapsedTimer>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <optional>

#include "text/text_layout.h"
#include "theme/theme_controller.h"

namespace mithnah::shell {

struct ToastSpec {
    enum class Kind { Info, Error };
    QString key;                 ///< identity: the same key replaces/refreshes (an error code, "undo", "clock-skew")
    Kind kind = Kind::Info;
    QString title;
    QString hint;                ///< optional second line
    QString footer;              ///< optional: the support code's line, then whom to call (or that line alone). Whom to call is drawn large, the code small and last
    int durationMs = 6000;       ///< 0 = until dismissed
    QString actionLabel;         ///< optional button text (undo)
    std::function<void()> action;
};

class ToastHost : public QWidget {
    Q_OBJECT
public:
    ToastHost(theme::ThemeController* theme, QWidget* parent);

    void post(const ToastSpec& spec);
    void dismiss(const QString& key);
    void dismissCurrent();
    bool isShowing() const { return current_.has_value(); }
    QString currentKey() const { return current_ ? current_->key : QString(); }
    const ToastSpec* current() const { return current_ ? &*current_ : nullptr; }
    /// Remaining display time in ms (-1: sticky or nothing shown). Tests and the hover pause use it.
    int remainingMs() const;
    /// Recomputes size and place from the parent's rectangle (the window calls it on resize).
    void relayout();
    /// The operator's window when there are two screens, the main one otherwise (ruling 902); what is shown goes along with the time it has left.
    void moveTo(QWidget* window, bool onDesk);
    /// A screen with something to read at the right of the window (the settings' list of sections) keeps the message off that many pixels while it is open.
    void setRightInset(int px);
    /// The design size the line of whom to call is drawn at now: 48, less only where the message would be taller than two thirds of the window.
    double contactDesign() const { return contactDesign_; }

signals:
    void dismissed(const QString& key);
    /// A message came up, was replaced or left: a screen under it that keeps clear of it lays itself out again.
    void changed();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void enterEvent(QEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    void layoutToast();
    void startTimer();

    theme::ThemeController* theme_;
    std::optional<ToastSpec> current_;
    QRect actionRect_;  ///< in this widget's coordinates
    QTimer timer_;
    QElapsedTimer shownClock_;
    int rightInset_ = 0;
    bool onDesk_ = false;
    int remaining_ = -1;
    double contactDesign_ = 0;
    bool hovering_ = false;
};

}  // namespace mithnah::shell
