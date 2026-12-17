// The large Arabic question on the wall when a USB stick brings something (decision 1, DIRECTOR-VERDICT "Updates"): an update package, or the
// forgotten-PIN marker. Only the wall's own keyboard and mouse answer it: Enter or the «نعم» button = yes, Esc or the «لا» button = no. A phone
// cannot open, see or answer it.
//
// Rulings 373 and 374 (they amend ruling 146 for this question only): after kCloseAfterMs with no key and no mouse input the question answers
// "no", exactly once, and closes. Any key or mouse movement starts the time again (the overlay manager's idle close: one time stamp per input
// event, and the deadline counts from max(last input, this question's opening), so each queued question gets its own time). The card says
// that it closes by itself and after how long. It never answers "yes" by itself: the same stick asks again at the next start or when it is
// put in again.
#pragma once

#include <QElapsedTimer>
#include <QRect>

#include <functional>

#include "shell/overlay.h"
#include "theme/theme_controller.h"

namespace mithnah::integration {

class UsbPrompt final : public shell::Overlay {
    Q_OBJECT
public:
    static constexpr char kId[] = "usb-prompt";
    /// Rulings 373, 374: five minutes without a key or mouse input, then "no".
    static constexpr qint64 kCloseAfterMs = 5LL * 60 * 1000;
    /// A click on «نعم» this soon after the card appeared is not an answer to it (as the place confirmation, ruling 202).
    static constexpr int kClickGuardMs = 1000;

    UsbPrompt(theme::ThemeController* theme, QString title, QString body, QWidget* parent = nullptr);
    bool isModal() const override { return true; }
    bool handleKey(QKeyEvent* event) override;
    bool requestClose() override;
    qint64 idleCloseAfterMs() const override { return kCloseAfterMs; }
    const QString& title() const { return title_; }
    const QString& body() const { return body_; }
    /// The line that says the card closes by itself (strings::usbClosesBy).
    QString closingNotice() const;
    /// The on-screen buttons in this widget's coordinates (painted and hit-tested from the same layout).
    QRect yesButton() const { return computeLayout().yes; }
    QRect noButton() const { return computeLayout().no; }
    /// The card: title, text, the closing line, both buttons and the key names under them.
    QRect cardRect() const { return computeLayout().card; }
    /// Tests: the clock of the one-second guard (milliseconds, monotonic); the guard counts again from now. Default: a steady clock.
    void setGuardClock(std::function<qint64()> nowMs);

signals:
    /// Exactly once per question: true only from Enter or the «نعم» button.
    void answered(bool yes);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    struct Layout {
        QRect card, title, body, notice, yes, no, yesKey, noKey;
    };
    Layout computeLayout() const;
    Layout layoutFor(int cardDesignW, double spacing) const;
    void answerYes();
    void answerNo();

    theme::ThemeController* theme_;
    QString title_;
    QString body_;
    bool answered_ = false;
    qint64 nowMs() const { return clock_ ? clock_() : steady_.elapsed(); }
    std::function<qint64()> clock_;
    QElapsedTimer steady_;
    qint64 shownAtMs_ = 0;   ///< when the card came on the screen (the guard counts from here)
};

}  // namespace mithnah::integration
