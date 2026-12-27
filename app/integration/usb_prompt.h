// The large Arabic question on the wall when a USB stick brings something (decision 1, DIRECTOR-VERDICT "Updates"): an update package, or the
// forgotten-PIN marker. Only the wall's own keyboard and mouse answer it: Enter or the «نعم» button = yes, Esc or the «لا» button = no. A phone
// cannot open, see or answer it.
//
// Rulings 373 and 374 (they amend ruling 146 for this question only): after kCloseAfterMs with no key and no mouse input the question answers
// "no", exactly once, and closes. Any key or mouse movement starts the time again (the overlay manager's idle close: one time stamp per input
// event, and the deadline counts from max(last input, this question's opening), so each queued question gets its own time). The card says
// that left unanswered it closes and nothing changes. It never answers "yes" by itself: the same stick asks again at the next start or when
// it is put in again.
//
// Ruling 435: Enter answers "yes" only when the key is released after a press that came at least kClickGuardMs after the card appeared;
// auto-repeat is ignored. So an Enter held down (or pressed for the question before) never answers the next queued question. Esc stays
// immediate.
//
// Rulings 759, 763: the update question under an unset clock opens on «لا» (Focus::No), because its text asks the person to press «لا» near a
// prayer; so does the PIN question whose body says that every phone's pairing goes (ruling 759's rule, seen in 797; row 27 of 1.0.4). There
// Enter answers the button that has the focus; the arrows and Tab move it, with a fresh press after the same guard only. The key names under
// the buttons say what the keys do at that moment. Every other question has the focus on «نعم» all the time, and the arrows do nothing.
#pragma once

#include <QRect>

#include <functional>
#include <utility>

#include "settings/click_guard.h"
#include "shell/overlay.h"
#include "theme/theme_controller.h"

namespace mithnah::integration {

class UsbPrompt final : public shell::Overlay {
    Q_OBJECT
public:
    static constexpr char kId[] = "usb-prompt";
    /// Rulings 373, 374: five minutes without a key or mouse input, then "no".
    static constexpr qint64 kCloseAfterMs = 5LL * 60 * 1000;
    /// A click on «نعم», or an Enter press, this soon after the card appeared is not an answer to it (as the place confirmation, ruling 202;
    /// ruling 435).
    static constexpr int kClickGuardMs = settings::kClickGuardMs;

    enum class Focus { Yes, No };   ///< the button that has the focus when the question opens

    UsbPrompt(theme::ThemeController* theme, QString title, QString body, Focus opensOn = Focus::Yes, QWidget* parent = nullptr);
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
    /// The button that Enter answers now.
    Focus focusNow() const { return focus_; }
    /// The key names under the buttons, as painted now.
    QString yesKeys() const { return computeLayout().yesKeys; }
    QString noKeys() const;
    /// The card: title, text, the closing line, both buttons and the key names under them.
    QRect cardRect() const { return computeLayout().card; }
    /// Tests: the clock of the one-second guard (milliseconds, monotonic); the guard counts again from now. Default: a steady clock.
    void setGuardClock(std::function<qint64()> nowMs) { guard_.setClock(std::move(nowMs)); }

signals:
    /// Exactly once per question: true only from Enter with the focus on «نعم», or the «نعم» button.
    void answered(bool yes);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    /// The release of an Enter that was pressed for this card (key releases do not go through the key router).
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Layout {
        QRect card, title, body, notice, yes, no, yesKey, noKey;
        QString yesKeys;
    };
    Layout computeLayout() const;
    Layout layoutFor(int cardDesignW, double spacing) const;
    void answerYes();
    void answerNo();

    theme::ThemeController* theme_;
    QString title_;
    QString body_;
    const Focus opensOn_;
    Focus focus_;
    bool answered_ = false;
    /// Counted from when the card came on the screen; the button «لا» and Esc never wait. A refused click changes nothing (ruling 890 is not applied here).
    settings::ClickGuard guard_{{settings::ClickGuard::Counts::FromOpening, settings::ClickGuard::SafeAnswer::Free, settings::ClickGuard::Refusal::ChangesNothing}};
    bool enterDown_ = false;  ///< Enter was pressed for this card, after the guard: its release answers the focused button
};

}  // namespace mithnah::integration
